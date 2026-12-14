// Preamble parser and environment routing for LaTeX tables and algorithms.
#include "preamble.h"
#include "../texmath/utf.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace latex {
namespace {

constexpr size_t kMaxPreambleSize = 2 * 1024 * 1024;

bool is_ascii_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

void skip_ws_and_comments(std::string_view s, size_t& p) {
    while (p < s.size()) {
        if (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n') {
            ++p;
        } else if (s[p] == '%') {
            while (p < s.size() && s[p] != '\n') ++p;
        } else {
            break;
        }
    }
}

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

// Read a control sequence name (without leading backslash). Assumes s[p] == '\\'.
std::string read_cmd(std::string_view s, size_t& p) {
    if (p >= s.size() || s[p] != '\\') return {};
    ++p;
    if (p >= s.size()) return {};
    size_t start = p;
    if (is_ascii_alpha(s[p])) {
        while (p < s.size() && is_ascii_alpha(s[p])) ++p;
    } else {
        ++p;
    }
    return std::string(s.substr(start, p - start));
}

// Read a balanced group delimited by `open` and `close`. Returns empty if not present.
bool read_group(std::string_view s, size_t& p, char open, char close, std::string& out) {
    skip_ws_and_comments(s, p);
    if (p >= s.size() || s[p] != open) return false;
    ++p;
    size_t start = p;
    int depth = 1;
    while (p < s.size() && depth > 0) {
        if (s[p] == '\\' && p + 1 < s.size()) {
            p += 2;
            continue;
        }
        if (s[p] == '%') {
            while (p < s.size() && s[p] != '\n') ++p;
            continue;
        }
        if (s[p] == open) {
            ++depth;
        } else if (s[p] == close) {
            if (--depth == 0) {
                out.assign(s.substr(start, p - start));
                ++p;
                return true;
            }
        }
        ++p;
    }
    out.assign(s.substr(start, p - start));
    return true;
}

// Read a command name argument either as {\foo} or \foo or {foo}. Returns name without backslash.
std::string read_cmd_arg(std::string_view s, size_t& p) {
    skip_ws_and_comments(s, p);
    std::string val;
    if (p < s.size() && s[p] == '{') {
        read_group(s, p, '{', '}', val);
        val = trim(val);
        if (!val.empty() && val[0] == '\\') val.erase(0, 1);
        return val;
    }
    if (p < s.size() && s[p] == '\\') return read_cmd(s, p);
    return {};
}

std::vector<std::string> split_csv(std::string_view s) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == ',') {
            std::string item = trim(s.substr(start, i - start));
            if (!item.empty()) out.push_back(std::move(item));
            start = i + 1;
        }
    }
    return out;
}

// Parse a TeX length expression into TeX points (1in = 72.27pt, 1cm = 28.45275pt, 1pc = 12pt, 1bp = 1.00375pt).
bool parse_len_pt(std::string_view str, const PageLayout& lay, float& out_pt) {
    std::string s = trim(str);
    if (s.empty()) return false;

    auto check_macro = [&](const char* name, float ref_pt) -> bool {
        size_t pos = s.find(name);
        if (pos == std::string::npos) return false;
        if (pos == 0) {
            out_pt = ref_pt;
            return true;
        }
        char* end = nullptr;
        double mult = std::strtod(s.c_str(), &end);
        if (end && end != s.c_str() && std::isfinite(mult)) {
            out_pt = static_cast<float>(mult) * ref_pt;
            return true;
        }
        if (s[0] == '-' && pos == 1) {
            out_pt = -ref_pt;
            return true;
        }
        return false;
    };
    if (check_macro("\\paperwidth", lay.paperwidth_pt)) return true;
    if (check_macro("\\paperheight", lay.paperheight_pt)) return true;
    if (check_macro("\\textwidth", lay.textwidth_pt)) return true;
    if (check_macro("\\columnwidth", lay.columnwidth_pt)) return true;
    if (check_macro("\\linewidth", lay.columnwidth_pt)) return true;
    if (check_macro("\\columnsep", lay.columnsep_pt)) return true;

    char* end = nullptr;
    double val = std::strtod(s.c_str(), &end);
    if (!end || end == s.c_str() || !std::isfinite(val)) return false;
    while (*end && std::isspace(static_cast<unsigned char>(*end))) ++end;
    std::string unit(end);
    if (unit == "pt") { out_pt = static_cast<float>(val); return true; }
    if (unit == "bp") { out_pt = static_cast<float>(val * 1.00375); return true; }
    if (unit == "pc") { out_pt = static_cast<float>(val * 12.0); return true; }
    if (unit == "in") { out_pt = static_cast<float>(val * 72.27); return true; }
    if (unit == "cm") { out_pt = static_cast<float>(val * 28.45275); return true; }
    if (unit == "mm") { out_pt = static_cast<float>(val * 2.845275); return true; }
    if (unit == "em") { out_pt = static_cast<float>(val * lay.base_font_pt); return true; }
    if (unit == "ex") { out_pt = static_cast<float>(val * lay.base_font_pt * 0.431); return true; }
    if (unit == "sp") { out_pt = static_cast<float>(val / 65536.0); return true; }
    return false;
}

void recompute_columnwidth(PageLayout& lay) {
    if (lay.explicit_columnwidth) return;
    if (lay.twocolumn) {
        lay.columnwidth_pt = std::max(72.0f, (lay.textwidth_pt - lay.columnsep_pt) * 0.5f);
    } else {
        lay.columnwidth_pt = lay.textwidth_pt;
    }
}

bool apply_paper_option(std::string_view opt, PageLayout& lay) {
    if (opt == "letterpaper") { lay.paperwidth_pt = 614.295f; lay.paperheight_pt = 794.97f; return true; }
    if (opt == "a4paper") { lay.paperwidth_pt = 597.508f; lay.paperheight_pt = 845.047f; return true; }
    if (opt == "a5paper") { lay.paperwidth_pt = 421.101f; lay.paperheight_pt = 597.508f; return true; }
    if (opt == "b5paper") { lay.paperwidth_pt = 500.768f; lay.paperheight_pt = 711.319f; return true; }
    if (opt == "legalpaper") { lay.paperwidth_pt = 614.295f; lay.paperheight_pt = 1011.78f; return true; }
    if (opt == "executivepaper") { lay.paperwidth_pt = 523.958f; lay.paperheight_pt = 758.835f; return true; }
    if (opt == "cspaper") { lay.paperwidth_pt = 569.126f; lay.paperheight_pt = 776.903f; return true; }
    return false;
}

