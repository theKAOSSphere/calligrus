// LaTeX text-mode reader implementation.
#include "text_reader.h"
#include "../texmath/utf.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace latex {
namespace {

constexpr int kMaxDepth = 64;
constexpr size_t kMaxOutputChars = 512 * 1024;
constexpr size_t kMaxInputBytes = 2 * 1024 * 1024;

bool is_ascii_alpha(char32_t c) {
    return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z');
}

// Precompose common LaTeX accents with base Latin letters.
char32_t compose_accent(char32_t accent, char32_t base) {
    if (base == U'\u0131') base = U'i';  // \i -> dotless i takes accent as i
    if (base == U'\u0237') base = U'j';
    struct Entry { char32_t acc; char32_t base; char32_t out; };
    static constexpr Entry kTable[] = {
        {U'\'', U'a', 0x00E1}, {U'\'', U'e', 0x00E9}, {U'\'', U'i', 0x00ED}, {U'\'', U'o', 0x00F3},
        {U'\'', U'u', 0x00FA}, {U'\'', U'y', 0x00FD}, {U'\'', U'c', 0x0107}, {U'\'', U'n', 0x0144},
        {U'\'', U's', 0x015B}, {U'\'', U'z', 0x017A},
        {U'\'', U'A', 0x00C1}, {U'\'', U'E', 0x00C9}, {U'\'', U'I', 0x00CD}, {U'\'', U'O', 0x00D3},
        {U'\'', U'U', 0x00DA}, {U'\'', U'Y', 0x00DD}, {U'\'', U'C', 0x0106}, {U'\'', U'N', 0x0143},
        {U'`', U'a', 0x00E0},  {U'`', U'e', 0x00E8},  {U'`', U'i', 0x00EC},  {U'`', U'o', 0x00F2},
        {U'`', U'u', 0x00F9},
        {U'`', U'A', 0x00C0},  {U'`', U'E', 0x00C8},  {U'`', U'I', 0x00CC},  {U'`', U'O', 0x00D2},
        {U'`', U'U', 0x00D9},
        {U'^', U'a', 0x00E2},  {U'^', U'e', 0x00EA},  {U'^', U'i', 0x00EE},  {U'^', U'o', 0x00F4},
        {U'^', U'u', 0x00FB},  {U'^', U'c', 0x0109},  {U'^', U's', 0x015D},
        {U'^', U'A', 0x00C2},  {U'^', U'E', 0x00CA},  {U'^', U'I', 0x00CE},  {U'^', U'O', 0x00D4},
        {U'^', U'U', 0x00DB},
        {U'"', U'a', 0x00E4},  {U'"', U'e', 0x00EB},  {U'"', U'i', 0x00EF},  {U'"', U'o', 0x00F6},
        {U'"', U'u', 0x00FC},  {U'"', U'y', 0x00FF},
        {U'"', U'A', 0x00C4},  {U'"', U'E', 0x00CB},  {U'"', U'I', 0x00CF},  {U'"', U'O', 0x00D6},
        {U'"', U'U', 0x00DC},  {U'"', U'Y', 0x0178},
        {U'~', U'a', 0x00E3},  {U'~', U'n', 0x00F1},  {U'~', U'o', 0x00F5},
        {U'~', U'A', 0x00C3},  {U'~', U'N', 0x00D1},  {U'~', U'O', 0x00D5},
        {U'=', U'a', 0x0101},  {U'=', U'e', 0x0113},  {U'=', U'i', 0x012B},  {U'=', U'o', 0x014D},
        {U'=', U'u', 0x016B},
        {U'=', U'A', 0x0100},  {U'=', U'E', 0x0112},  {U'=', U'I', 0x012A},  {U'=', U'O', 0x014C},
        {U'=', U'U', 0x016A},
        {U'.', U'c', 0x010B},  {U'.', U'e', 0x0117},  {U'.', U'g', 0x0121},  {U'.', U'z', 0x017C},
        {U'.', U'I', 0x0130},  {U'.', U'Z', 0x017B},
        {U'u', U'a', 0x0103},  {U'u', U'e', 0x0115},  {U'u', U'g', 0x011F},  {U'u', U'i', 0x012D},
        {U'u', U'o', 0x014F},  {U'u', U'u', 0x016D},
        {U'v', U'c', 0x010D},  {U'v', U'd', 0x010F},  {U'v', U'e', 0x011B},  {U'v', U'n', 0x0148},
        {U'v', U'r', 0x0159},  {U'v', U's', 0x0161},  {U'v', U't', 0x0165},  {U'v', U'z', 0x017E},
        {U'v', U'C', 0x010C},  {U'v', U'S', 0x0160},  {U'v', U'Z', 0x017D},
        {U'H', U'o', 0x0151},  {U'H', U'u', 0x0171},  {U'H', U'O', 0x0150},  {U'H', U'U', 0x0170},
        {U'c', U'c', 0x00E7},  {U'c', U'C', 0x00C7},  {U'c', U's', 0x015F},  {U'c', U'S', 0x015E},
        {U'r', U'a', 0x00E5},  {U'r', U'A', 0x00C5},  {U'r', U'u', 0x016F},  {U'r', U'U', 0x016E},
    };
    for (const auto& e : kTable) {
        if (e.acc == accent && e.base == base) return e.out;
    }
    return base;
}

class TextReader {
public:
    TextReader(const TextReadOptions& opts) : opts_(opts) {}

