// Runtime loader for TeX Gyre Termes OpenType text fonts (Times-based LaTeX classes and packages).
#include "text_font.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace latex {
namespace {

std::unique_ptr<texmath::Font> load_otf_file(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return nullptr;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return nullptr;
    const auto sz = in.tellg();
    if (sz <= 0 || sz > 32 * 1024 * 1024) return nullptr;
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), sz)) return nullptr;
    auto font = std::make_unique<texmath::Font>();
    if (!font->load(std::move(bytes), nullptr, false)) return nullptr;
    return font;
}

std::unique_ptr<TextFontFamily> load_termes_from_dir(const fs::path& dir) {
    auto reg = load_otf_file(dir / "texgyretermes-regular.otf");
    if (!reg) return nullptr;
    auto fam = std::make_unique<TextFontFamily>();
    fam->regular = std::move(reg);
    fam->bold = load_otf_file(dir / "texgyretermes-bold.otf");
    fam->italic = load_otf_file(dir / "texgyretermes-italic.otf");
    fam->bold_italic = load_otf_file(dir / "texgyretermes-bolditalic.otf");
    return fam;
}

std::string run_kpsewhich_termes() {
#if defined(__ANDROID__)
    return {};
#elif defined(_WIN32)
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return {};
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = nullptr;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi{};
    char cmd[] = "kpsewhich texgyretermes-regular.otf";
    BOOL ok = CreateProcessA(nullptr, cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    std::string out;
    if (ok) {
        char buf[512];
        DWORD got = 0;
        while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) {
            out.append(buf, got);
            if (out.size() > 4096) break;
        }
        WaitForSingleObject(pi.hProcess, 3000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    CloseHandle(rd);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
#else
    FILE* pipe = popen("kpsewhich texgyretermes-regular.otf 2>/dev/null", "r");
    if (!pipe) return {};
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof(buf), pipe)) {
        out += buf;
        if (out.size() > 4096) break;
    }
    pclose(pipe);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
#endif
}

std::vector<fs::path> candidate_tex_gyre_dirs() {
    std::vector<fs::path> dirs;
#ifdef _WIN32
    auto add_env = [&](const char* var, const char* rel) {
        if (const char* v = std::getenv(var); v && *v) dirs.push_back(fs::path(v) / rel);
    };
    add_env("LOCALAPPDATA", "Programs/MiKTeX/fonts/opentype/public/tex-gyre");
    add_env("APPDATA", "MiKTeX/fonts/opentype/public/tex-gyre");
    dirs.push_back("C:/Program Files/MiKTeX/fonts/opentype/public/tex-gyre");
    dirs.push_back("C:/Program Files (x86)/MiKTeX/fonts/opentype/public/tex-gyre");
    for (const char* yr : {"2026", "2025", "2024", "2023", "2022"}) {
        dirs.push_back(fs::path("C:/texlive") / yr / "texmf-dist/fonts/opentype/public/tex-gyre");
    }
#elif !defined(__ANDROID__)
    dirs.push_back("/usr/share/texmf/fonts/opentype/public/tex-gyre");
    dirs.push_back("/usr/share/texlive/texmf-dist/fonts/opentype/public/tex-gyre");
    dirs.push_back("/usr/share/fonts/opentype/tex-gyre");
    dirs.push_back("/usr/share/fonts/tex-gyre");
    for (const char* yr : {"2026", "2025", "2024", "2023", "2022"}) {
        dirs.push_back(fs::path("/usr/local/texlive") / yr / "texmf-dist/fonts/opentype/public/tex-gyre");
    }
    dirs.push_back("/Library/TeX/Root/texmf-dist/fonts/opentype/public/tex-gyre");
    if (const char* home = std::getenv("HOME"); home && *home) {
        dirs.push_back(fs::path(home) / "texmf/fonts/opentype/public/tex-gyre");
    }
#endif
    return dirs;
}

}  // namespace

std::unique_ptr<TextFontFamily> load_termes_family(const std::string& override_dir) {
    if (!override_dir.empty()) {
        return load_termes_from_dir(fs::path(override_dir));
    }
    for (const auto& dir : candidate_tex_gyre_dirs()) {
        if (auto fam = load_termes_from_dir(dir)) return fam;
    }
    std::string kpse = run_kpsewhich_termes();
    if (!kpse.empty()) {
        fs::path p(kpse);
        if (auto fam = load_termes_from_dir(p.parent_path())) return fam;
    }
    return nullptr;
}

const TextFontFamily* cached_termes_family() {
    static bool initialized = false;
    static std::unique_ptr<TextFontFamily> fam;
    if (!initialized) {
        initialized = true;
        fam = load_termes_family();
    }
    return fam.get();
}

}  // namespace latex