// Split key=value options respecting balanced {braces} (e.g. text={15cm,22cm}, hmargin={2cm,3cm}).
std::vector<std::string> split_kv_csv(std::string_view s) {
    std::vector<std::string> out;
    size_t start = 0;
    int depth = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i < s.size()) {
            if (s[i] == '{') ++depth;
            else if (s[i] == '}' && depth > 0) --depth;
        }
        if (i == s.size() || (s[i] == ',' && depth == 0)) {
            std::string item = trim(s.substr(start, i - start));
            if (!item.empty()) out.push_back(std::move(item));
            start = i + 1;
        }
    }
    return out;
}

// Apply \documentclass[opts]{cls} defaults taken from installed .cls/.clo/.rtx files.
void apply_documentclass(const std::string& cls, const std::vector<std::string>& opts, PageLayout& lay) {
    lay = PageLayout{};
    lay.known = true;

    bool has_opt = false;
    auto has = [&](std::string_view name) {
        return std::find(opts.begin(), opts.end(), name) != opts.end();
    };
    (void)has_opt;

    bool landscape = has("landscape");
    for (const auto& opt : opts) apply_paper_option(opt, lay);
    if (landscape) std::swap(lay.paperwidth_pt, lay.paperheight_pt);

    int pt_opt = 10;
    if (has("11pt")) { pt_opt = 11; lay.base_font_pt = 10.95f; }
    else if (has("12pt")) { pt_opt = 12; lay.base_font_pt = 12.0f; }
    else if (has("9pt")) { pt_opt = 9; lay.base_font_pt = 9.0f; }

    lay.twocolumn = has("twocolumn");
    lay.columnsep_pt = 10.0f;

    auto apply_standard_article = [&]() {
        // size10.clo (345pt), size11.clo (360pt), size12.clo (390pt)
        float base = (pt_opt == 12) ? 390.0f : (pt_opt == 11 ? 360.0f : 345.0f);
        float avail = lay.paperwidth_pt - 144.54f;  // \paperwidth - 2in
        if (lay.twocolumn) lay.textwidth_pt = std::min(avail, 2.0f * base);
        else lay.textwidth_pt = std::min(avail, base);
        lay.columnsep_pt = 10.0f;
    };

    lay.caption = CaptionStyle{};
    if (cls == "article" || cls == "report" || cls == "book") {
        apply_standard_article();
    } else if (cls == "IEEEtran") {
        // IEEEtran.cls lines 2608, 2730-2794, 2826-2838:
        // \tablename = TABLE, \footnotesize (0.8), centered.
        lay.twocolumn = !has("onecolumn");
        lay.caption.table_name = "TABLE";
        lay.caption.scale = 0.8f;
        lay.caption.align = CaptionStyle::Align::Center;
        // IEEEtran.cls lines 495 & 500: \rmdefault is ptm (Times), except compsoc non-conference (ppl = Palatino).
        lay.use_times_text = !(has("compsoc") && !has("conference"));
        if (has("compsoc")) {
            lay.caption.table_counter = CaptionStyle::CounterFmt::Arabic;
            if (has("conference")) {
                lay.columnsep_pt = 18.0675f;  // 0.25in
                lay.textwidth_pt = lay.paperwidth_pt - 108.405f;  // 2 * 0.75in
                lay.caption.sep = ". ";
                lay.caption.sep_newline = false;
                lay.caption.text_sc = true;
            } else {
                lay.columnsep_pt = 12.045f;   // 12bp
                lay.textwidth_pt = 505.89f + lay.columnsep_pt;  // 7in + \columnsep
                lay.caption.sep_newline = true;
                lay.caption.label_sans = true;
                lay.caption.text_sans = true;
            }
        } else {
            // Traditional IEEEtran (conference and journal): "TABLE V" on its own line,
            // followed by caption text centered in small caps, \footnotesize.
            lay.columnsep_pt = 12.0f;   // 1pc
            lay.textwidth_pt = 516.0f;  // 43pc (2 x 21pc + 1pc)
            lay.caption.table_counter = CaptionStyle::CounterFmt::UpperRoman;
            lay.caption.sep_newline = true;
            lay.caption.text_sc = true;
        }
        lay.caption_scale = lay.caption.scale;
    } else if (cls == "acmart") {
        // acmart.cls lines 632-708, 884-915:
        bool is_journal = has("acmsmall") || has("acmlarge") || has("acmtog") || has("acmcp") || has("manuscript");
        if (is_journal) {
            lay.caption.scale = 0.9f;  // \small
            lay.caption.label_sans = true;
            lay.caption.text_sans = true;
            lay.caption.sep = ": ";
        } else if (has("sigplan")) {
            lay.caption.scale = 1.0f;
            lay.caption.label_bold = true;
            lay.caption.text_bold = false;
            lay.caption.sep = ". ";
        } else if (has("siggraph")) {
            lay.caption.scale = 1.0f;
            lay.caption.label_bold = true;
            lay.caption.text_italic = true;
            lay.caption.sep = ": ";
        } else if (has("sigchi") || has("sigchi-a")) {
            lay.caption.scale = 0.9f;  // \small
            lay.caption.label_bold = true;
            lay.caption.text_bold = true;
            lay.caption.sep = ": ";
        } else {
            // sigconf (default), acmengage: labelfont={bf}, textfont={bf}, labelsep=colon
            lay.caption.scale = 1.0f;
            lay.caption.label_bold = true;
            lay.caption.text_bold = true;
            lay.caption.sep = ": ";
        }
        lay.caption_scale = lay.caption.scale;
        if (has("sigplan")) {
            lay.paperwidth_pt = 614.295f;
            lay.textwidth_pt = lay.paperwidth_pt - 2.0f * 54.2025f;  // inner/outer 0.75in
            lay.columnsep_pt = 24.0f;  // 2pc
            lay.twocolumn = !has("onecolumn");
        } else if (has("acmtog")) {
            lay.paperwidth_pt = 614.295f;
            lay.textwidth_pt = lay.paperwidth_pt - 104.0f;  // inner/outer 52pt
            lay.columnsep_pt = 24.0f;
            lay.twocolumn = !has("onecolumn");
        } else if (has("acmsmall") || has("acmcp")) {
            lay.paperwidth_pt = 487.8225f;  // 6.75in
            lay.textwidth_pt = lay.paperwidth_pt - 92.0f;  // inner/outer 46pt
            lay.twocolumn = has("twocolumn");
        } else if (has("acmlarge")) {
            lay.paperwidth_pt = 614.295f;
            lay.textwidth_pt = lay.paperwidth_pt - 162.0f;  // inner/outer 81pt
            lay.twocolumn = has("twocolumn");
        } else if (has("manuscript")) {
            lay.paperwidth_pt = 614.295f;
            lay.textwidth_pt = lay.paperwidth_pt * 0.7f;  // geometry default hscale=0.7
            lay.twocolumn = has("twocolumn");
        } else if (has("sigchi-a")) {
            lay.paperwidth_pt = 794.97f;  // 11in
            lay.textwidth_pt = lay.paperwidth_pt - 314.0f - 72.0f;
            lay.columnsep_pt = 20.0f;
            lay.twocolumn = has("twocolumn");
        } else {
            // sigconf (default), siggraph, sigchi, acmengage
            lay.paperwidth_pt = 614.295f;
            lay.textwidth_pt = lay.paperwidth_pt - 108.0f;  // inner/outer 54pt
            lay.columnsep_pt = 24.0f;  // 2pc
            lay.twocolumn = !has("onecolumn");
        }
    } else if (cls == "llncs") {
        // llncs.cls lines 55, 806-816: \small, {\bfseries Table 1.} text
        lay.textwidth_pt = 12.2f * 28.45275f;  // 12.2cm = 347.1235pt
        lay.twocolumn = has("twocolumn");
        lay.caption.scale = 0.9f;
        lay.caption.label_bold = true;
        lay.caption.sep = ". ";
        lay.caption.sep_in_label_font = true;
        lay.caption_scale = lay.caption.scale;
    } else if (cls == "elsarticle") {
        // elsarticle.cls lines 88, 1252-1314: \footnotesize, "Table 1: text"; optional `times` loads txfonts/times.
        lay.caption.scale = 0.8f;
        lay.caption_scale = lay.caption.scale;
        if (has("times")) lay.use_times_text = true;
        if (has("5p")) {
            lay.paperwidth_pt = 597.508f;  // 210mm
            lay.textwidth_pt = 522.0f;
            lay.columnsep_pt = 18.0f;
            lay.twocolumn = !has("onecolumn");
        } else if (has("3p")) {
            lay.paperwidth_pt = 597.508f;
            lay.textwidth_pt = 468.0f;
            lay.columnsep_pt = 24.0f;  // 2pc
            lay.twocolumn = has("twocolumn");
        } else if (has("1p")) {
            lay.paperwidth_pt = 597.508f;
            lay.textwidth_pt = 384.0f;
            lay.twocolumn = false;
        } else {
            // preprint default inherits article (12pt default in elsarticle unless 10pt/11pt specified)
            if (!has("10pt") && !has("11pt")) { pt_opt = 12; lay.base_font_pt = 12.0f; }
            apply_standard_article();
        }
    } else if (cls == "revtex4-2" || cls == "revtex4-1") {
        // revtex4-2.cls lines 6706-6784, 7500: \small, "TABLE I. text"
        lay.caption.table_name = "TABLE";
        lay.caption.table_counter = CaptionStyle::CounterFmt::UpperRoman;
        lay.caption.scale = 0.9f;
        lay.caption.sep = ". ";
        lay.caption_scale = lay.caption.scale;
        if (has("reprint") || has("twocolumn")) {
            lay.twocolumn = true;
            lay.textwidth_pt = 510.0f;   // 42.5pc
            lay.columnsep_pt = 18.0f;    // 1.5pc
        } else if (has("preprint") || pt_opt == 11 || pt_opt == 12) {
            lay.twocolumn = false;
            lay.textwidth_pt = 468.0f;
            lay.columnsep_pt = 10.0f;
        } else {
            lay.twocolumn = false;
            lay.textwidth_pt = 510.0f;   // 42.5pc
            lay.columnsep_pt = 18.0f;
        }
    } else if (cls == "amsart") {
        // amsart.cls lines 231-232, 1354-1391: \scshape label, ". " (\enspace), \normalfont text
        lay.textwidth_pt = 360.0f;  // 30pc
        lay.columnsep_pt = 10.0f;
        lay.twocolumn = has("twocolumn");
        lay.caption.label_sc = true;
        lay.caption.sep = ". ";
    } else {
        // Unknown class: do not mark known so fallback 16 cm stays unless geometry/setlength sets it.
        lay.known = false;
        return;
    }

    recompute_columnwidth(lay);
}

