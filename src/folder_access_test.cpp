// Console tests of the folder access logic (folder_access.h): exit 0 = all passed.
#include <cstdio>
#include <string>
#include <vector>

#include "folder_access.h"

static int failures = 0;

static void check(bool ok, const char* what) {
    if (!ok) failures++, std::printf("FAIL: %s\n", what);
}

using Names = std::vector<std::string>;

static bool is(std::string_view src, int depth, int up, const Names& down, bool clamped = false) {
    const auto r = folder_access::resolve_relative(src, depth);
    return r && r->up == up && r->down == down && r->clamped == clamped;
}

int main() {
    using namespace folder_access;
    check(is("a.png", 0, 0, {"a.png"}) && is("./a.png", 2, 0, {"a.png"}), "a file beside the document");
    check(is("img//sub/./a.png", 0, 0, {"img", "sub", "a.png"}), "subfolders, empty and dot parts");
    check(is("../a.png", 1, 1, {"a.png"}) && is("../../p/a.png", 3, 2, {"p", "a.png"}), "up");
    check(is("img/../a.png", 0, 0, {"a.png"}), "down then up cancels");
    check(is("../a.png", 0, 0, {"a.png"}, true), "clamped at the root");
    check(is("../../../x/a.png", 1, 1, {"x", "a.png"}, true), "clamped, the rest followed");
    check(is("x/../../a.png", 0, 0, {"a.png"}, true), "clamped after cancelling");
    check(is("my%20pictures/a%20b.png", 0, 0, {"my pictures", "a b.png"}), "%20 is a space");
    check(is("a:b.png", 0, 0, {"a:b.png"}), "a one-letter prefix is no scheme");
    for (const char* s : {"", "/sdcard/a.png", "file:///a.png", "content://x/y", "http://x/a.png", "data:image/png;base64,AA",
                          "attachment:a.png", "img/", ".", "..", "img/.."})
        check(!resolve_relative(s, 3), s);

    check(path_in_tree("primary:Notes/a.md", "primary:Notes") == "a.md", "document in the tree");
    check(path_in_tree("primary:Notes/x/y/a.md", "primary:Notes") == "x/y/a.md", "below a subfolder");
    check(path_in_tree("primary:Notes/a.md", "primary:") == "Notes/a.md", "the volume's root");
    check(path_in_tree("1A2B-3C4D:Notes/a.md", "1A2B-3C4D:Notes") == "a.md", "an SD card");
    check(!path_in_tree("primary:Notes2/a.md", "primary:Notes"), "a prefix of a name is not a folder");
    check(!path_in_tree("primary:a.md", "primary:Notes"), "outside");
    check(!path_in_tree("primary:Notes", "primary:Notes"), "the folder itself");
    check(!path_in_tree("1A2B-3C4D:Notes/a.md", "primary:Notes"), "another volume");
    check(!path_in_tree("msf:123", "primary:Notes") && !path_in_tree("42", "primary:"), "IDs that are not paths");
    check(!path_in_tree("primary:Notes/../a.md", "primary:Notes"), "no dot parts");

    TreeList t;
    check(t.add("content://p/tree/a") && t.add("content://p/tree/b") && t.size() == 2, "add");
    check(!t.add("content://p/tree/a") && !t.add("") && !t.add("x\ny") && t.size() == 2, "dedupe and bad input");
    check(TreeList::parse(t.serialise()).uris == t.uris, "round trip");
    check(TreeList::parse("a\r\n\nb\na\n").uris == Names{"a", "b"}, "parse drops blanks and repeats");
    check(t.remove("content://p/tree/a") && !t.remove("content://p/tree/a") && t.uris == Names{"content://p/tree/b"}, "remove one");
    t.clear();
    check(t.size() == 0 && t.serialise().empty() && TreeList::parse("").size() == 0, "forget all");

    if (failures) return std::printf("%d failure(s)\n", failures), 1;
    std::printf("folder access tests passed\n");
    return 0;
}
