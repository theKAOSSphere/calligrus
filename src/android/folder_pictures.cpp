#include "folder_pictures.h"

#include <jni.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

#include "../folder_access.h"
#include "../platform.h"
#include "../trace.h"
#include "shell.h"

namespace fs = std::filesystem;

namespace folder_pictures {

namespace {

// What FolderAccess.java answers with.
enum Answer { kFound = 0, kMissing = 1, kNeedAccess = 2, kNever = 3 };

struct Entry {
    State state = State::Pending;
    unsigned serial = 0;               // the request it belongs to: an answer to an older one is dropped
    fs::path file;                     // Java's copy in the cache dir, until decoded
    std::optional<LoadedImage> image;  // the texture
    unsigned id = 0;                   // for by_key
};
using Key = std::pair<std::string, std::string>;  // document, src

struct Result {
    unsigned serial;
    std::string doc, src, file;
    int answer;
};

std::mutex g_mutex;  // guards the two queues Java's threads fill
std::deque<Result> g_results;
std::deque<std::string> g_granted;
std::deque<std::string> g_lost;

std::map<Key, Entry> g_entries;
std::map<std::string, std::vector<std::string>> g_wanted;  // document -> srcs not yet sent
std::set<std::string> g_forget_docs;
bool g_forget_all = false;
unsigned g_serial = 0, g_next_id = 0;

fs::path list_file() { return fs::path(shell::files_dir()) / "folder-trees.txt"; }

folder_access::TreeList& trees() {
    static folder_access::TreeList list = [] {
        std::error_code ec;
        fs::remove_all(fs::path(shell::cache_dir()) / "folder-pictures", ec);  // (left over from an earlier run)
        return folder_access::TreeList::parse(platform::read_file(list_file()).value_or(""));
    }();
    return list;
}

void save_trees() { platform::write_file_atomic(list_file(), trees().serialise()); }

void drop(Entry& e) {
    if (e.image) image_free(*e.image);
    std::error_code ec;
    if (!e.file.empty()) fs::remove(e.file, ec);
}

template <class Pred>
bool erase_entries(Pred pred) {
    bool any = false;
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        if (!pred(it->first, it->second)) {
            ++it;
            continue;
        }
        drop(it->second);
        it = g_entries.erase(it);
        any = true;
    }
    return any;
}

}  // namespace

bool is_relative(const std::string& src) { return folder_access::resolve_relative(src, 0).has_value(); }

Picture get(const std::string& doc, const std::string& src, datauri::ImageBudget& budget) {
    trees();
    auto [it, added] = g_entries.try_emplace({doc, src});
    Entry& e = it->second;
    if (added) {
        e.id = ++g_next_id;
        g_wanted[doc].push_back(src);
    }
    Picture p;
    p.key = "folder-picture:" + std::to_string(e.id);
    const std::string charge = "folder:" + src;
    if (e.state == State::Ready && !e.image) {  // arrived, not decoded yet
        if (budget.is_refused(charge)) {
            p.over_budget = true;
        } else {
            e.image = image_load_once(e.file, budget, charge, &p.over_budget);
            if (!p.over_budget) {
                if (!e.image) e.state = State::Missing;
                std::error_code ec;
                fs::remove(e.file, ec);
                e.file.clear();
            }
        }
    } else if (e.image && !budget.try_charge(charge, size_t(e.image->w) * size_t(e.image->h))) {
        p.over_budget = true;
    }
    p.state = e.state;
    if (e.image && !p.over_budget) p.image = &*e.image;
    return p;
}

const LoadedImage* by_key(const std::string& key) {
    for (const auto& [k, e] : g_entries)
        if (e.image && key == "folder-picture:" + std::to_string(e.id)) return &*e.image;
    return nullptr;
}

bool needs_access(const std::string& doc) {
    for (auto it = g_entries.lower_bound({doc, std::string()}); it != g_entries.end() && it->first.first == doc; ++it)
        if (it->second.state == State::NeedAccess) return true;
    return false;
}

void request_access(const std::string& doc) { shell::call_activity("showTreePicker", {doc}); }

void flush() {
    for (auto& [doc, srcs] : g_wanted) {
        const unsigned serial = ++g_serial;
        std::string list;
        for (const std::string& src : srcs) {
            const auto it = g_entries.find({doc, src});
            if (it == g_entries.end() || src.find('\n') != std::string::npos) continue;
            it->second.serial = serial;
            list += src + "\n";
        }
        if (!list.empty()) shell::call_activity("resolvePictures", {std::to_string(serial), doc, trees().serialise(), list});
    }
    g_wanted.clear();
}

