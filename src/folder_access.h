// The pure part of Android's folder access (spec 35): which picture links are relative, where they point inside a
// granted folder tree, whether a document lies in a tree, and the list of remembered trees. No Android, no I/O.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace folder_access {

// A relative picture link, followed from a document's folder that is `depth` folders below the tree root.
struct Relative {
    int up = 0;                     // folders to leave first (never more than `depth`)
    std::vector<std::string> down;  // then the names to follow; the last one is the file
    bool clamped = false;           // the link went above the tree root and was cut off there
};

// nullopt: `src` is not a relative file link (absolute, a URI with a scheme, empty, or it names no file).
// "%20" is a space, as on the desktop (spec 9).
std::optional<Relative> resolve_relative(std::string_view src, int depth);

// The external storage provider's document IDs are paths ("primary:Notes/a.md"): the document's path below the tree
// ("primary:Notes" -> "a.md"), or nullopt if the document is not inside that tree.
std::optional<std::string> path_in_tree(std::string_view doc_id, std::string_view tree_id);

// The granted folder trees (their URIs), oldest first, stored one per line.
struct TreeList {
    std::vector<std::string> uris;

    static TreeList parse(std::string_view text);
    std::string serialise() const;
    bool add(const std::string& uri);     // false: empty, not one line, or already there
    bool remove(const std::string& uri);  // false: not there
    void clear() { uris.clear(); }
    size_t size() const { return uris.size(); }
};

}  // namespace folder_access