// Apply geometry package options from \usepackage[...]{geometry} or \geometry{...}.
void apply_geometry(std::string_view opt_str, PageLayout& lay) {
    auto items = split_kv_csv(opt_str);
    if (items.empty()) return;
    lay.known = true;

    bool landscape = false;
    bool has_left = false, has_right = false, has_tw = false, has_hscale = false;
    float left_pt = 0.0f, right_pt = 0.0f, tw_pt = 0.0f, hscale = 0.7f;

    for (const auto& item : items) {
        size_t eq = item.find('=');
        std::string key = trim(eq == std::string::npos ? item : item.substr(0, eq));
        std::string val = eq == std::string::npos ? std::string{} : trim(item.substr(eq + 1));
        if (!val.empty() && val.front() == '{' && val.back() == '}') {
            val = trim(val.substr(1, val.size() - 2));
        }

        if (apply_paper_option(key, lay)) continue;
        if (key == "landscape") { landscape = (val != "false"); continue; }
        if (key == "twocolumn") { lay.twocolumn = (val != "false"); continue; }
        if (key == "onecolumn") { lay.twocolumn = (val == "false"); continue; }

        float len = 0.0f;
        if (key == "paperwidth" && parse_len_pt(val, lay, len) && len > 0) {
            lay.paperwidth_pt = len;
        } else if (key == "paperheight" && parse_len_pt(val, lay, len) && len > 0) {
            lay.paperheight_pt = len;
        } else if ((key == "textwidth" || key == "width") && parse_len_pt(val, lay, len) && len > 0) {
            tw_pt = len;
            has_tw = true;
        } else if (key == "text") {
            auto parts = split_csv(val);
            if (!parts.empty() && parse_len_pt(parts[0], lay, len) && len > 0) {
                tw_pt = len;
                has_tw = true;
            }
        } else if (key == "margin" && parse_len_pt(val, lay, len) && len >= 0) {
            left_pt = right_pt = len;
            has_left = has_right = true;
        } else if (key == "hmargin") {
            auto parts = split_csv(val);
            if (parts.size() == 1 && parse_len_pt(parts[0], lay, len) && len >= 0) {
                left_pt = right_pt = len;
                has_left = has_right = true;
            } else if (parts.size() >= 2) {
                float l = 0, r = 0;
                if (parse_len_pt(parts[0], lay, l) && parse_len_pt(parts[1], lay, r)) {
                    left_pt = l;
                    right_pt = r;
                    has_left = has_right = true;
                }
            }
        } else if ((key == "left" || key == "lmargin" || key == "inner") && parse_len_pt(val, lay, len) && len >= 0) {
            left_pt = len;
            has_left = true;
        } else if ((key == "right" || key == "rmargin" || key == "outer") && parse_len_pt(val, lay, len) && len >= 0) {
            right_pt = len;
            has_right = true;
        } else if (key == "hscale") {
            char* end = nullptr;
            double hs = std::strtod(val.c_str(), &end);
            if (end && end != val.c_str() && std::isfinite(hs) && hs > 0.1 && hs <= 1.0) {
                hscale = static_cast<float>(hs);
                has_hscale = true;
            }
        } else if (key == "columnsep" && parse_len_pt(val, lay, len) && len >= 0) {
            lay.columnsep_pt = len;
        }
    }

    if (landscape && lay.paperwidth_pt < lay.paperheight_pt) {
        std::swap(lay.paperwidth_pt, lay.paperheight_pt);
    }
    if (has_tw) {
        lay.textwidth_pt = tw_pt;
    } else if (has_left && has_right) {
        lay.textwidth_pt = std::max(72.0f, lay.paperwidth_pt - left_pt - right_pt);
    } else if (has_left) {
        lay.textwidth_pt = std::max(72.0f, lay.paperwidth_pt - 2.0f * left_pt);
    } else if (has_right) {
        lay.textwidth_pt = std::max(72.0f, lay.paperwidth_pt - 2.0f * right_pt);
    } else if (has_hscale) {
        lay.textwidth_pt = lay.paperwidth_pt * hscale;
    }

    lay.explicit_columnwidth = false;
    recompute_columnwidth(lay);
}

