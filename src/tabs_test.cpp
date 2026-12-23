// Console tests of the tab order logic (tabs.h): exit 0 = all passed.
#include <cstdio>
#include <string>
#include <vector>

#include "tabs.h"

static int failures = 0;

static void check(bool ok, const char* what) {
    if (!ok) failures++, std::printf("FAIL: %s\n", what);
}

int main() {
    using namespace tabs;
    check(shifted(1, 1, 4) == 2 && shifted(1, -1, 4) == 0, "one place");
    check(shifted(3, 1, 4) == 3 && shifted(0, -1, 4) == 0, "no wrap at the ends");
    check(shifted(0, 2, 4) == 2 && shifted(1, 999, 4) == 3 && shifted(2, -999, 4) == 0, "counts, clamped");
    check(shifted(0, 1, 1) == 0 && shifted(0, 1, 0) == 0, "one or no tab");

    for (size_t from = 0; from < 4; from++)
        for (size_t to = 0; to < 4; to++) {
            std::vector<int> v = {0, 1, 2, 3};
            move_item(v, from, to);
            check(v[to] == int(from), "the moved item lands at `to`");
            for (size_t i = 0; i < 4; i++) check(v[moved_index(i, from, to)] == int(i), "moved_index follows every item");
        }
    {
        std::vector<int> v = {0, 1, 2};
        move_item(v, 0, 3);
        check(v == std::vector<int>({0, 1, 2}), "out of range: nothing");
    }

    // Three tabs 100, 60, 100 wide, gap 2: centres at 50, 132, 214; the row is 264 wide.
    const std::vector<float> w = {100, 60, 100};
    check(drag_target(w, 2, 0, 0) == 0 && drag_target(w, 2, 0, 31) == 0, "not past the neighbour's centre");
    check(drag_target(w, 2, 0, 33) == 1, "the right edge passed the neighbour's centre");
    check(drag_target(w, 2, 0, 164) == 2, "to the far end");
    check(drag_target(w, 2, 2, 164) == 2 && drag_target(w, 2, 2, 131) == 1 && drag_target(w, 2, 2, 0) == 0, "leftwards");
    check(drag_target(w, 2, 1, 102) == 1 && drag_target(w, 2, 1, 0) == 0 && drag_target(w, 2, 1, 204) == 2, "the narrow middle tab reaches both ends");
    check(drag_target(w, 2, 7, 0) == 7, "no such tab");

    {
        ClosedStack s;
        check(!s.pop(), "empty");
        s.push({"", 3, 0});
        check(s.size() == 0, "the demo pushes nothing");
        for (int i = 0; i < 25; i++) s.push({"f" + std::to_string(i), float(i), size_t(i)});
        check(s.size() == ClosedStack::kMaxClosed && ClosedStack::kMaxClosed == 20, "at most 20");
        auto a = s.pop();
        check(a && a->path == "f24" && a->scroll == 24 && a->index == 24, "newest first, with scroll and place");
        std::string last;
        while (auto c = s.pop()) last = c->path;
        check(last == "f5", "the oldest were dropped");
    }
    {
        using V = std::vector<std::string>;
        const std::vector<Source> known = {{"a", "u1"}, {"b", "u2"}, {"c", "u2"}, {"d", "u3"}};
        ReleasePlan p = release_plan(known, {"a"}, {"a"}, {});
        check(p.forget.empty() && p.release.empty(), "closed and still on the stack: kept");
        p = release_plan(known, {"a"}, {"d"}, {});
        check(p.forget == V{"a"} && p.release == V{"u1"}, "left the stack: released");
        p = release_plan(known, {"b"}, {"c"}, {});
        check(p.forget == V{"b"} && p.release.empty(), "another holder of the same source");
        p = release_plan(known, {"b", "c"}, {}, {});
        check(p.forget == (V{"b", "c"}) && p.release == V{"u2"}, "the last holders together: released once");
        p = release_plan(known, {"a", "d"}, {"d"}, {"u1"});
        check(p.forget.empty() && p.release.empty(), "being opened right now: kept");
        p = release_plan(known, {"a", "b", "d"}, {"b"}, {});  // start-up: the last run's closed copies, the restored tabs
        check(p.forget == (V{"a", "d"}) && p.release == (V{"u1", "u3"}), "start-up: only what was held for closed tabs");
        p = release_plan(known, {"nothing"}, {}, {});
        check(p.forget.empty() && p.release.empty(), "a copy without a source");

        ClosedStack s;  // eviction: the 21st entry pushes the first out
        std::vector<Source> many;
        for (int i = 0; i < 21; i++) {
            const std::string n = std::to_string(i);
            many.push_back({"f" + n, "u" + n});
        }
        for (int i = 0; i < 20; i++) s.push({"f" + std::to_string(i), 0, 0});
        const V before = s.paths();
        s.push({"f20", 0, 0});
        p = release_plan(many, before, s.paths(), {});
        check(p.forget == V{"f0"} && p.release == V{"u0"}, "evicted past 20: released");
    }
    {
        Previous p;
        const std::vector<uint64_t> ids = {10, 11, 12};
        check(!p.find(ids, 0), "none yet");
        p.switched(10, 12);
        check(p.find(ids, 2) == std::optional<size_t>(0), "the tab left");
        p.switched(12, 12);
        check(p.id() == 10, "a switch to itself changes nothing");
        p.switched(12, 10);
        check(p.find(ids, 0) == std::optional<size_t>(2), "back and forth");
        check(!p.find({10, 11}, 0), "closed: none");
        check(p.find({12, 10, 11}, 1) == std::optional<size_t>(0), "found wherever it moved");
    }
    // Vertical tab panel (Android phone, spec 35): 52 dp rows, drop target and auto-scroll speed.
    {
        const float rh = 52.0f;
        // 4 rows: centres at 26, 78, 130, 182.
        check(vertical_drag_target(4, rh, 0, 0.0f) == 0 && vertical_drag_target(4, rh, 0, 25.0f) == 0, "vdrag: not past row 1 centre");
        check(vertical_drag_target(4, rh, 0, 27.0f) == 1, "vdrag: bottom crosses row 1 centre");
        check(vertical_drag_target(4, rh, 0, 150.0f) == 3, "vdrag: dragged to bottom");
        check(vertical_drag_target(4, rh, 3, 156.0f) == 3 && vertical_drag_target(4, rh, 3, 129.0f) == 2, "vdrag: up past row 2 centre");
        check(vertical_drag_target(4, rh, 3, 0.0f) == 0, "vdrag: dragged to top");
        // Scrolled list: content coord = pointer_y - grab - list_top + scroll_y
        check(vertical_drag_target(10, rh, 5, 5.0f * rh + 104.0f) == 7, "vdrag: with scroll offset applied");
        check(vertical_drag_target(4, 0.0f, 1, 10.0f) == 1 && vertical_drag_target(4, rh, 9, 10.0f) == 9, "vdrag: invalid args");
        // Auto-scroll speed near top/bottom edge (list [100, 300], edge 36, max_speed 480).
        check(auto_scroll_speed(200.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == 0.0f, "autoscroll: middle is 0");
        check(auto_scroll_speed(100.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == -480.0f, "autoscroll: at top edge is -max");
        check(auto_scroll_speed(80.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == -480.0f, "autoscroll: above top clamped");
        check(auto_scroll_speed(118.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == -240.0f, "autoscroll: halfway into top band");
        check(auto_scroll_speed(300.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == 480.0f, "autoscroll: at bottom edge is +max");
        check(auto_scroll_speed(320.0f, 100.0f, 200.0f, 100.0f, 36.0f, 480.0f) == 480.0f, "autoscroll: below bottom clamped");
        check(auto_scroll_speed(100.0f, 100.0f, 200.0f, 0.0f, 36.0f, 480.0f) == 0.0f, "autoscroll: no scroll range -> 0");
    }
    std::printf(failures ? "%d failed\n" : "tabs: all passed\n", failures);
    return failures ? 1 : 0;
}
