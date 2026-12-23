// The order of the tabs and what goes with it (spec 34), kept free of ImGui and the window so it can be
// tested from the console (calligrus-tabs-test): moving a tab, where a dragged tab would land, the
// closed tabs that can be reopened, and the previously active tab.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tabs {

// Where the tab at `index` (of `count`) lands when moved `delta` places (+ = right): no wrap, stops at the ends.
size_t shifted(size_t index, int delta, size_t count);

// The new index of the tab that was at `i` after the one at `from` was taken out and put at `to`.
size_t moved_index(size_t i, size_t from, size_t to);

// Take the item at `from` out and put it at `to` (both in range).
template <class T>
void move_item(std::vector<T>& v, size_t from, size_t to) {
    if (from >= v.size() || to >= v.size()) return;
    const auto a = v.begin() + std::ptrdiff_t(from), b = v.begin() + std::ptrdiff_t(to);
    if (from < to) std::rotate(a, a + 1, b + 1);
    else if (to < from) std::rotate(b, a, a + 1);
}

// A row of tabs `widths` wide with `gap` between them; tab `from` is dragged and its left edge is at `left`
// (same coordinates: 0 = the first tab's left edge). The index it would be dropped at: it passes a neighbour
// when its leading edge crosses that neighbour's centre.
size_t drag_target(const std::vector<float>& widths, float gap, size_t from, float left);

// Vertical tab list (phone tab panel, spec 35): rows of height `row_h` (touching, 0 gap).
// `drag_top` is the dragged row's top edge in list-content coordinates (0 = first row top, scroll already added).
// Returns the drop index where it lands (passes a neighbour when its leading edge crosses that neighbour's centre).
size_t vertical_drag_target(size_t count, float row_h, size_t from, float drag_top);

// Auto-scroll speed (px/s, negative = up, positive = down) when a pointer at `pointer_y` is within
// `edge` px of the top or bottom of `[list_top, list_top + list_h]` (and `max_scroll > 0`).
float auto_scroll_speed(float pointer_y, float list_top, float list_h, float max_scroll, float edge, float max_speed);

// The closed tabs that can be reopened (session only), newest last, at most kMaxClosed.
struct Closed {
    std::string path;  // UTF-8
    float scroll = 0;  // points
    size_t index = 0;  // where the tab was
};

class ClosedStack {
public:
    static constexpr size_t kMaxClosed = 20;
    void push(Closed c);  // (the oldest is dropped beyond the limit; an empty path, the built-in demo, is ignored)
    std::optional<Closed> pop();
    size_t size() const { return items_.size(); }
    std::vector<std::string> paths() const {  // the files of the entries, oldest first
        std::vector<std::string> out;
        for (const Closed& c : items_) out.push_back(c.path);
        return out;
    }

private:
    std::deque<Closed> items_;
};

// Android (spec 35): which remembered sources to let go. A private copy has one source (URI). `candidates` are the
// copies that may have stopped being needed (the tab just closed, the entries the closed stack held before),
// `held` the copies of the open tabs and of the closed stack, `live` the sources being opened right now.
struct Source {
    std::string copy, uri;
};
struct ReleasePlan {
    std::vector<std::string> forget;   // copies whose source mapping goes
    std::vector<std::string> release;  // URIs whose permission goes: no held copy maps to them
};
ReleasePlan release_plan(const std::vector<Source>& known, const std::vector<std::string>& candidates,
                         const std::vector<std::string>& held, const std::vector<std::string>& live);

// The tab that was active before the current one, by a tab's id (0 = none).
class Previous {
public:
    void switched(uint64_t from, uint64_t to) {
        if (from != to) id_ = from;
    }
    uint64_t id() const { return id_; }
    void set(uint64_t id) { id_ = id; }

    // Its index among the open tabs' ids; none when it was closed or is the active one.
    std::optional<size_t> find(const std::vector<uint64_t>& ids, size_t active) const;

private:
    uint64_t id_ = 0;
};

}  // namespace tabs