// Apply caption package options (\usepackage[...]{caption} or \captionsetup[table]{...}).
void apply_caption_options(std::string_view opt_str, PageLayout& lay) {
    auto apply_font_list = [&](std::string_view val, bool to_label, bool to_text) {
        std::string s = trim(val);
        if (s.size() >= 2 && s.front() == '{' && s.back() == '}') s = s.substr(1, s.size() - 2);
        for (const auto& tok : split_csv(s)) {
            if (tok == "tiny") lay.caption.scale = 0.5f;
            else if (tok == "scriptsize") lay.caption.scale = 0.7f;
            else if (tok == "footnotesize") lay.caption.scale = 0.8f;
            else if (tok == "small") lay.caption.scale = 0.9f;
            else if (tok == "normalsize") lay.caption.scale = 1.0f;
            else if (tok == "large") lay.caption.scale = 1.2f;
            else if (tok == "Large") lay.caption.scale = 1.44f;
            else if (tok == "bf") { if (to_label) lay.caption.label_bold = true; if (to_text) lay.caption.text_bold = true; }
            else if (tok == "md") { if (to_label) lay.caption.label_bold = false; if (to_text) lay.caption.text_bold = false; }
            else if (tok == "it" || tok == "sl") { if (to_label) lay.caption.label_italic = true; if (to_text) lay.caption.text_italic = true; }
            else if (tok == "up") { if (to_label) lay.caption.label_italic = false; if (to_text) lay.caption.text_italic = false; }
            else if (tok == "sc") { if (to_label) lay.caption.label_sc = true; if (to_text) lay.caption.text_sc = true; }
            else if (tok == "sf") { if (to_label) lay.caption.label_sans = true; if (to_text) lay.caption.text_sans = true; }
            else if (tok == "rm") { if (to_label) lay.caption.label_sans = false; if (to_text) lay.caption.text_sans = false; }
            else if (tok == "normalfont") {
                if (to_label) { lay.caption.label_bold = lay.caption.label_italic = lay.caption.label_sc = lay.caption.label_sans = false; }
                if (to_text) { lay.caption.text_bold = lay.caption.text_italic = lay.caption.text_sc = lay.caption.text_sans = false; }
            }
        }
        lay.caption_scale = lay.caption.scale;
    };

    for (const auto& item : split_kv_csv(opt_str)) {
        size_t eq = item.find('=');
        std::string key = trim(eq == std::string::npos ? std::string_view(item) : std::string_view(item).substr(0, eq));
        std::string val = (eq == std::string::npos) ? std::string{} : trim(std::string_view(item).substr(eq + 1));
        if (val.size() >= 2 && val.front() == '{' && val.back() == '}') val = trim(val.substr(1, val.size() - 2));

        if (key == "font") {
            apply_font_list(val, true, true);
        } else if (key == "labelfont") {
            apply_font_list(val, true, false);
        } else if (key == "textfont") {
            apply_font_list(val, false, true);
        } else if (key == "labelsep") {
            lay.caption.sep_newline = false;
            if (val == "colon") lay.caption.sep = ": ";
            else if (val == "period") lay.caption.sep = ". ";
            else if (val == "space") lay.caption.sep = " ";
            else if (val == "quad") lay.caption.sep = "  ";
            else if (val == "endash") lay.caption.sep = " \xE2\x80\x93 ";
            else if (val == "none") lay.caption.sep = "";
            else if (val == "newline") { lay.caption.sep = ""; lay.caption.sep_newline = true; }
        } else if (key == "justification") {
            if (val == "centering") lay.caption.align = CaptionStyle::Align::Center;
            else if (val == "raggedright" || val == "RaggedRight") lay.caption.align = CaptionStyle::Align::Left;
            else if (val == "raggedleft" || val == "RaggedLeft") lay.caption.align = CaptionStyle::Align::Right;
            else if (val == "justified") lay.caption.align = CaptionStyle::Align::Standard;
        } else if (key == "singlelinecheck") {
            if (val == "false" || val == "off" || val == "no" || val == "0") lay.caption.singlelinecheck = false;
            else if (val == "true" || val == "on" || val == "yes" || val == "1") lay.caption.singlelinecheck = true;
        }
    }
}

