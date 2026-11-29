#include "file_picker.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace fs = std::filesystem;

namespace file_picker {
namespace {

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return s;
}

std::string path_to_utf8(const fs::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

void set_path_buf(char (&buf)[4096], const std::string& text) {
    const size_t n = std::min(text.size(), sizeof(buf) - 1);
    std::memcpy(buf, text.data(), n);
    buf[n] = '\0';
}

bool ci_less(const std::string& a, const std::string& b) {
    const std::string la = to_lower_ascii(a);
    const std::string lb = to_lower_ascii(b);
    if (la != lb) return la < lb;
    return a < b;
}

}  // namespace

bool is_supported_extension(const fs::path& p) {
    const std::string ext = to_lower_ascii(path_to_utf8(p.extension()));
    return ext == ".md" || ext == ".markdown" || ext == ".org" || ext == ".txt" || ext == ".csv" ||
           ext == ".tsv" || ext == ".log";
}

bool is_hidden_name(const std::string& name) { return !name.empty() && name[0] == '.'; }

fs::path parent_folder(const fs::path& dir) {
    if (dir.empty()) return {};
    const fs::path clean = dir.lexically_normal();
    // Avoid turning "/foo/" into "/foo" on the first Up press because of a trailing separator.
    const fs::path trimmed =
        (clean.filename().empty() && clean != clean.root_path()) ? clean.parent_path() : clean;
    const fs::path parent = trimmed.parent_path();
    return parent.empty() ? trimmed : parent;
}

std::string format_size(uint64_t bytes) {
    char buf[32];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", double(bytes) / 1024.0);
    } else if (bytes < 1024ULL * 1024 * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

Listing list_directory(const fs::path& dir, bool show_all, bool show_hidden, size_t max_entries) {
    Listing out;
    out.dir = dir;
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        out.error = "Folder not found";
        return out;
    }

    fs::directory_iterator it(dir, fs::directory_options::follow_directory_symlink, ec);
    if (ec) {
        out.error = "Cannot read folder: " + ec.message();
        return out;
    }

    for (const auto& de : it) {
        const std::string name = path_to_utf8(de.path().filename());
        if (name.empty()) continue;
        if (!show_hidden && is_hidden_name(name)) continue;

        std::error_code entry_ec;
        const bool is_dir = fs::is_directory(de.path(), entry_ec);
        if (!is_dir && !show_all && !is_supported_extension(de.path())) continue;

        if (out.entries.size() >= max_entries) {
            out.truncated = true;
            break;
        }

        uint64_t size = 0;
        if (!is_dir) {
            const uintmax_t sz = fs::file_size(de.path(), entry_ec);
            size = entry_ec ? 0 : static_cast<uint64_t>(sz);
        }
        out.entries.push_back(Entry{name, de.path(), is_dir, size});
    }

    std::sort(out.entries.begin(), out.entries.end(), [](const Entry& a, const Entry& b) {
        if (a.is_dir != b.is_dir) return a.is_dir;
        return ci_less(a.name, b.name);
    });
    return out;
}

int find_jump_index(const std::vector<Entry>& entries, const std::string& prefix, int start_after) {
    if (entries.empty() || prefix.empty()) return -1;
    const std::string lp = to_lower_ascii(prefix);
    const int n = int(entries.size());
    const int first = (start_after >= 0 && start_after < n) ? (start_after + 1) % n : 0;
    for (int step = 0; step < n; step++) {
        const int idx = (first + step) % n;
        const std::string ln = to_lower_ascii(entries[size_t(idx)].name);
        if (ln.size() >= lp.size() && ln.compare(0, lp.size(), lp) == 0) return idx;
    }
    return -1;
}

fs::path initial_folder(const fs::path& doc_path, const fs::path& last_folder, const fs::path& home_dir) {
    std::error_code ec;
    if (!doc_path.empty()) {
        fs::path parent = fs::absolute(doc_path, ec).parent_path();
        if (!ec && !parent.empty() && fs::is_directory(parent, ec)) return parent;
    }
    if (!last_folder.empty() && fs::is_directory(last_folder, ec)) return last_folder;
    if (!home_dir.empty() && fs::is_directory(home_dir, ec)) return home_dir;
    fs::path cwd = fs::current_path(ec);
    return ec ? fs::path(".") : cwd;
}

void State::navigate(const fs::path& dir, DisplayPathFn display_fn) {
    std::error_code ec;
    fs::path target = dir;
    if (!target.empty()) {
        fs::path abs = fs::absolute(target, ec);
        if (!ec) target = abs.lexically_normal();
    }
    current_dir = target;
    path_error.clear();
    typeahead.clear();
    refresh(display_fn);
    selected = listing.entries.empty() ? -1 : 0;
    scroll_to_sel = true;
}

void State::refresh(DisplayPathFn display_fn) {
    listing = list_directory(current_dir, show_all, show_hidden);
    const std::string shown = display_fn ? display_fn(current_dir) : path_to_utf8(current_dir);
    set_path_buf(path_buf, shown);
    if (listing.entries.empty()) selected = -1;
    else if (selected < 0) selected = 0;
    else if (selected >= int(listing.entries.size())) selected = int(listing.entries.size()) - 1;
}

void State::open_at(const fs::path& dir, bool open_in_new_tab, const fs::path& home, DisplayPathFn display_fn) {
    new_tab = open_in_new_tab;
    home_dir = home;
    open = true;
    open_request = true;
    navigate(dir, display_fn);
}

std::optional<fs::path> draw(State& st, unsigned int weak_col, float scale, bool vim_keys, DisplayPathFn display_fn,
                             const fs::path& display_root) {
    if (st.open_request) {
        st.open_request = false;
        ImGui::OpenPopup("Open file##file_picker");
    }
    if (!st.open) return std::nullopt;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::clamp(vp->WorkSize.x * 0.70f, 360.0f * scale, 900.0f * scale);
    const float h = std::clamp(vp->WorkSize.y * 0.70f, 280.0f * scale, 700.0f * scale);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * scale, 6.0f * scale));

    std::optional<fs::path> chosen;
    bool keep_open = st.open;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::BeginPopupModal("Open file##file_picker", &keep_open, flags)) {
        // --- top bar: Up, Home, editable path bar ---
        if (ImGui::Button("Up")) st.navigate(parent_folder(st.current_dir), display_fn);
        ImGui::SameLine();
        if (ImGui::Button("Home") && !st.home_dir.empty()) st.navigate(st.home_dir, display_fn);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0f);
        const bool submitted =
            ImGui::InputText("##picker_path", st.path_buf, sizeof(st.path_buf), ImGuiInputTextFlags_EnterReturnsTrue);
        const bool path_active = ImGui::IsItemActive();

        if (submitted) {
            const std::string raw(st.path_buf);
            fs::path p(std::u8string(raw.begin(), raw.end()));
            if (p.is_relative()) {
                p = (!display_root.empty() ? (display_root / p) : (st.current_dir / p));
            }
            std::error_code ec;
            if (fs::is_directory(p, ec)) {
                st.navigate(p, display_fn);
            } else if (fs::is_regular_file(p, ec)) {
                chosen = fs::absolute(p, ec).lexically_normal();
                st.last_dir = chosen->parent_path();
                st.open = false;
                ImGui::CloseCurrentPopup();
            } else {
                st.path_error = "Path not found";
            }
        }

        if (!st.path_error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, weak_col);
            ImGui::TextUnformatted(st.path_error.c_str());
            ImGui::PopStyleColor();
        }

        // --- keyboard navigation when path bar is not editing ---
        if (!path_active && !chosen) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                st.open = false;
                ImGui::CloseCurrentPopup();
            }
            const int n = int(st.listing.entries.size());
            if (n > 0) {
                if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || (vim_keys && ImGui::IsKeyPressed(ImGuiKey_J))) {
                    st.selected = std::min(std::max(st.selected, 0) + 1, n - 1);
                    st.scroll_to_sel = true;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || (vim_keys && ImGui::IsKeyPressed(ImGuiKey_K))) {
                    st.selected = std::max(std::max(st.selected, 0) - 1, 0);
                    st.scroll_to_sel = true;
                }
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
                st.navigate(parent_folder(st.current_dir), display_fn);
            }
            if ((ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) && st.selected >= 0 &&
                st.selected < int(st.listing.entries.size())) {
                const Entry e = st.listing.entries[size_t(st.selected)];
                if (e.is_dir) {
                    st.navigate(e.path, display_fn);
                } else {
                    chosen = e.path;
                    st.last_dir = st.current_dir;
                    st.open = false;
                    ImGui::CloseCurrentPopup();
                }
            }

            // Typeahead prefix jump
            const ImGuiIO& io = ImGui::GetIO();
            for (int qi = 0; qi < io.InputQueueCharacters.Size; qi++) {
                const ImWchar ch = io.InputQueueCharacters[qi];
                if (ch < 32 || ch >= 127) continue;
                const char c = char(ch);
                if (vim_keys && (c == 'j' || c == 'k' || c == 'J' || c == 'K')) continue;
                const double now = ImGui::GetTime();
                if (now - st.last_type_time > 0.8) st.typeahead.clear();
                st.last_type_time = now;
                st.typeahead.push_back(c);
                const int hit = find_jump_index(st.listing.entries, st.typeahead,
                                                st.typeahead.size() == 1 ? st.selected : st.selected - 1);
                if (hit >= 0) {
                    st.selected = hit;
                    st.scroll_to_sel = true;
                }
            }
        }

        // --- middle: file list ---
        const float footer_h = ImGui::GetFrameHeightWithSpacing() + (st.listing.truncated ? ImGui::GetTextLineHeightWithSpacing() : 0.0f);
        const float list_h = std::max(80.0f * scale, ImGui::GetContentRegionAvail().y - footer_h);
        if (ImGui::BeginChild("##picker_list", ImVec2(0.0f, list_h), ImGuiChildFlags_Borders)) {
            if (!st.listing.error.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, weak_col);
                ImGui::TextUnformatted(st.listing.error.c_str());
                ImGui::PopStyleColor();
            } else if (st.listing.entries.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, weak_col);
                ImGui::TextUnformatted("Empty folder");
                ImGui::PopStyleColor();
            } else {
                const float avail_w = ImGui::GetContentRegionAvail().x;
                for (int i = 0; i < int(st.listing.entries.size()); i++) {
                    const Entry& e = st.listing.entries[size_t(i)];
                    const std::string label = e.is_dir ? (e.name + "/") : e.name;
                    ImGui::PushID(i);
                    const bool is_sel = (i == st.selected);
                    const float row_right = ImGui::GetCursorPosX() + avail_w;
                    if (ImGui::Selectable(label.c_str(), is_sel, ImGuiSelectableFlags_AllowDoubleClick,
                                          ImVec2(avail_w, 0.0f))) {
                        st.selected = i;
                        if (ImGui::IsMouseDoubleClicked(0)) {
                            if (e.is_dir) {
                                st.navigate(e.path, display_fn);
                                ImGui::PopID();
                                break;
                            } else {
                                chosen = e.path;
                                st.last_dir = st.current_dir;
                                st.open = false;
                                ImGui::CloseCurrentPopup();
                            }
                        }
                    }
                    if (is_sel && st.scroll_to_sel) {
                        ImGui::SetScrollHereY(0.5f);
                        st.scroll_to_sel = false;
                    }
                    if (!e.is_dir) {
                        const std::string sz = format_size(e.size);
                        const float sz_w = ImGui::CalcTextSize(sz.c_str()).x;
                        ImGui::SameLine();
                        ImGui::SetCursorPosX(std::max(0.0f, row_right - sz_w - 6.0f * scale));
                        ImGui::PushStyleColor(ImGuiCol_Text, weak_col);
                        ImGui::TextUnformatted(sz.c_str());
                        ImGui::PopStyleColor();
                    }
                    ImGui::PopID();
                    if (chosen) break;
                }
            }
        }
        ImGui::EndChild();

        if (st.listing.truncated) {
            ImGui::PushStyleColor(ImGuiCol_Text, weak_col);
            ImGui::Text("Showing first %zu entries", kMaxEntries);
            ImGui::PopStyleColor();
        }

        // --- bottom bar: All files, Hidden, Cancel, Open ---
        if (ImGui::Checkbox("All files", &st.show_all)) st.refresh(display_fn);
        ImGui::SameLine();
        if (ImGui::Checkbox("Hidden", &st.show_hidden)) st.refresh(display_fn);

        const float cancel_w = ImGui::CalcTextSize("Cancel").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float open_w = ImGui::CalcTextSize("Open").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float buttons_w = cancel_w + open_w + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine();
        const float right_gap = ImGui::GetContentRegionAvail().x - buttons_w;
        if (right_gap > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + right_gap);
        if (ImGui::Button("Cancel")) {
            st.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        const bool can_open = st.selected >= 0 && st.selected < int(st.listing.entries.size());
        ImGui::BeginDisabled(!can_open);
        if (ImGui::Button("Open") && can_open) {
            const Entry e = st.listing.entries[size_t(st.selected)];
            if (e.is_dir) {
                st.navigate(e.path, display_fn);
            } else {
                chosen = e.path;
                st.last_dir = st.current_dir;
                st.open = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndDisabled();

        if (!keep_open) {
            st.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else {
        st.open = false;
    }

    ImGui::PopStyleVar(2);
    return chosen;
}

}  // namespace file_picker
