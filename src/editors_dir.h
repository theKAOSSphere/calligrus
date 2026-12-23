// Where the editor plugins (the repository's editors/ folder) are, for `calligrus --editors-dir`. Pure: the caller
// passes the folder of the running program and says which folders exist.
#pragma once

#include <filesystem>
#include <optional>

namespace editors_dir {

// The first that exists: <exe_dir>/editors (the Windows zip and the Linux archives), <exe_dir>/../share/calligrus/editors
// (an install, program in <prefix>/bin), and, only for a program in <prefix>/libexec/calligrus (the Termux package,
// whose bin/calligrus is a launcher script), <prefix>/share/calligrus/editors. Native separators.
template <class IsDir>
std::optional<std::filesystem::path> find(const std::filesystem::path& exe_dir, IsDir is_dir) {
    auto check = [&](std::filesystem::path p) -> std::optional<std::filesystem::path> {
        p.make_preferred();
        if (!is_dir(p)) return std::nullopt;
        return p;
    };
    if (exe_dir.empty()) return std::nullopt;
    if (auto p = check(exe_dir / "editors")) return p;
    const auto parent = exe_dir.parent_path();
    if (auto p = check(parent / "share" / "calligrus" / "editors")) return p;
    if (exe_dir.filename() == "calligrus" && parent.filename() == "libexec")
        return check(parent.parent_path() / "share" / "calligrus" / "editors");
    return std::nullopt;
}

}  // namespace editors_dir