void apply_algo2e_options(const std::vector<std::string>& opts, Algo2eOptions& o) {
    // Explicit \usepackage{algorithm2e} starts from algorithm2e's own defaults (plain, noline, no line numbers).
    o = Algo2eOptions{};
    o.linesnumbered = false;
    o.ruled = false;
    o.vlined = false;
    o.from_package = true;
    for (const auto& opt : opts) {
        if (opt == "linesnumbered" || opt == "linesnumberedhidden") {
            o.linesnumbered = true;
            o.lines_hidden = (opt == "linesnumberedhidden");
        } else if (opt == "ruled" || opt == "algoruled" || opt == "boxruled") {
            o.ruled = true;
        } else if (opt == "plain" || opt == "boxed") {
            o.ruled = false;
        } else if (opt == "vlined") {
            o.vlined = true;
            o.lined = false;
            o.noline = false;
            o.noend = true;
        } else if (opt == "lined") {
            o.lined = true;
            o.vlined = false;
            o.noline = false;
        } else if (opt == "noline") {
            o.noline = true;
            o.vlined = false;
            o.lined = false;
        } else if (opt == "noend") {
            o.noend = true;
        } else if (opt == "longend" || opt == "shortend") {
            o.noend = false;
        }
    }
}

void skip_optional_and_braced(std::string_view s, size_t& p, int max_braced) {
    std::string dummy;
    skip_ws_and_comments(s, p);
    if (p < s.size() && s[p] == '*') ++p;
    for (int i = 0; i < 2; ++i) {
        skip_ws_and_comments(s, p);
        if (p < s.size() && s[p] == '[') read_group(s, p, '[', ']', dummy);
    }
    for (int i = 0; i < max_braced; ++i) {
        skip_ws_and_comments(s, p);
        if (p < s.size() && s[p] == '{') read_group(s, p, '{', '}', dummy);
        else break;
    }
}

bool is_strong_preamble_command(std::string_view cmd) {
    static const char* const kCmds[] = {
        "documentclass", "usepackage", "RequirePackage", "LoadClass", "PassOptionsToPackage",
        "SetKwInOut", "SetKwInput", "SetKw", "SetKwData", "SetKwFunction", "SetKwProg",
        "SetKwBlock", "SetKwComment", "SetKwIF", "SetKwFor", "SetKwRepeat", "SetKwSwitch",
        "ResetInOut",
        "SetAlgoLined", "SetAlgoVlined", "SetAlgoNoEnd", "SetAlgoNoLine", "SetAlgoLongEnd",
        "SetAlgoShortEnd", "SetAlgoSkip", "SetAlgoCaptionSeparator", "SetInd", "SetVlineSkip",
        "SetKwSty", "SetArgSty", "SetFuncSty", "SetDataSty", "SetCommentSty", "SetNlSty",
        "DontPrintSemicolon", "PrintSemicolon", "LinesNumbered", "LinesNotNumbered", "LinesNumberedHidden",
        "algrenewcommand", "algnewcommand", "algdef", "algtext", "algrenewcomment",
        "newlength", "setcounter", "newcounter", "definecolor", "colorlet",
        "newtheorem", "theoremstyle", "title", "author", "date", "thanks", "pagestyle",
        "thispagestyle", "hypersetup", "geometry", "graphicspath", "bibliographystyle",
        "makeatletter", "makeatother", "numberwithin", "captionsetup", "lstset", "usetikzlibrary",
        "tikzset", "pgfplotsset", "usepgfplotslibrary", "sisetup", "newlabel", "bibcite", "newif",
        "setmainfont", "setsansfont", "setmonofont",
        "IEEEoverridecommandlockouts", "AtBeginDocument", "DeclareOption", "DeclareRobustCommand",
        "newenvironment", "renewenvironment", "crefname", "Crefname", "autorefname",
        "pdfminorversion", "pdfoutput", "microtypesetup", "setlist",
    };
    for (const char* c : kCmds) {
        if (cmd == c) return true;
    }
    return false;
}

bool is_macro_or_len_command(std::string_view cmd) {
    return cmd == "newcommand" || cmd == "renewcommand" || cmd == "providecommand" ||
           cmd == "DeclareMathOperator" || cmd == "def" || cmd == "gdef" ||
           cmd == "edef" || cmd == "xdef" || cmd == "let" ||
           cmd == "setlength" || cmd == "addtolength";
}

}  // namespace

std::string format_counter(int n, CaptionStyle::CounterFmt fmt) {
    if (fmt == CaptionStyle::CounterFmt::UpperRoman && n > 0 && n < 4000) {
        static const std::pair<int, const char*> kRoman[] = {
            {1000, "M"}, {900, "CM"}, {500, "D"}, {400, "CD"}, {100, "C"}, {90, "XC"}, {50, "L"},
            {40, "XL"},  {10, "X"},   {9, "IX"},  {5, "V"},    {4, "IV"},  {1, "I"},
        };
        std::string out;
        int v = n;
        for (const auto& [num, sym] : kRoman) {
            while (v >= num) { out += sym; v -= num; }
        }
        return out;
    }
    return std::to_string(n);
}

