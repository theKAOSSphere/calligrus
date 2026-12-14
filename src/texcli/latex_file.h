// Extract a maths fragment and preamble definitions from Org's temporary LaTeX file.
#pragma once
#include "../latex/preamble.h"
#include "../texmath/parse.h"
#include "../texmath/utf.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

namespace texcli {
struct LatexFragment {
    std::string formula;
    bool display = false;
    std::string foreground;
    std::string background;
    texmath::MacroTable macros;
    latex::PreambleState preamble;
};

inline std::string org_color(const std::string& document, const std::string& name) {
    const std::string prefix = "\\definecolor{" + name + "}{rgb}{";
    size_t at = document.find(prefix);
    if (at == std::string::npos) return {};
    at += prefix.size();
    size_t end = document.find('}', at);
    if (end == std::string::npos) return {};
    std::string value = document.substr(at, end - at);
    std::replace(value.begin(), value.end(), ',', ' ');
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    float r, g, b;
    if (!(in >> r >> g >> b) || !std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) ||
        r < 0 || r > 1 || g < 0 || g > 1 || b < 0 || b > 1) return {};
    char hex[8];
    std::snprintf(hex, sizeof hex, "#%02x%02x%02x", int(std::round(r * 255)), int(std::round(g * 255)),
                  int(std::round(b * 255)));
    return hex;
}

inline LatexFragment latex_fragment(const std::string& source) {
    constexpr std::string_view begin = "\\begin{document}", end = "\\end{document}";
    size_t first = source.find(begin), last = source.rfind(end);
    if (first == std::string::npos || last == std::string::npos || first + begin.size() > last)
        throw texmath::ParseError("missing LaTeX document boundaries");
    LatexFragment result;
    latex::parse_preamble(source.substr(0, first), result.preamble);
    result.macros = result.preamble.macros;
    result.foreground = org_color(source, "fg");
    if (source.find("\\pagecolor{bg}", first) != std::string::npos) result.background = org_color(source, "bg");
    const size_t begin_body = first + begin.size();
    for (size_t p = begin_body; p < last; ++p) {
        if (source[p] == '%') { while (p < last && source[p] != '\n') ++p; continue; }
        if (source[p] == '$') {
            bool display = p + 1 < last && source[p + 1] == '$';
            const std::string close = display ? "$$" : "$";
            size_t start = p + close.size(), stop = start;
            while ((stop = source.find(close, stop)) != std::string::npos && stop < last) {
                size_t slashes = 0, i = stop;
                while (i && source[--i] == '\\') ++slashes;
                if (!(slashes & 1)) break;
                stop += close.size();
            }
            if (stop == std::string::npos || stop >= last) throw texmath::ParseError("unclosed LaTeX math delimiter");
            result.formula = source.substr(start, stop - start);
            result.display = display;
            return result;
        }
        if (source[p] != '\\' || p + 1 >= last) continue;
        if (source[p + 1] == '(' || source[p + 1] == '[') {
            bool display = source[p + 1] == '[';
            std::string close = display ? "\\]" : "\\)";
            size_t stop = source.find(close, p + 2);
            if (stop == std::string::npos || stop >= last) throw texmath::ParseError("unclosed LaTeX math delimiter");
            result.formula = source.substr(p + 2, stop - p - 2);
            result.display = display;
            return result;
        }
        if (source.compare(p, 7, "\\begin{") == 0) {
            size_t q = source.find('}', p + 7);
            if (q == std::string::npos || q >= last) throw texmath::ParseError("unclosed environment name");
            std::string name = source.substr(p + 7, q - p - 7);
            std::string base = !name.empty() && name.back() == '*' ? name.substr(0, name.size() - 1) : name;
            if (base == "equation" || base == "align" || base == "alignat" || base == "gather" ||
                base == "multline" || base == "flalign" || base == "eqnarray" || base == "displaymath" ||
                latex::is_text_environment(name)) {
                std::string open = "\\begin{" + name + "}";
                std::string close = "\\end{" + name + "}";
                int depth = 1;
                size_t scan = q + 1, stop = std::string::npos;
                while (scan < last) {
                    size_t next_open = source.find(open, scan);
                    size_t next_close = source.find(close, scan);
                    if (next_close == std::string::npos || next_close >= last) break;
                    if (next_open != std::string::npos && next_open < next_close) {
                        ++depth;
                        scan = next_open + open.size();
                    } else if (--depth == 0) {
                        stop = next_close;
                        break;
                    } else {
                        scan = next_close + close.size();
                    }
                }
                if (stop == std::string::npos || stop >= last) throw texmath::ParseError("unclosed LaTeX environment");
                result.formula = source.substr(p, stop + close.size() - p);
                result.display = true;
                return result;
            }
        }
        ++p; // An escaped dollar or another control sequence is not a delimiter.
    }
    throw texmath::ParseError("no maths fragment in LaTeX document");
}
}  // namespace texcli