    std::vector<TextSpan> parse(const std::u32string& src) {
        TextFormat fmt = opts_.initial_format;
        parse_slice(src, 0, src.size(), fmt, 0);
        return std::move(out_);
    }

private:
    const TextReadOptions& opts_;
    std::vector<TextSpan> out_;
    size_t total_chars_ = 0;

    void emit_char(char32_t c, const TextFormat& fmt) {
        if (total_chars_ >= kMaxOutputChars) return;
        ++total_chars_;
        TextStyle st = fmt.style();
        if (!out_.empty() && out_.back().kind == TextSpan::Kind::Text && out_.back().style == st &&
            out_.back().underline == fmt.underline && out_.back().scale == fmt.scale) {
            out_.back().text.push_back(c);
        } else {
            TextSpan sp;
            sp.kind = TextSpan::Kind::Text;
            sp.text.push_back(c);
            sp.style = st;
            sp.underline = fmt.underline;
            sp.scale = fmt.scale;
            out_.push_back(std::move(sp));
        }
    }

    void emit_str(std::u32string_view s, const TextFormat& fmt) {
        for (char32_t c : s) emit_char(c, fmt);
    }

    void emit_ascii(std::string_view s, const TextFormat& fmt) {
        for (unsigned char c : s) emit_char(static_cast<char32_t>(c), fmt);
    }

    void emit_space(float em, bool nbsp, const TextFormat& fmt) {
        if (total_chars_ >= kMaxOutputChars) return;
        ++total_chars_;
        TextSpan sp;
        sp.kind = TextSpan::Kind::Space;
        sp.space_em = em;
        sp.nbsp = nbsp;
        sp.style = fmt.style();
        sp.underline = fmt.underline;
        sp.scale = fmt.scale;
        out_.push_back(std::move(sp));
    }

    void emit_math(std::u32string math_src, const TextFormat& fmt) {
        if (total_chars_ >= kMaxOutputChars) return;
        total_chars_ += math_src.size();
        TextSpan sp;
        sp.kind = TextSpan::Kind::Math;
        sp.text = std::move(math_src);
        sp.style = fmt.style();
        sp.underline = fmt.underline;
        sp.scale = fmt.scale;
        out_.push_back(std::move(sp));
    }

    void emit_linebreak(const TextFormat& fmt) {
        if (total_chars_ >= kMaxOutputChars) return;
        ++total_chars_;
        TextSpan sp;
        sp.kind = TextSpan::Kind::LineBreak;
        sp.scale = fmt.scale;
        out_.push_back(std::move(sp));
    }

    static void skip_ws(const std::u32string& s, size_t& p, size_t end) {
        while (p < end && (s[p] == U' ' || s[p] == U'\t' || s[p] == U'\r' || s[p] == U'\n')) ++p;
    }

    static std::u32string read_cmd(const std::u32string& s, size_t& p, size_t end) {
        if (p >= end || s[p] != U'\\') return {};
        ++p;
        if (p >= end) return {};
        size_t start = p;
        if (is_ascii_alpha(s[p])) {
            while (p < end && is_ascii_alpha(s[p])) ++p;
            size_t cmd_end = p;
            // TeX swallows spaces/tabs immediately following an alphabetic control word.
            while (p < end && (s[p] == U' ' || s[p] == U'\t')) ++p;
            return s.substr(start, cmd_end - start);
        }
        ++p;
        return s.substr(start, p - start);
    }

    static bool read_group(const std::u32string& s, size_t& p, size_t end, char32_t open, char32_t close,
                           std::u32string& out) {
        skip_ws(s, p, end);
        if (p >= end || s[p] != open) return false;
        ++p;
        size_t start = p;
        int depth = 1;
        while (p < end && depth > 0) {
            if (s[p] == U'\\' && p + 1 < end) {
                p += 2;
                continue;
            }
            if (s[p] == U'%') {
                while (p < end && s[p] != U'\n') ++p;
                continue;
            }
            if (s[p] == open) {
                ++depth;
            } else if (s[p] == close) {
                if (--depth == 0) {
                    out = s.substr(start, p - start);
                    ++p;
                    return true;
                }
            }
            ++p;
        }
        // Unbalanced group closes at end of input.
        out = s.substr(start, p - start);
        return true;
    }

    // Read a single TeX argument: either a {group} or a single character/command.
    static std::u32string read_arg(const std::u32string& s, size_t& p, size_t end) {
        skip_ws(s, p, end);
        if (p >= end) return {};
        std::u32string g;
        if (s[p] == U'{') {
            read_group(s, p, end, U'{', U'}', g);
            return g;
        }
        if (s[p] == U'\\') {
            size_t start = p;
            read_cmd(s, p, end);
            return s.substr(start, p - start);
        }
        return s.substr(p++, 1);
    }