void parse_preamble(std::string_view src, PreambleState& state) {
    if (src.size() > kMaxPreambleSize) src = src.substr(0, kMaxPreambleSize);

    // Stop at \begin{document} if present.
    size_t limit = src.find("\\begin{document}");
    if (limit != std::string_view::npos) src = src.substr(0, limit);

    // First collect standard math/text macros via the 0.7.0 MacroTable collector.
    // Guard against ParseError so malformed preambles never crash.
    std::u32string u32;
    if (texmath::decode_utf8(src, u32)) {
        try {
            texmath::collect_macro_definitions(u32, state.macros);
        } catch (const texmath::ParseError&) {
        }
    }

    size_t p = 0;
    while (p < src.size()) {
        if (src[p] == '%') {
            while (p < src.size() && src[p] != '\n') ++p;
            continue;
        }
        if (src[p] != '\\') {
            ++p;
            continue;
        }
        std::string cmd = read_cmd(src, p);
        if (cmd == "documentclass") {
            std::string opt_str, cls_str;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', opt_str);
            if (read_group(src, p, '{', '}', cls_str)) {
                apply_documentclass(trim(cls_str), split_csv(opt_str), state.layout);
            }
        } else if (cmd == "geometry") {
            std::string opt_str;
            if (read_group(src, p, '{', '}', opt_str)) {
                apply_geometry(opt_str, state.layout);
            }
        } else if (cmd == "captionsetup") {
            std::string target_opt, opt_str;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', target_opt);
            if (read_group(src, p, '{', '}', opt_str)) {
                target_opt = trim(target_opt);
                if (target_opt.empty() || target_opt == "table" || target_opt == "table*") {
                    apply_caption_options(opt_str, state.layout);
                }
            }
        } else if (cmd == "setlength" || cmd == "addtolength") {
            std::string target = read_cmd_arg(src, p);
            std::string val_str;
            if (read_group(src, p, '{', '}', val_str) && !target.empty()) {
                float len_pt = 0.0f;
                if (parse_len_pt(val_str, state.layout, len_pt)) {
                    bool add = (cmd == "addtolength");
                    if (target == "textwidth") {
                        state.layout.known = true;
                        state.layout.textwidth_pt = std::max(72.0f, add ? state.layout.textwidth_pt + len_pt : len_pt);
                        recompute_columnwidth(state.layout);
                    } else if (target == "columnwidth") {
                        state.layout.known = true;
                        state.layout.explicit_columnwidth = true;
                        state.layout.columnwidth_pt = std::max(72.0f, add ? state.layout.columnwidth_pt + len_pt : len_pt);
                    } else if (target == "columnsep") {
                        state.layout.columnsep_pt = std::max(0.0f, add ? state.layout.columnsep_pt + len_pt : len_pt);
                        recompute_columnwidth(state.layout);
                    } else if (target == "tabcolsep") {
                        state.layout.tabcolsep_pt = std::max(0.0f, add ? state.layout.tabcolsep_pt + len_pt : len_pt);
                    }
                }
            }
        } else if (cmd == "newlabel") {
            // Parse \newlabel{key}{{num}{page}} / hyperref 5-field / cleveref key@cref.
            std::string key, fields;
            if (read_group(src, p, '{', '}', key) && read_group(src, p, '{', '}', fields)) {
                key = trim(key);
                size_t fp = 0;
                std::string f1, f2, f3, f4;
                read_group(fields, fp, '{', '}', f1);
                read_group(fields, fp, '{', '}', f2);
                read_group(fields, fp, '{', '}', f3);
                read_group(fields, fp, '{', '}', f4);
                if (key.size() > 5 && key.substr(key.size() - 5) == "@cref") {
                    // cleveref: {[type][n][m]num}
                    std::string base_key = key.substr(0, key.size() - 5);
                    std::string ctype, num = f1;
                    size_t cp = 0;
                    if (cp < f1.size() && f1[cp] == '[') {
                        read_group(f1, cp, '[', ']', ctype);
                        std::string dummy;
                        while (cp < f1.size() && f1[cp] == '[') read_group(f1, cp, '[', ']', dummy);
                        num = trim(f1.substr(cp));
                    }
                    auto& entry = state.aux_labels[base_key];
                    if (entry.num.empty()) entry.num = num;
                    if (!ctype.empty()) entry.type = ctype;
                } else if (!key.empty() && !f1.empty()) {
                    std::string htype;
                    if (!f4.empty()) {
                        size_t dot = f4.find('.');
                        std::string pref = (dot == std::string::npos) ? f4 : f4.substr(0, dot);
                        if (pref == "section" || pref == "subsection" || pref == "subsubsection" ||
                            pref == "chapter" || pref == "table" || pref == "figure" || pref == "equation" ||
                            pref == "algorithm" || pref == "algocf" || pref == "AlgoLine" || pref == "line") {
                            htype = (pref == "algocf") ? "algorithm" : ((pref == "AlgoLine") ? "line" : pref);
                        }
                    }
                    auto& entry = state.aux_labels[key];
                    entry.num = trim(f1);
                    if (!htype.empty() && entry.type.empty()) entry.type = htype;
                }
            }
        } else if (cmd == "bibcite") {
            std::string key, label;
            if (read_group(src, p, '{', '}', key) && read_group(src, p, '{', '}', label)) {
                key = trim(key);
                label = trim(label);
                // natbib writes \bibcite{key}{{num}{year}{{author}}{{}}}, extract first braced group if present.
                if (!label.empty() && label[0] == '{') {
                    size_t lp = 0;
                    std::string first;
                    if (read_group(label, lp, '{', '}', first) && !trim(first).empty()) {
                        label = trim(first);
                    }
                }
                if (!key.empty() && !label.empty()) state.bib_cites[key] = label;
            }
        } else if (cmd == "usepackage" || cmd == "RequirePackage") {
            std::string opt_str, pkg_str;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', opt_str);
            read_group(src, p, '{', '}', pkg_str);
            auto pkgs = split_csv(pkg_str);
            auto opts = split_csv(opt_str);
            for (const auto& pkg : pkgs) {
                if (pkg == "algorithm2e") {
                    apply_algo2e_options(opts, state.algo2e);
                } else if (pkg == "algpseudocode") {
                    for (const auto& opt : opts) {
                        if (opt == "noend") state.algpseudo.noend = true;
                        else if (opt == "end") state.algpseudo.noend = false;
                    }
                } else if (pkg == "geometry") {
                    apply_geometry(opt_str, state.layout);
                } else if (pkg == "caption") {
                    apply_caption_options(opt_str, state.layout);
                } else if (pkg == "times" || pkg == "mathptmx" || pkg == "newtxtext" || pkg == "tgtermes" ||
                           pkg == "txfonts" || pkg == "newtx" || pkg == "ptmx") {
                    state.layout.use_times_text = true;
                }
            }
        } else if (cmd == "SetKwData") {
            std::string k = read_cmd_arg(src, p), v;
            if (read_group(src, p, '{', '}', v) && !k.empty()) {
                state.kw_data[k] = v;
                // Also register as a math macro so $\Dist[v]$ renders in DataSty (\mathsf).
                std::u32string k32, v32;
                if (texmath::decode_utf8(k, k32) && texmath::decode_utf8("\\mathsf{" + v + "}", v32)) {
                    texmath::Macro m;
                    m.body = std::move(v32);
                    state.macros[std::move(k32)] = std::move(m);
                }
            }
        } else if (cmd == "SetKwFunction") {
            std::string k = read_cmd_arg(src, p), v;
            if (read_group(src, p, '{', '}', v) && !k.empty()) {
                state.kw_func[k] = v;
                // Also register as a 1-arg math macro so $u \leftarrow \ExtractMin{\Queue}$ renders in FuncSty.
                std::u32string k32, v32;
                if (texmath::decode_utf8(k, k32) && texmath::decode_utf8("\\mathtt{" + v + "}(#1)", v32)) {
                    texmath::Macro m;
                    m.body = std::move(v32);
                    m.arguments = 1;
                    state.macros[std::move(k32)] = std::move(m);
                }
            }
        } else if (cmd == "SetKwInput") {
            std::string k = read_cmd_arg(src, p), v;
            if (read_group(src, p, '{', '}', v) && !k.empty()) state.kw_input[k] = v;
        } else if (cmd == "SetKwInOut") {
            std::string k = read_cmd_arg(src, p), v;
            if (read_group(src, p, '{', '}', v) && !k.empty()) {
                state.kw_inout[k] = v;
                state.inout_labels.push_back(v);
            }
        } else if (cmd == "ResetInOut") {
            std::string v;
            if (read_group(src, p, '{', '}', v)) {
                state.inout_labels.clear();
                state.inout_labels.push_back(v);
            }
        } else if (cmd == "SetKw") {
            std::string k = read_cmd_arg(src, p), v;
            if (read_group(src, p, '{', '}', v) && !k.empty()) state.kw_simple[k] = v;
        } else if (cmd == "SetKwProg") {
            std::string k = read_cmd_arg(src, p), name, before, after;
            if (read_group(src, p, '{', '}', name)) {
                read_group(src, p, '{', '}', before);
                read_group(src, p, '{', '}', after);
                if (!k.empty()) state.kw_prog[k] = KwProg{name, before, after};
            }
        } else if (cmd == "SetKwBlock") {
            std::string k = read_cmd_arg(src, p), beg, end;
            if (read_group(src, p, '{', '}', beg)) {
                read_group(src, p, '{', '}', end);
                if (!k.empty()) state.kw_block[k] = KwBlock{beg, end};
            }
        } else if (cmd == "SetKwComment") {
            std::string k = read_cmd_arg(src, p), st, en;
            if (read_group(src, p, '{', '}', st)) {
                read_group(src, p, '{', '}', en);
                if (!k.empty()) state.kw_comment[k] = KwComment{st, en};
            }
        } else if (cmd == "SetAlgoLined") {
            state.algo2e.lined = true;
            state.algo2e.vlined = false;
            state.algo2e.noline = false;
        } else if (cmd == "SetAlgoVlined") {
            state.algo2e.vlined = true;
            state.algo2e.lined = false;
            state.algo2e.noline = false;
            state.algo2e.noend = true;
        } else if (cmd == "SetAlgoNoEnd") {
            state.algo2e.noend = true;
        } else if (cmd == "SetAlgoNoLine") {
            state.algo2e.noline = true;
            state.algo2e.vlined = false;
            state.algo2e.lined = false;
        } else if (cmd == "DontPrintSemicolon") {
            state.algo2e.dont_print_semicolon = true;
        } else if (cmd == "PrintSemicolon") {
            state.algo2e.dont_print_semicolon = false;
        } else if (cmd == "LinesNumbered") {
            state.algo2e.linesnumbered = true;
            state.algo2e.lines_hidden = false;
        } else if (cmd == "LinesNotNumbered") {
            state.algo2e.linesnumbered = false;
        } else if (cmd == "LinesNumberedHidden") {
            state.algo2e.linesnumbered = true;
            state.algo2e.lines_hidden = true;
        } else if (cmd == "newcommand" || cmd == "providecommand" || cmd == "DeclareRobustCommand") {
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '*') ++p;
            read_cmd_arg(src, p);
            skip_optional_and_braced(src, p, 1);
        } else if (cmd == "def" || cmd == "gdef" || cmd == "edef" || cmd == "xdef") {
            read_cmd_arg(src, p);
            while (p < src.size() && src[p] != '{' && src[p] != '\n') ++p;
            std::string dummy;
            if (p < src.size() && src[p] == '{') read_group(src, p, '{', '}', dummy);
        } else if (cmd == "author" || cmd == "title" || cmd == "thanks" || cmd == "hypersetup" ||
                   cmd == "pgfplotsset" || cmd == "tikzset" || cmd == "lstset") {
            skip_optional_and_braced(src, p, 1);
        } else if (cmd == "setmainfont") {
            std::string opt, font_name;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', opt);
            if (read_group(src, p, '{', '}', font_name)) {
                std::string low = font_name;
                for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (low.find("termes") != std::string::npos || low.find("times") != std::string::npos) {
                    state.layout.use_times_text = true;
                }
            }
        } else if (cmd == "renewcommand" || cmd == "algrenewcommand" || cmd == "algnewcommand") {
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '*') ++p;
            std::string target = read_cmd_arg(src, p);
            std::string opt;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', opt);
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '[') read_group(src, p, '[', ']', opt);
            std::string body;
            if (read_group(src, p, '{', '}', body) && !target.empty()) {
                if (target == "arraystretch") {
                    char* end = nullptr;
                    double v = std::strtod(trim(body).c_str(), &end);
                    if (end && end != body.c_str() && std::isfinite(v) && v > 0.1 && v <= 10.0) {
                        state.layout.arraystretch = static_cast<float>(v);
                    }
                } else if (target == "rmdefault") {
                    std::string fam = trim(body);
                    if (fam == "ptm" || fam == "qtm" || fam == "ntxtlf" || fam == "ntxosf") {
                        state.layout.use_times_text = true;
                    }
                } else if (target.rfind("algorithmic", 0) == 0 || cmd == "algrenewcommand" || cmd == "algnewcommand") {
                    state.alg_renames[target] = body;
                }
            }
        }
    }
}

