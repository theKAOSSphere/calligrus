#include "folder_access.h"

#include <algorithm>
#include <cctype>

namespace folder_access {

namespace {

// "scheme:..." with at least two characters before the colon.
bool has_scheme(std::string_view s) {
    if (s.empty() || !std::isalpha(static_cast<unsigned char>(s[0]))) return false;
    for (size_t i = 1; i < s.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == ':') return i >= 2;
        if (!std::isalnum(c) && c != '+' && c != '-' && c != '.') return false;
    }
    return false;
}

std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    for (size_t from = 0;;) {
        const size_t at = s.find(sep, from);
        out.emplace_back(s.substr(from, at == std::string_view::npos ? std::string_view::npos : at - from));
        if (at == std::string_view::npos) return out;
        from = at + 1;
    }
}

}  // namespace

std::optional<Relative> resolve_relative(std::string_view src, int depth) {
    std::string s(src);
    for (size_t at; (at = s.find("%20")) != std::string::npos;) s.replace(at, 3, " ");
    if (s.empty() || s[0] == '/' || has_scheme(s)) return std::nullopt;
    Relative r;
    bool names_file = false;
    for (std::string& part : split(s, '/')) {
        names_file = false;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (!r.down.empty()) r.down.pop_back();
            else if (r.up < depth) r.up++;
            else r.clamped = true;
            continue;
        }
        r.down.push_back(std::move(part));
        names_file = true;
    }
    if (!names_file) return std::nullopt;  // ends in "/", "." or "..": a folder
    return r;
}

std::optional<std::string> path_in_tree(std::string_view doc_id, std::string_view tree_id) {
    const size_t dc = doc_id.find(':'), tc = tree_id.find(':');
    if (dc == std::string_view::npos || tc == std::string_view::npos || doc_id.substr(0, dc) != tree_id.substr(0, tc))
        return std::nullopt;
    std::string_view doc = doc_id.substr(dc + 1), tree = tree_id.substr(tc + 1);
    while (!tree.empty() && tree.back() == '/') tree.remove_suffix(1);
    if (!tree.empty()) {
        if (doc.size() <= tree.size() || doc.substr(0, tree.size()) != tree || doc[tree.size()] != '/') return std::nullopt;
        doc.remove_prefix(tree.size() + 1);
    }
    for (const std::string& part : split(doc, '/'))
        if (part.empty() || part == "." || part == "..") return std::nullopt;
    return std::string(doc);
}

TreeList TreeList::parse(std::string_view text) {
    TreeList list;
    for (std::string& line : split(text, '\n')) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        list.add(line);
    }
    return list;
}

std::string TreeList::serialise() const {
    std::string out;
    for (const std::string& u : uris) out += u + "\n";
    return out;
}

bool TreeList::add(const std::string& uri) {
    if (uri.empty() || uri.find_first_of("\r\n") != std::string::npos) return false;
    if (std::find(uris.begin(), uris.end(), uri) != uris.end()) return false;
    uris.push_back(uri);
    return true;
}

bool TreeList::remove(const std::string& uri) { return std::erase(uris, uri) > 0; }

}  // namespace folder_access