    void parse_slice(const std::u32string& s, size_t start, size_t end, TextFormat& fmt, int depth) {
        if (depth > kMaxDepth || total_chars_ >= kMaxOutputChars) return;
        size_t p = start;
        while (p < end && total_chars_ < kMaxOutputChars) {
            char32_t c = s[p];
            if (c == U'%') {
                while (p < end && s[p] != U'\n') ++p;
                if (p < end && s[p] == U'\n') ++p;
                continue;
            }
            if (c == U'{') {
                std::u32string grp;
                read_group(s, p, end, U'{', U'}', grp);
                TextFormat inner = fmt;
                parse_slice(grp, 0, grp.size(), inner, depth + 1);
                continue;
            }
            if (c == U'}') {
                // Stray closing brace: ignore (never fail).
                ++p;
                continue;
            }
            if (c == U'~') {
                emit_space(0.33f, true, fmt);
                ++p;
                continue;
            }
            if (c == U' ' || c == U'\t' || c == U'\r' || c == U'\n') {
                while (p < end && (s[p] == U' ' || s[p] == U'\t' || s[p] == U'\r' || s[p] == U'\n')) ++p;
                emit_char(U' ', fmt);
                continue;
            }
            if (c == U'$') {
                bool dbl = (p + 1 < end && s[p + 1] == U'$');
                p += dbl ? 2 : 1;
                size_t mstart = p;
                while (p < end) {
                    if (s[p] == U'\\' && p + 1 < end) {
                        p += 2;
                        continue;
                    }
                    if (s[p] == U'$') {
                        if (!dbl) break;
                        if (p + 1 < end && s[p + 1] == U'$') break;
                    }
                    ++p;
                }
                std::u32string msrc = s.substr(mstart, p - mstart);
                if (p < end) p += dbl ? 2 : 1;
                emit_math(std::move(msrc), fmt);
                continue;
            }
            if (!fmt.mono) {
                if (c == U'-' && p + 1 < end && s[p + 1] == U'-') {
                    if (p + 2 < end && s[p + 2] == U'-') {
                        emit_char(0x2014, fmt);  // em-dash
                        p += 3;
                    } else {
                        emit_char(0x2013, fmt);  // en-dash
                        p += 2;
                    }
                    continue;
                }
                if (c == U'`') {
                    if (p + 1 < end && s[p + 1] == U'`') {
                        emit_char(0x201C, fmt);  // “
                        p += 2;
                    } else {
                        emit_char(0x2018, fmt);  // ‘
                        ++p;
                    }
                    continue;
                }
                if (c == U'\'') {
                    if (p + 1 < end && s[p + 1] == U'\'') {
                        emit_char(0x201D, fmt);  // ”
                        p += 2;
                    } else {
                        emit_char(0x2019, fmt);  // ’
                        ++p;
                    }
                    continue;
                }
            }
            if (c != U'\\') {
                emit_char(c, fmt);
                ++p;
                continue;
            }

            // Control sequence
            std::u32string cmd = read_cmd(s, p, end);
            if (cmd.empty()) break;

            // Inline math \( ... \) and \[ ... \]
            if (cmd == U"(" || cmd == U"[") {
                char32_t close_ch = (cmd == U"(") ? U')' : U']';
                size_t mstart = p;
                while (p < end) {
                    if (s[p] == U'\\' && p + 1 < end) {
                        if (s[p + 1] == close_ch) break;
                        p += 2;
                        continue;
                    }
                    ++p;
                }
                std::u32string msrc = s.substr(mstart, p - mstart);
                if (p + 1 < end && s[p] == U'\\' && s[p + 1] == close_ch) p += 2;
                emit_math(std::move(msrc), fmt);
                continue;
            }

            // Escapes & single-char spacing
            if (cmd.size() == 1) {
                char32_t ch = cmd[0];
                if (ch == U'%' || ch == U'&' || ch == U'$' || ch == U'#' || ch == U'_' || ch == U'{' || ch == U'}') {
                    emit_char(ch, fmt);
                    continue;
                }
                if (ch == U' ') { emit_space(0.33f, false, fmt); continue; }
                if (ch == U',') { emit_space(0.167f, false, fmt); continue; }
                if (ch == U':' || ch == U'>') { emit_space(0.222f, false, fmt); continue; }
                if (ch == U';') { emit_space(0.278f, false, fmt); continue; }
                if (ch == U'!') { continue; }
                if (ch == U'@' || ch == U'/' || ch == U'-') { continue; }
                if (ch == U'\\') {
                    // Line break \\ with optional [len]
                    skip_ws(s, p, end);
                    if (p < end && s[p] == U'*') ++p;
                    std::u32string dummy;
                    if (p < end && s[p] == U'[') read_group(s, p, end, U'[', U']', dummy);
                    emit_linebreak(fmt);
                    continue;
                }
                // Accents: \' \` \^ \" \~ \= \.
                if (ch == U'\'' || ch == U'`' || ch == U'^' || ch == U'"' || ch == U'~' || ch == U'=' || ch == U'.') {
                    std::u32string arg = read_arg(s, p, end);
                    char32_t base = U' ';
                    if (arg == U"\\i") base = U'i';
                    else if (arg == U"\\j") base = U'j';
                    else if (!arg.empty()) base = arg[0];
                    emit_char(compose_accent(ch, base), fmt);
                    continue;
                }
            }

            // Letter accents: \u \v \H \c \r
            if (cmd == U"u" || cmd == U"v" || cmd == U"H" || cmd == U"c" || cmd == U"r") {
                std::u32string arg = read_arg(s, p, end);
                char32_t base = arg.empty() ? U' ' : arg[0];
                if (arg == U"\\i") base = U'i';
                emit_char(compose_accent(cmd[0], base), fmt);
                continue;
            }

            // Style commands with braced argument
            if (cmd == U"textbf" || cmd == U"textit" || cmd == U"textsl" || cmd == U"emph" || cmd == U"texttt" ||
                cmd == U"textsc" || cmd == U"textrm" || cmd == U"textsf" || cmd == U"textup" || cmd == U"textmd" ||
                cmd == U"textnormal" || cmd == U"underline" || cmd == U"textproc") {
                std::u32string arg = read_arg(s, p, end);
                TextFormat inner = fmt;
                if (cmd == U"textbf") inner.bold = true;
                else if (cmd == U"textit" || cmd == U"textsl") inner.italic = true;
                else if (cmd == U"emph") inner.italic = !inner.italic;
                else if (cmd == U"texttt") { inner.mono = true; inner.sans = false; }
                else if (cmd == U"textsc" || cmd == U"textproc") { inner.small_caps = true; }
                else if (cmd == U"textsf") { inner.sans = true; inner.mono = false; }
                else if (cmd == U"textrm") { inner.mono = false; inner.sans = false; }
                else if (cmd == U"textup") { inner.italic = false; }
                else if (cmd == U"textmd") { inner.bold = false; }
                else if (cmd == U"textnormal") {
                    inner = TextFormat{};
                    inner.scale = fmt.scale;
                } else if (cmd == U"underline") {
                    inner.underline = true;
                }
                parse_slice(arg, 0, arg.size(), inner, depth + 1);
                continue;
            }

            // Style declarations (scoped to current group)
            if (cmd == U"bfseries") { fmt.bold = true; continue; }
            if (cmd == U"mdseries") { fmt.bold = false; continue; }
            if (cmd == U"itshape" || cmd == U"slshape") { fmt.italic = true; continue; }
            if (cmd == U"upshape") { fmt.italic = false; continue; }
            if (cmd == U"ttfamily") { fmt.mono = true; fmt.sans = false; continue; }
            if (cmd == U"sffamily") { fmt.sans = true; fmt.mono = false; continue; }
            if (cmd == U"rmfamily") { fmt.mono = false; fmt.sans = false; continue; }
            if (cmd == U"scshape") { fmt.small_caps = true; continue; }
            if (cmd == U"normalfont") {
                float sc = fmt.scale;
                fmt = TextFormat{};
                fmt.scale = sc;
                continue;
            }
            if (cmd == U"bf") { fmt.bold = true; fmt.italic = false; fmt.mono = false; continue; }
            if (cmd == U"it") { fmt.italic = true; fmt.bold = false; fmt.mono = false; continue; }
            if (cmd == U"em") { fmt.italic = !fmt.italic; continue; }
            if (cmd == U"tt") { fmt.mono = true; fmt.sans = false; continue; }
            if (cmd == U"rm") { fmt.mono = false; fmt.sans = false; fmt.bold = false; fmt.italic = false; continue; }
            if (cmd == U"sf") { fmt.sans = true; fmt.mono = false; continue; }
            if (cmd == U"sc") { fmt.small_caps = true; continue; }

            // Size declarations (LaTeX standard scale factors relative to 10pt normalsize)
            if (cmd == U"tiny") { fmt.scale = 0.5f; continue; }
            if (cmd == U"scriptsize") { fmt.scale = 0.7f; continue; }
            if (cmd == U"footnotesize") { fmt.scale = 0.8f; continue; }
            if (cmd == U"small") { fmt.scale = 0.9f; continue; }
            if (cmd == U"normalsize") { fmt.scale = 1.0f; continue; }
            if (cmd == U"large") { fmt.scale = 1.2f; continue; }
            if (cmd == U"Large") { fmt.scale = 1.44f; continue; }
            if (cmd == U"LARGE") { fmt.scale = 1.728f; continue; }
            if (cmd == U"huge") { fmt.scale = 2.074f; continue; }
            if (cmd == U"Huge") { fmt.scale = 2.488f; continue; }

            // Spacing commands
            if (cmd == U"quad") { emit_space(1.0f, false, fmt); continue; }
            if (cmd == U"qquad") { emit_space(2.0f, false, fmt); continue; }
            if (cmd == U"enspace") { emit_space(0.5f, false, fmt); continue; }
            if (cmd == U"thinspace") { emit_space(0.167f, false, fmt); continue; }
            if (cmd == U"newline") { emit_linebreak(fmt); continue; }
            if (cmd == U"hspace") {
                if (p < end && s[p] == U'*') ++p;
                std::u32string arg = read_arg(s, p, end);
                float em = parse_length_em(texmath::to_utf8(arg), 45.5244f, 0.5f);
                if (em > 0.0f) emit_space(std::min(em, 20.0f), false, fmt);
                continue;
            }

            // Special characters & symbols
            if (cmd == U"textbackslash") { emit_char(U'\\', fmt); continue; }
            if (cmd == U"ldots" || cmd == U"dots") { emit_char(0x2026, fmt); continue; }
            if (cmd == U"LaTeX") { emit_ascii("LaTeX", fmt); continue; }
            if (cmd == U"TeX") { emit_ascii("TeX", fmt); continue; }
            if (cmd == U"textendash") { emit_char(0x2013, fmt); continue; }
            if (cmd == U"textemdash") { emit_char(0x2014, fmt); continue; }
            if (cmd == U"textquoteleft") { emit_char(0x2018, fmt); continue; }
            if (cmd == U"textquoteright") { emit_char(0x2019, fmt); continue; }
            if (cmd == U"textquotedblleft") { emit_char(0x201C, fmt); continue; }
            if (cmd == U"textquotedblright") { emit_char(0x201D, fmt); continue; }
            if (cmd == U"textbullet") { emit_char(0x2022, fmt); continue; }
            if (cmd == U"copyright") { emit_char(0x00A9, fmt); continue; }
            if (cmd == U"textregistered") { emit_char(0x00AE, fmt); continue; }
            if (cmd == U"P") { emit_char(0x00B6, fmt); continue; }
            if (cmd == U"S") { emit_char(0x00A7, fmt); continue; }
            if (cmd == U"dag") { emit_char(0x2020, fmt); continue; }
            if (cmd == U"ddag") { emit_char(0x2021, fmt); continue; }
            if (cmd == U"ss") { emit_char(0x00DF, fmt); continue; }
            if (cmd == U"ae") { emit_char(0x00E6, fmt); continue; }
            if (cmd == U"AE") { emit_char(0x00C6, fmt); continue; }
            if (cmd == U"oe") { emit_char(0x0153, fmt); continue; }
            if (cmd == U"OE") { emit_char(0x0152, fmt); continue; }
            if (cmd == U"o") { emit_char(0x00F8, fmt); continue; }
            if (cmd == U"O") { emit_char(0x00D8, fmt); continue; }
            if (cmd == U"l") { emit_char(0x0142, fmt); continue; }
            if (cmd == U"L") { emit_char(0x0141, fmt); continue; }
            if (cmd == U"aa") { emit_char(0x00E5, fmt); continue; }
            if (cmd == U"AA") { emit_char(0x00C5, fmt); continue; }
            if (cmd == U"i") { emit_char(0x0131, fmt); continue; }
            if (cmd == U"j") { emit_char(0x0237, fmt); continue; }

            // References (\ref, \eqref, \autoref, \cref, \Cref). .aux labels win over session counters.
            if (cmd == U"ref" || cmd == U"eqref" || cmd == U"autoref" || cmd == U"cref" || cmd == U"Cref") {
                std::u32string key = read_arg(s, p, end);
                std::string key8 = texmath::to_utf8(key);
                auto lookup_one = [&](const std::string& k) -> std::pair<std::string, std::string> {
                    if (opts_.preamble) {
                        if (auto it = opts_.preamble->aux_labels.find(k); it != opts_.preamble->aux_labels.end()) {
                            return {it->second.num, it->second.type};
                        }
                    }
                    if (opts_.labels) {
                        if (auto it = opts_.labels->find(k); it != opts_.labels->end()) {
                            return {it->second, {}};
                        }
                    }
                    return {"??", {}};
                };
                auto type_prefix = [&](const std::string& k, const std::string& t, bool cap) -> std::string {
                    std::string ty = t;
                    if (ty.empty()) {
                        if (k.rfind("sec:", 0) == 0) ty = "section";
                        else if (k.rfind("tab:", 0) == 0) ty = "table";
                        else if (k.rfind("fig:", 0) == 0) ty = "figure";
                        else if (k.rfind("alg:", 0) == 0) ty = "algorithm";
                        else if (k.rfind("eq:", 0) == 0) ty = "equation";
                        else if (k.rfind("al:", 0) == 0 || k.rfind("line:", 0) == 0) ty = "line";
                    }
                    if (ty == "section" || ty == "subsection" || ty == "subsubsection") return cap ? "Section " : "section ";
                    if (ty == "chapter") return cap ? "Chapter " : "chapter ";
                    if (ty == "table") return cap ? "Table " : "table ";
                    if (ty == "figure") return cap ? "Figure " : "figure ";
                    if (ty == "algorithm") return cap ? "Algorithm " : "algorithm ";
                    if (ty == "equation") return cap ? "Equation " : "eq. ";
                    if (ty == "line") return cap ? "Line " : "line ";
                    return {};
                };
                auto emit_ref_val = [&](const std::string& raw_val) {
                    std::u32string val32;
                    if (texmath::decode_utf8(raw_val, val32)) {
                        parse_slice(val32, 0, val32.size(), fmt, depth + 1);
                    } else {
                        emit_ascii(raw_val, fmt);
                    }
                };
                if (cmd == U"ref" || cmd == U"eqref") {
                    auto [val, _] = lookup_one(key8);
                    if (cmd == U"eqref") {
                        emit_char(U'(', fmt);
                        emit_ref_val(val);
                        emit_char(U')', fmt);
                    } else {
                        emit_ref_val(val);
                    }
                } else {
                    // \autoref, \cref, \Cref (supports comma-separated keys)
                    bool cap = (cmd == U"autoref" || cmd == U"Cref");
                    size_t pos = 0;
                    int idx = 0;
                    while (pos <= key8.size()) {
                        size_t comma = key8.find(',', pos);
                        std::string k = (comma == std::string::npos) ? key8.substr(pos) : key8.substr(pos, comma - pos);
                        size_t a = 0, b = k.size();
                        while (a < b && std::isspace(static_cast<unsigned char>(k[a]))) ++a;
                        while (b > a && std::isspace(static_cast<unsigned char>(k[b - 1]))) --b;
                        k = k.substr(a, b - a);
                        if (!k.empty()) {
                            if (idx > 0) emit_ascii(", ", fmt);
                            auto [val, ty] = lookup_one(k);
                            std::string pref = (idx == 0) ? type_prefix(k, ty, cap) : std::string{};
                            if (!pref.empty()) emit_ascii(pref, fmt);
                            if (ty == "equation" && val != "??") {
                                emit_char(U'(', fmt);
                                emit_ref_val(val);
                                emit_char(U')', fmt);
                            } else {
                                emit_ref_val(val);
                            }
                            ++idx;
                        }
                        if (comma == std::string::npos) break;
                        pos = comma + 1;
                    }
                }
                continue;
            }

            // Citations (\cite, \citep, \citet, \autocite, \parencite, \textcite, \citenum, etc.)
            if (cmd == U"cite" || cmd == U"citep" || cmd == U"citet" || cmd == U"Citep" || cmd == U"Citet" ||
                cmd == U"citealt" || cmd == U"citealp" || cmd == U"autocite" || cmd == U"Autocite" ||
                cmd == U"parencite" || cmd == U"Parencite" || cmd == U"textcite" || cmd == U"Textcite" ||
                cmd == U"citenum" || cmd == U"citeonline" || cmd == U"onlinecite" || cmd == U"supercite" ||
                cmd == U"footcite") {
                if (p < end && s[p] == U'*') ++p;
                std::u32string opt1, opt2;
                bool has_opt1 = false, has_opt2 = false;
                size_t lk = p;
                skip_ws(s, lk, end);
                if (lk < end && s[lk] == U'[') {
                    p = lk;
                    has_opt1 = read_group(s, p, end, U'[', U']', opt1);
                    lk = p;
                    skip_ws(s, lk, end);
                    if (lk < end && s[lk] == U'[') {
                        p = lk;
                        has_opt2 = read_group(s, p, end, U'[', U']', opt2);
                    }
                }
                std::u32string keys_u32 = read_arg(s, p, end);
                std::string keys8 = texmath::to_utf8(keys_u32);
                bool bracketed = (cmd != U"citenum");
                if (bracketed) emit_char(U'[', fmt);
                if (has_opt2 && !opt1.empty()) {
                    parse_slice(opt1, 0, opt1.size(), fmt, depth + 1);
                    emit_char(U' ', fmt);
                }
                size_t pos = 0;
                int idx = 0;
                while (pos <= keys8.size()) {
                    size_t comma = keys8.find(',', pos);
                    std::string k = (comma == std::string::npos) ? keys8.substr(pos) : keys8.substr(pos, comma - pos);
                    size_t a = 0, b = k.size();
                    while (a < b && std::isspace(static_cast<unsigned char>(k[a]))) ++a;
                    while (b > a && std::isspace(static_cast<unsigned char>(k[b - 1]))) --b;
                    k = k.substr(a, b - a);
                    if (!k.empty()) {
                        if (idx > 0) emit_ascii(", ", fmt);
                        std::string val = "?";
                        if (opts_.preamble) {
                            if (auto it = opts_.preamble->bib_cites.find(k); it != opts_.preamble->bib_cites.end()) {
                                val = it->second;
                            }
                        }
                        std::u32string val32;
                        if (texmath::decode_utf8(val, val32)) {
                            parse_slice(val32, 0, val32.size(), fmt, depth + 1);
                        } else {
                            emit_ascii(val, fmt);
                        }
                        ++idx;
                    }
                    if (comma == std::string::npos) break;
                    pos = comma + 1;
                }
                const std::u32string& post = has_opt2 ? opt2 : (has_opt1 ? opt1 : opt2);
                if (!post.empty()) {
                    emit_ascii(", ", fmt);
                    parse_slice(post, 0, post.size(), fmt, depth + 1);
                }
                if (bracketed) emit_char(U']', fmt);
                continue;
            }

            // Environments: never print environment names or arguments (spec principle 2).
            if (cmd == U"begin") {
                std::u32string env = read_arg(s, p, end);
                if (env == U"comment") {
                    // Skip hidden comment environment.
                    const std::u32string close_tok = U"\\end{comment}";
                    size_t stop = s.find(close_tok, p);
                    p = (stop == std::u32string::npos || stop >= end) ? end : stop + close_tok.size();
                    continue;
                }
                // Skip optional [...] arguments on \begin{env}[...]
                std::u32string dummy;
                size_t look = p;
                skip_ws(s, look, end);
                if (look < end && s[look] == U'[') {
                    p = look;
                    read_group(s, p, end, U'[', U']', dummy);
                }
                // Skip known environment-level braced arguments (width, column spec, etc.).
                int skip_braced = 0;
                if (env == U"tabular*" || env == U"tabularx") skip_braced = 2;
                else if (env == U"tabular" || env == U"array" || env == U"minipage" || env == U"subfigure" ||
                         env == U"multicols" || env == U"minted" || env == U"wrapfigure") skip_braced = 1;
                for (int i = 0; i < skip_braced; ++i) {
                    size_t lk = p;
                    skip_ws(s, lk, end);
                    if (lk < end && s[lk] == U'[') {
                        p = lk;
                        read_group(s, p, end, U'[', U']', dummy);
                        lk = p;
                        skip_ws(s, lk, end);
                    }
                    if (lk < end && s[lk] == U'{') {
                        p = lk;
                        read_group(s, p, end, U'{', U'}', dummy);
                    }
                }
                continue;
            }
            if (cmd == U"end") {
                (void)read_arg(s, p, end);
                continue;
            }
            if (cmd == U"makecell" || cmd == U"shortstack") {
                std::u32string dummy;
                size_t lk = p;
                skip_ws(s, lk, end);
                if (lk < end && s[lk] == U'[') {
                    p = lk;
                    read_group(s, p, end, U'[', U']', dummy);
                }
                std::u32string arg = read_arg(s, p, end);
                parse_slice(arg, 0, arg.size(), fmt, depth + 1);
                continue;
            }

            // Ignored layout commands (no text output)
            if (cmd == U"centering" || cmd == U"raggedright" || cmd == U"raggedleft" || cmd == U"noindent" ||
                cmd == U"indent" || cmd == U"arraybackslash" || cmd == U"hfill" || cmd == U"vfill" ||
                cmd == U"smallskip" || cmd == U"medskip" || cmd == U"bigskip" || cmd == U"relax" ||
                cmd == U"protect" || cmd == U"unskip" || cmd == U"ignorespaces" ||
                cmd == U"begingroup" || cmd == U"endgroup") {
                continue;
            }
            if (cmd == U"mbox" || cmd == U"hbox") {
                std::u32string arg = read_arg(s, p, end);
                parse_slice(arg, 0, arg.size(), fmt, depth + 1);
                continue;
            }
            if (cmd == U"textup") {
                std::u32string arg = read_arg(s, p, end);
                TextFormat inner = fmt;
                inner.italic = false;
                parse_slice(arg, 0, arg.size(), inner, depth + 1);
                continue;
            }
            if (cmd == U"label" || cmd == U"nllabel" || cmd == U"vspace" || cmd == U"phantom" ||
                cmd == U"hphantom" || cmd == U"vphantom") {
                if (p < end && s[p] == U'*') ++p;
                read_arg(s, p, end);
                continue;
            }

            // Algorithm inline helpers when enabled (algorithm2e, algpseudocode, algorithmic)
            if (opts_.allow_algo_keywords) {
                std::string cmd8 = texmath::to_utf8(cmd);
                auto emit_kw = [&](const char* word, bool trailing_space) {
                    TextFormat bf = fmt;
                    bf.bold = true;
                    bf.italic = false;
                    emit_ascii(word, bf);
                    if (trailing_space) emit_char(U' ', fmt);
                };
                if (cmd8 == "Call") {
                    std::u32string fname = read_arg(s, p, end);
                    std::u32string fargs = read_arg(s, p, end);
                    TextFormat sc = fmt;
                    sc.small_caps = true;
                    parse_slice(fname, 0, fname.size(), sc, depth + 1);
                    if (!fargs.empty()) {
                        emit_char(U'(', fmt);
                        parse_slice(fargs, 0, fargs.size(), fmt, depth + 1);
                        emit_char(U')', fmt);
                    }
                    continue;
                }
                if (cmd8 == "KwTo" || cmd8 == "To" || cmd8 == "TO") { emit_kw("to", true); continue; }
                if (cmd8 == "KwFrom") { emit_kw("from", true); continue; }
                if (cmd8 == "KwDownTo") { emit_kw("downto", true); continue; }
                if (cmd8 == "KwRet" || cmd8 == "Return" || cmd8 == "RETURN") { emit_kw("return", true); continue; }
                if (cmd8 == "PRINT") { emit_kw("print", true); continue; }
                if (cmd8 == "AND") { emit_kw("and", true); continue; }
                if (cmd8 == "OR") { emit_kw("or", true); continue; }
                if (cmd8 == "NOT") { emit_kw("not", true); continue; }
                if (cmd8 == "TRUE") { emit_kw("true", false); continue; }
                if (cmd8 == "FALSE") { emit_kw("false", false); continue; }
                if (cmd8 == "KwSty") {
                    std::u32string arg = read_arg(s, p, end);
                    TextFormat bf = fmt;
                    bf.bold = true;
                    bf.italic = false;
                    parse_slice(arg, 0, arg.size(), bf, depth + 1);
                    continue;
                }
                if (cmd8 == "FuncSty" || cmd8 == "CommentSty") {
                    std::u32string arg = read_arg(s, p, end);
                    TextFormat ff = fmt;
                    ff.mono = true;
                    ff.sans = false;
                    ff.italic = false;
                    parse_slice(arg, 0, arg.size(), ff, depth + 1);
                    continue;
                }
                if (cmd8 == "ArgSty") {
                    std::u32string arg = read_arg(s, p, end);
                    TextFormat af = fmt;
                    af.italic = true;
                    af.bold = false;
                    parse_slice(arg, 0, arg.size(), af, depth + 1);
                    continue;
                }
                if (cmd8 == "DataSty") {
                    std::u32string arg = read_arg(s, p, end);
                    TextFormat df = fmt;
                    df.sans = true;
                    df.mono = false;
                    df.italic = false;
                    parse_slice(arg, 0, arg.size(), df, depth + 1);
                    continue;
                }
                if (opts_.preamble) {
                    if (auto it = opts_.preamble->kw_data.find(cmd8); it != opts_.preamble->kw_data.end()) {
                        // algorithm2e \DataSty default is \textsf
                        TextFormat df = fmt;
                        df.sans = true;
                        df.mono = false;
                        std::u32string val;
                        if (texmath::decode_utf8(it->second, val)) parse_slice(val, 0, val.size(), df, depth + 1);
                        continue;
                    }
                    if (auto it = opts_.preamble->kw_func.find(cmd8); it != opts_.preamble->kw_func.end()) {
                        // algorithm2e \FuncSty default is \texttt, optional {arg} in \ArgSty (\emph)
                        TextFormat ff = fmt;
                        ff.mono = true;
                        ff.sans = false;
                        std::u32string val;
                        if (texmath::decode_utf8(it->second, val)) parse_slice(val, 0, val.size(), ff, depth + 1);
                        skip_ws(s, p, end);
                        if (p < end && s[p] == U'{') {
                            std::u32string arg;
                            read_group(s, p, end, U'{', U'}', arg);
                            emit_char(U'(', ff);
                            TextFormat af = fmt;
                            af.italic = true;
                            parse_slice(arg, 0, arg.size(), af, depth + 1);
                            emit_char(U')', ff);
                        }
                        continue;
                    }
                    if (auto it = opts_.preamble->kw_simple.find(cmd8); it != opts_.preamble->kw_simple.end()) {
                        TextFormat kf = fmt;
                        kf.bold = true;
                        std::u32string val;
                        if (texmath::decode_utf8(it->second, val)) parse_slice(val, 0, val.size(), kf, depth + 1);
                        continue;
                    }
                }
            }

            // User macros from MacroTable
            if (opts_.preamble) {
                auto it = opts_.preamble->macros.find(cmd);
                if (it != opts_.preamble->macros.end()) {
                    const texmath::Macro& m = it->second;
                    if (m.raw) {
                        parse_slice(m.body, 0, m.body.size(), fmt, depth + 1);
                        continue;
                    }
                    std::vector<std::u32string> args;
                    if (m.default_argument) {
                        skip_ws(s, p, end);
                        std::u32string opt_arg;
                        if (p < end && s[p] == U'[') {
                            read_group(s, p, end, U'[', U']', opt_arg);
                            args.push_back(std::move(opt_arg));
                        } else {
                            args.push_back(*m.default_argument);
                        }
                    }
                    while (args.size() < m.arguments) args.push_back(read_arg(s, p, end));
                    std::u32string body;
                    for (size_t i = 0; i < m.body.size() && body.size() < kMaxOutputChars; ++i) {
                        if (m.body[i] == U'#' && i + 1 < m.body.size()) {
                            char32_t d = m.body[++i];
                            if (d == U'#') body.push_back(U'#');
                            else if (d >= U'1' && d <= U'9' && size_t(d - U'1') < args.size()) body += args[size_t(d - U'1')];
                        } else {
                            body.push_back(m.body[i]);
                        }
                    }
                    parse_slice(body, 0, body.size(), fmt, depth + 1);
                    continue;
                }
            }

            // Unknown command: keep braced argument text, drop name and optional [...] arguments.
            // \foo[o]{a}{b} -> "a b", \foo{bar} -> "bar", bare \foo -> nothing.
            if (p < end && s[p] == U'*') ++p;
            std::u32string dummy;
            size_t look = p;
            skip_ws(s, look, end);
            if (look < end && s[look] == U'[') {
                p = look;
                read_group(s, p, end, U'[', U']', dummy);
            }
            int emitted_args = 0;
            for (;;) {
                size_t save = p;
                skip_ws(s, save, end);
                if (save < end && s[save] == U'{') {
                    p = save;
                    std::u32string arg;
                    read_group(s, p, end, U'{', U'}', arg);
                    if (emitted_args > 0) emit_char(U' ', fmt);
                    parse_slice(arg, 0, arg.size(), fmt, depth + 1);
                    ++emitted_args;
                } else {
                    break;
                }
            }
        }
    }
};

}  // namespace