bool is_preamble_only(std::string_view src) {
    if (src.size() > kMaxPreambleSize) return false;
    size_t p = 0;
    bool saw_strong_preamble = false;
    bool saw_macro_or_len = false;
    bool saw_top_level_content = false;
    while (p < src.size()) {
        skip_ws_and_comments(src, p);
        if (p >= src.size()) break;
        if (src[p] == '{') {
            std::string dummy;
            read_group(src, p, '{', '}', dummy);
            continue;
        }
        if (src[p] == '[') {
            std::string dummy;
            read_group(src, p, '[', ']', dummy);
            continue;
        }
        if (src[p] != '\\') {
            saw_top_level_content = true;
            if (src[p] == '$') {
                bool dbl = (p + 1 < src.size() && src[p + 1] == '$');
                p += dbl ? 2 : 1;
                while (p < src.size()) {
                    if (src[p] == '\\' && p + 1 < src.size()) { p += 2; continue; }
                    if (src[p] == '$') {
                        if (!dbl) { ++p; break; }
                        if (p + 1 < src.size() && src[p + 1] == '$') { p += 2; break; }
                    }
                    ++p;
                }
            } else {
                ++p;
            }
            continue;
        }
        std::string cmd = read_cmd(src, p);
        if (cmd == "begin") {
            // Any top-level \begin{...} belongs to a body environment, never preamble-only.
            return false;
        }
        if (is_strong_preamble_command(cmd)) saw_strong_preamble = true;
        if (is_macro_or_len_command(cmd)) saw_macro_or_len = true;

        if (cmd == "def" || cmd == "gdef" || cmd == "edef" || cmd == "xdef") {
            read_cmd_arg(src, p);
            while (p < src.size() && src[p] != '{' && src[p] != '\n') ++p;
            std::string dummy;
            if (p < src.size() && src[p] == '{') read_group(src, p, '{', '}', dummy);
        } else if (cmd == "let") {
            read_cmd_arg(src, p);
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '=') ++p;
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '\\') read_cmd(src, p);
            else if (p < src.size()) ++p;
        } else if (cmd == "newif") {
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '\\') read_cmd(src, p);
        } else if (cmd == "newcommand" || cmd == "renewcommand" || cmd == "providecommand" ||
                   cmd == "DeclareMathOperator" || cmd == "DeclareRobustCommand" ||
                   cmd == "algrenewcommand" || cmd == "algnewcommand") {
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '*') ++p;
            read_cmd_arg(src, p);
            skip_optional_and_braced(src, p, 1);
        } else {
            // Skip optional '*', optional '=value' (e.g. \pdfminorversion=4), and any following [...]/'{...}' groups.
            skip_ws_and_comments(src, p);
            if (p < src.size() && src[p] == '*') ++p;
            size_t look = p;
            skip_ws_and_comments(src, look);
            if (look < src.size() && src[look] == '=') {
                p = look + 1;
                skip_ws_and_comments(src, p);
                while (p < src.size() && !std::isspace(static_cast<unsigned char>(src[p])) &&
                       src[p] != '\\' && src[p] != '%' && src[p] != '{' && src[p] != '}') {
                    ++p;
                }
            }
            std::string dummy;
            for (int k = 0; k < 12; ++k) {
                size_t lk = p;
                skip_ws_and_comments(src, lk);
                if (lk < src.size() && src[lk] == '[') {
                    p = lk;
                    read_group(src, p, '[', ']', dummy);
                } else if (lk < src.size() && src[lk] == '{') {
                    p = lk;
                    read_group(src, p, '{', '}', dummy);
                } else {
                    break;
                }
            }
        }
    }
    if (saw_strong_preamble) return true;
    return saw_macro_or_len && !saw_top_level_content;
}

