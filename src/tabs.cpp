#include "tabs.h"

namespace tabs {

size_t shifted(size_t index, int delta, size_t count) {
    if (count == 0) return 0;
    const long long at = static_cast<long long>(std::min(index, count - 1)) + delta;
    return static_cast<size_t>(std::clamp(at, 0LL, static_cast<long long>(count - 1)));
}

size_t moved_index(size_t i, size_t from, size_t to) {
    if (i == from) return to;
    if (from < to && i > from && i <= to) return i - 1;
    if (to < from && i >= to && i < from) return i + 1;
    return i;
}

size_t drag_target(const std::vector<float>& widths, float gap, size_t from, float left) {
    if (from >= widths.size()) return from;
    std::vector<float> centre;
    float x = 0;
    for (float w : widths) {
        centre.push_back(x + w * 0.5f);
        x += w + gap;
    }
    size_t to = from;
    const float right = left + widths[from];
    for (size_t j = from + 1; j < widths.size() && right > centre[j]; j++) to = j;
    for (size_t j = from; j > 0 && left < centre[j - 1]; j--) to = j - 1;
    return to;
}

size_t vertical_drag_target(size_t count, float row_h, size_t from, float drag_top) {
    if (from >= count || row_h <= 0.0f) return from;
    size_t to = from;
    const float drag_bottom = drag_top + row_h;
    for (size_t j = from + 1; j < count && drag_bottom > (float(j) + 0.5f) * row_h; j++) to = j;
    for (size_t j = from; j > 0 && drag_top < (float(j) - 0.5f) * row_h; j--) to = j - 1;
    return to;
}

float auto_scroll_speed(float pointer_y, float list_top, float list_h, float max_scroll, float edge, float max_speed) {
    if (max_scroll <= 0.0f || edge <= 0.0f || max_speed <= 0.0f || list_h <= 0.0f) return 0.0f;
    const float top_band = list_top + edge;
    const float bot_band = list_top + list_h - edge;
    if (pointer_y < top_band) {
        const float t = std::clamp((top_band - pointer_y) / edge, 0.0f, 1.0f);
        return -max_speed * t;
    }
    if (pointer_y > bot_band) {
        const float t = std::clamp((pointer_y - bot_band) / edge, 0.0f, 1.0f);
        return max_speed * t;
    }
    return 0.0f;
}

void ClosedStack::push(Closed c) {
    if (c.path.empty()) return;
    items_.push_back(std::move(c));
    if (items_.size() > kMaxClosed) items_.pop_front();
}

std::optional<Closed> ClosedStack::pop() {
    if (items_.empty()) return std::nullopt;
    Closed c = std::move(items_.back());
    items_.pop_back();
    return c;
}

ReleasePlan release_plan(const std::vector<Source>& known, const std::vector<std::string>& candidates,
                         const std::vector<std::string>& held, const std::vector<std::string>& live) {
    const auto has = [](const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); };
    std::vector<std::string> needed = live;  // the URIs that stay
    for (const Source& s : known)
        if (has(held, s.copy)) needed.push_back(s.uri);
    ReleasePlan plan;
    for (const Source& s : known) {
        if (!has(candidates, s.copy) || has(held, s.copy) || has(live, s.uri)) continue;
        plan.forget.push_back(s.copy);
        if (!has(needed, s.uri) && !has(plan.release, s.uri)) plan.release.push_back(s.uri);
    }
    return plan;
}

std::optional<size_t> Previous::find(const std::vector<uint64_t>& ids, size_t active) const {
    for (size_t i = 0; i < ids.size(); i++)
        if (ids[i] == id_ && i != active) return i;
    return std::nullopt;
}

}  // namespace tabs