std::vector<TextSpan> read_text(std::string_view src, const TextReadOptions& opts) {
    if (src.size() > kMaxInputBytes) src = src.substr(0, kMaxInputBytes);
    std::u32string u32;
    if (!texmath::decode_utf8(src, u32)) {
        // Fallback: decode valid ASCII bytes so invalid UTF-8 never crashes.
        u32.reserve(src.size());
        for (unsigned char c : src) {
            if (c < 0x80) u32.push_back(c);
        }
    }
    TextReader reader(opts);
    return reader.parse(u32);
}

std::string clean_aux_number(std::string_view raw) {
    if (raw.find('\\') == std::string_view::npos && raw.find('{') == std::string_view::npos) {
        return std::string(raw);
    }
    auto spans = read_text(raw);
    std::u32string out;
    for (const auto& sp : spans) {
        if (sp.kind == TextSpan::Kind::Text) {
            out += sp.text;
        } else if (sp.kind == TextSpan::Kind::Space) {
            out.push_back(U' ');
        } else if (sp.kind == TextSpan::Kind::Math) {
            out += sp.text;
        }
    }
    std::string utf8 = texmath::to_utf8(out);
    size_t a = 0, b = utf8.size();
    while (a < b && std::isspace(static_cast<unsigned char>(utf8[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(utf8[b - 1]))) --b;
    return utf8.substr(a, b - a);
}

float parse_length_em(std::string_view str, float text_width_em, float fallback_em) {
    size_t a = 0, b = str.size();
    while (a < b && std::isspace(static_cast<unsigned char>(str[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(str[b - 1]))) --b;
    if (a == b) return fallback_em;
    std::string s(str.substr(a, b - a));

    // Check for relative width macros: \linewidth, \textwidth, \columnwidth, \hsize
    auto find_width_macro = [&](const char* name) -> size_t { return s.find(name); };
    size_t pos = find_width_macro("\\linewidth");
    if (pos == std::string::npos) pos = find_width_macro("\\textwidth");
    if (pos == std::string::npos) pos = find_width_macro("\\columnwidth");
    if (pos == std::string::npos) pos = find_width_macro("\\hsize");
    if (pos != std::string::npos) {
        if (pos == 0) return text_width_em;
        char* end = nullptr;
        double mult = std::strtod(s.c_str(), &end);
        if (end && end != s.c_str() && std::isfinite(mult)) return static_cast<float>(mult) * text_width_em;
        return text_width_em;
    }

    char* end = nullptr;
    double val = std::strtod(s.c_str(), &end);
    if (!end || end == s.c_str() || !std::isfinite(val)) return fallback_em;
    while (*end && std::isspace(static_cast<unsigned char>(*end))) ++end;
    std::string unit(end);
    if (unit == "em") return static_cast<float>(val);
    if (unit == "ex") return static_cast<float>(val * 0.431);
    if (unit == "pt") return static_cast<float>(val * 0.1);
    if (unit == "bp") return static_cast<float>(val * 0.100375);
    if (unit == "pc") return static_cast<float>(val * 1.2);
    if (unit == "cm") return static_cast<float>(val * 2.845275);
    if (unit == "mm") return static_cast<float>(val * 0.2845275);
    if (unit == "in") return static_cast<float>(val * 7.227);
    if (unit == "sp") return static_cast<float>(val * 0.1 / 65536.0);
    return fallback_em;
}

}  // namespace latex