std::string first_environment(std::string_view src) {
    size_t p = 0;
    while (p < src.size()) {
        skip_ws_and_comments(src, p);
        if (p >= src.size()) return {};
        if (src[p] == '\\') {
            size_t save = p;
            std::string cmd = read_cmd(src, p);
            if (cmd == "begin") {
                std::string env;
                if (read_group(src, p, '{', '}', env)) {
                    env = trim(env);
                    if (env == "adjustbox") {
                        std::string dummy;
                        read_group(src, p, '{', '}', dummy);
                        continue;
                    }
                    return env;
                }
                return {};
            }
            // Skip leading grouping/formatting/wrapper commands
            if (cmd == "begingroup" || cmd == "small" || cmd == "footnotesize" || cmd == "scriptsize" ||
                cmd == "tiny" || cmd == "normalsize" || cmd == "large" || cmd == "Large" || cmd == "centering") {
                continue;
            }
            if (cmd == "resizebox" || cmd == "scalebox" || cmd == "adjustbox") {
                std::string dummy;
                if (cmd == "resizebox") {
                    read_group(src, p, '{', '}', dummy);
                    read_group(src, p, '{', '}', dummy);
                } else {
                    read_group(src, p, '{', '}', dummy);
                }
                skip_ws_and_comments(src, p);
                if (p < src.size() && src[p] == '{') {
                    ++p;
                    continue;
                }
            }
            p = save + 1;
            break;
        }
        break;
    }
    return {};
}

bool is_text_environment(std::string_view env) {
    return env == "tabular" || env == "tabular*" || env == "tabularx" || env == "table" || env == "table*" ||
           env == "algorithm" || env == "algorithm*" || env == "algorithm2e" || env == "procedure" ||
           env == "function" || env == "algorithmic";
}

}  // namespace latex
