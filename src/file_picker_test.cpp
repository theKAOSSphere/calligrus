// Unit tests for the built-in file picker's pure directory listing, sorting,
// filtering, typeahead jump, and parent-path helpers.
#include "file_picker.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_fails = 0;

void check(bool ok, const char* msg) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    g_fails++;
}

void write_bytes(const fs::path& p, const std::string& data) {
    std::ofstream f(p, std::ios::binary);
    f.write(data.data(), std::streamsize(data.size()));
}

}  // namespace

int main() {
    // --- extension matching ---
    check(file_picker::is_supported_extension("notes.md"), "ext .md");
    check(file_picker::is_supported_extension("README.MD"), "ext .MD case-insensitive");
    check(file_picker::is_supported_extension("doc.markdown"), "ext .markdown");
    check(file_picker::is_supported_extension("plan.org"), "ext .org");
    check(file_picker::is_supported_extension("plain.txt"), "ext .txt");
    check(file_picker::is_supported_extension("data.csv"), "ext .csv");
    check(file_picker::is_supported_extension("data.tsv"), "ext .tsv");
    check(file_picker::is_supported_extension("run.log"), "ext .log");
    check(!file_picker::is_supported_extension("pic.png"), "ext .png excluded");
    check(!file_picker::is_supported_extension("doc.pdf"), "ext .pdf excluded");
    check(!file_picker::is_supported_extension("Makefile"), "no ext excluded");

    // --- hidden names ---
    check(file_picker::is_hidden_name(".gitignore"), "dotfile hidden");
    check(file_picker::is_hidden_name(".hidden_dir"), "dotdir hidden");
    check(!file_picker::is_hidden_name("notes.md"), "normal file not hidden");
    check(!file_picker::is_hidden_name(""), "empty not hidden");

    // --- parent_folder ---
    const fs::path sub = fs::path("a") / "b" / "c";
    check(file_picker::parent_folder(sub) == (fs::path("a") / "b"), "parent of a/b/c");
    const fs::path trailing = fs::path("a") / "b" / "";
    check(file_picker::parent_folder(trailing) == fs::path("a"), "parent strips trailing sep first");

    // --- format_size ---
    check(file_picker::format_size(0) == "0 B", "format 0 B");
    check(file_picker::format_size(512) == "512 B", "format 512 B");
    check(file_picker::format_size(1536) == "1.5 KB", "format 1.5 KB");
    check(file_picker::format_size(2ULL * 1024 * 1024) == "2.0 MB", "format 2.0 MB");

    // --- directory listing, sorting, filtering, cap, jump, initial_folder ---
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / "calligrus_file_picker_test";
    fs::remove_all(root, ec);
    fs::create_directories(root / "zeta", ec);
    fs::create_directories(root / "Alpha", ec);
    fs::create_directories(root / ".hidden_dir", ec);
    write_bytes(root / "beta.md", "# beta\n");
    write_bytes(root / "Alpha.org", "* alpha\n");
    write_bytes(root / "pic.png", "PNG");
    write_bytes(root / ".secret.md", "hidden");

    {
        const auto d = file_picker::list_directory(root, false, false);
        check(d.error.empty(), "valid dir has no error");
        check(!d.truncated, "small dir not truncated");
        check(d.entries.size() == 4, "default shows 2 dirs + 2 supported files");
        if (d.entries.size() == 4) {
            check(d.entries[0].is_dir && d.entries[0].name == "Alpha", "dir 0 is Alpha");
            check(d.entries[1].is_dir && d.entries[1].name == "zeta", "dir 1 is zeta");
            check(!d.entries[2].is_dir && d.entries[2].name == "Alpha.org", "file 0 is Alpha.org");
            check(!d.entries[3].is_dir && d.entries[3].name == "beta.md", "file 1 is beta.md");
        }

        // Typeahead jump
        check(file_picker::find_jump_index(d.entries, "b", 0) == 3, "jump 'b' -> beta.md");
        check(file_picker::find_jump_index(d.entries, "a", 0) == 2, "jump 'a' after 0 -> Alpha.org");
        check(file_picker::find_jump_index(d.entries, "a", 2) == 0, "jump 'a' wraps to Alpha dir");
        check(file_picker::find_jump_index(d.entries, "zzz", 0) == -1, "jump miss -> -1");
    }

    {
        const auto d = file_picker::list_directory(root, true, false);
        check(d.entries.size() == 5, "all_files includes pic.png");
    }

    {
        const auto d = file_picker::list_directory(root, false, true);
        check(d.entries.size() == 6, "show_hidden includes .hidden_dir and .secret.md");
    }

    {
        const auto d = file_picker::list_directory(root, true, true, 2);
        check(d.truncated && d.entries.size() == 2, "max_entries cap sets truncated");
    }

    {
        const auto d = file_picker::list_directory(root / "does_not_exist", false, false);
        check(!d.error.empty(), "missing dir sets error");
    }

    {
        const fs::path doc = root / "beta.md";
        check(file_picker::initial_folder(doc, {}, {}) == fs::absolute(root, ec), "initial_folder uses doc parent");
        check(file_picker::initial_folder({}, root / "Alpha", root) == (root / "Alpha"), "initial_folder uses last_folder");
        check(file_picker::initial_folder({}, root / "missing", root) == root, "initial_folder falls back to home");
    }

    fs::remove_all(root, ec);

    if (g_fails != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_fails);
        return 1;
    }
    std::printf("all file_picker checks passed\n");
    return 0;
}
