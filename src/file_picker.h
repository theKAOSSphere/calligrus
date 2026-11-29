// Built-in ImGui file picker (Linux fallback when zenity / kdialog are absent).
// Pure directory listing / sorting / filtering model + ImGui modal UI.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace file_picker {

inline constexpr size_t kMaxEntries = 5000;

struct Entry {
    std::string name;
    std::filesystem::path path;
    bool is_dir = false;
    uint64_t size = 0;
};

struct Listing {
    std::filesystem::path dir;
    std::vector<Entry> entries;
    bool truncated = false;
    std::string error;
};

// Pure helpers (unit-tested in file_picker_test.cpp).
bool is_supported_extension(const std::filesystem::path& p);
bool is_hidden_name(const std::string& name);
std::filesystem::path parent_folder(const std::filesystem::path& dir);
std::string format_size(uint64_t bytes);
Listing list_directory(const std::filesystem::path& dir, bool show_all, bool show_hidden,
                       size_t max_entries = kMaxEntries);
int find_jump_index(const std::vector<Entry>& entries, const std::string& prefix, int start_after);
std::filesystem::path initial_folder(const std::filesystem::path& doc_path, const std::filesystem::path& last_folder,
                                     const std::filesystem::path& home_dir);

using DisplayPathFn = std::string (*)(const std::filesystem::path&);

struct State {
    bool open = false;
    bool open_request = false;
    bool new_tab = false;
    bool show_all = false;
    bool show_hidden = false;
    std::filesystem::path current_dir;
    std::filesystem::path last_dir;
    std::filesystem::path home_dir;
    Listing listing;
    int selected = 0;
    bool scroll_to_sel = false;
    char path_buf[4096] = {};
    std::string path_error;
    std::string typeahead;
    double last_type_time = -10.0;

    void navigate(const std::filesystem::path& dir, DisplayPathFn display_fn = nullptr);
    void refresh(DisplayPathFn display_fn = nullptr);
    void open_at(const std::filesystem::path& dir, bool open_in_new_tab, const std::filesystem::path& home = {},
                 DisplayPathFn display_fn = nullptr);
};

// Draw the modal picker when open. Returns the chosen file path on acceptance, or nullopt.
std::optional<std::filesystem::path> draw(State& st, unsigned int weak_col, float scale, bool vim_keys,
                                          DisplayPathFn display_fn = nullptr,
                                          const std::filesystem::path& display_root = {});

}  // namespace file_picker