bool apply() {
    std::deque<Result> results;
    std::deque<std::string> granted, lost;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        results.swap(g_results);
        granted.swap(g_granted);
        lost.swap(g_lost);
    }
    bool changed = false;
    for (const std::string& uri : lost)
        if (trees().remove(uri)) save_trees();
    if (g_forget_all) {
        g_forget_all = false;
        if (trees().size()) shell::call_activity("releaseTrees", {trees().serialise()});
        trees().clear();
        save_trees();
        g_wanted.clear();
        changed |= erase_entries([](const Key&, const Entry&) { return true; });
    }
    for (const std::string& doc : g_forget_docs) {
        g_wanted.erase(doc);
        changed |= erase_entries([&](const Key& k, const Entry&) { return k.first == doc; });
    }
    g_forget_docs.clear();
    if (!granted.empty()) {  // a new folder: everything not shown yet is asked again (pending answers are dropped with it)
        for (const std::string& uri : granted)
            if (trees().add(uri)) save_trees();
        g_wanted.clear();
        changed |= erase_entries([](const Key&, const Entry& e) { return e.state != State::Ready; });
    }
    for (const Result& r : results) {
        const auto it = g_entries.find({r.doc, r.src});
        const fs::path file(std::u8string(r.file.begin(), r.file.end()));
        if (it == g_entries.end() || it->second.serial != r.serial || it->second.state != State::Pending) {
            std::error_code ec;
            if (!r.file.empty()) fs::remove(file, ec);
            continue;
        }
        Entry& e = it->second;
        e.state = r.answer == kFound ? State::Ready : r.answer == kNeedAccess ? State::NeedAccess : r.answer == kNever ? State::Never : State::Missing;
        e.file = file;
        changed = true;
    }
    return changed;
}

void forget_doc(const std::string& doc) {
    g_forget_docs.insert(doc);
    shell::wake();
}
int folder_count() { return int(trees().size()); }
void forget_all() {
    g_forget_all = true;
    shell::wake();
}

}  // namespace folder_pictures

// --- JNI: FolderAccess.java. Strings cross as UTF-8 byte arrays (JNI's own strings are not UTF-8 beyond the BMP). ---

namespace {

std::string from_bytes(JNIEnv* env, jbyteArray a) {
    if (!a) return "";
    std::string s(size_t(env->GetArrayLength(a)), '\0');
    env->GetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<jbyte*>(s.data()));
    return s;
}

jbyteArray to_bytes(JNIEnv* env, const std::string& s) {
    jbyteArray a = env->NewByteArray(jsize(s.size()));
    if (a) env->SetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<const jbyte*>(s.data()));
    return a;
}

}  // namespace

#define FOLDER_JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_io_github_thekaossphere_calligrus_FolderAccess_##name

FOLDER_JNI(void, nativePicture)(JNIEnv* env, jclass, jint serial, jbyteArray doc, jbyteArray src, jint answer, jbyteArray file) {
    {
        std::lock_guard<std::mutex> lock(folder_pictures::g_mutex);
        folder_pictures::g_results.push_back(
            {unsigned(serial), from_bytes(env, doc), from_bytes(env, src), from_bytes(env, file), int(answer)});
    }
    shell::wake();
}

FOLDER_JNI(void, nativeTreeGranted)(JNIEnv* env, jclass, jbyteArray uri) {
    {
        std::lock_guard<std::mutex> lock(folder_pictures::g_mutex);
        folder_pictures::g_granted.push_back(from_bytes(env, uri));
    }
    shell::wake();
}

FOLDER_JNI(void, nativeTreeLost)(JNIEnv* env, jclass, jbyteArray uri) {
    std::lock_guard<std::mutex> lock(folder_pictures::g_mutex);
    folder_pictures::g_lost.push_back(from_bytes(env, uri));
}

// "<up> <clamped 0|1>\n<name>\n<name>..." or null when `src` is not a relative file link.
FOLDER_JNI(jbyteArray, nativeResolve)(JNIEnv* env, jclass, jbyteArray src, jint depth) {
    const auto r = folder_access::resolve_relative(from_bytes(env, src), int(depth));
    if (!r) return nullptr;
    std::string out = std::to_string(r->up) + " " + (r->clamped ? "1" : "0");
    for (const std::string& name : r->down) out += "\n" + name;
    return to_bytes(env, out);
}

FOLDER_JNI(jbyteArray, nativePathInTree)(JNIEnv* env, jclass, jbyteArray doc_id, jbyteArray tree_id) {
    const auto r = folder_access::path_in_tree(from_bytes(env, doc_id), from_bytes(env, tree_id));
    return r ? to_bytes(env, *r) : nullptr;
}
