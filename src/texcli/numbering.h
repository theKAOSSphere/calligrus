// Session state for math-preview numbering and earlier equation references.
#pragma once
#include "../texmath/parse.h"
#include "../texmath/utf.h"
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace texcli {
struct NumberedSource {
    std::string text;
    std::vector<std::optional<std::string>> tags;
    bool left = false;
    float gap = 0.8f;
};

class Numbering {
public:
    std::string mode = "none";
    bool left = false;
    float gap = 0.8f;
    int count = 0;
    int table_count = 0;
    int algo_count = 0;
    std::map<std::string, std::string> labels;

    // Consume numbering commands in source order. Existing labels are available to later formulas.
    NumberedSource process(const std::string& source, bool display) {
        NumberedSource result;
        result.left = left;
        result.gap = gap;
        std::string env;
        size_t body_start = 0, body_end = source.size();
        size_t start = source.find_first_not_of(" \t\r\n");
        if (start != std::string::npos && source.compare(start, 7, "\\begin{") == 0) {
            size_t p = start + 6;
            env = group(source, p);
            const std::string ending = "\\end{" + env + "}";
            size_t end = source.rfind(ending);
            if (end != std::string::npos && source.find_first_not_of(" \t\r\n", end + ending.size()) == std::string::npos) {
                std::string base_check = !env.empty() && env.back() == '*' ? env.substr(0, env.size() - 1) : env;
                if (base_check == "alignat") {
                    while (p < end && (source[p] == ' ' || source[p] == '\t' || source[p] == '\n' || source[p] == '\r')) ++p;
                    if (p < end && source[p] == '{') group(source, p);
                }
                body_start = p;
                body_end = end;
            } else env.clear();
        }
        bool starred = !env.empty() && env.back() == '*';
        std::string base = starred ? env.substr(0, env.size() - 1) : env;
        bool ams = base == "equation" || base == "align" || base == "alignat" || base == "gather" ||
                   base == "multline" || base == "flalign" || base == "eqnarray";
        bool multiline = base == "align" || base == "alignat" || base == "gather" || base == "flalign" ||
                         base == "eqnarray";
        bool automatic = display && !starred && (mode == "all" || (mode == "ams" && ams));
        std::vector<std::string> rows;
        if (multiline && body_start && body_end >= body_start) {
            size_t row_start = body_start, nesting = 0, environments = 0;
            for (size_t p = body_start; p < body_end;) {
                if (source[p] == '{') { ++nesting; ++p; continue; }
                if (source[p] == '}') { if (nesting) --nesting; ++p; continue; }
                if (source[p] != '\\' || p + 1 >= body_end) { ++p; continue; }
                if (nesting == 0 && source.compare(p, 7, "\\begin{") == 0) { ++environments; p += 7; continue; }
                if (nesting == 0 && source.compare(p, 5, "\\end{") == 0) { if (environments) --environments; p += 5; continue; }
                if (nesting == 0 && environments == 0 && source[p + 1] == '\\') {
                    rows.push_back(source.substr(row_start, p - row_start));
                    p += 2;
                    row_start = p;
                } else p += 2;
            }
            rows.push_back(source.substr(row_start, body_end - row_start));
            result.text = source.substr(0, body_start);
        } else {
            rows.push_back(source);
        }
        for (size_t row = 0; row < rows.size(); ++row) {
            std::string cleaned, label;
            std::optional<std::string> explicit_tag;
            bool star_tag = false, suppress = false;
            const auto& in = rows[row];
            for (size_t p = 0; p < in.size();) {
                if (in[p] != '\\' || p + 1 >= in.size()) { cleaned += in[p++]; continue; }
                size_t first = p++;
                size_t word = p;
                while (p < in.size() && ((in[p] >= 'a' && in[p] <= 'z') || (in[p] >= 'A' && in[p] <= 'Z'))) ++p;
                if (word == p) { cleaned.append(in, first, 2); ++p; continue; }
                std::string cmd = in.substr(word, p - word);
                if (cmd == "tag" && p < in.size() && in[p] == '*') { star_tag = true; ++p; }
                if (cmd == "notag" || cmd == "nonumber") { suppress = true; continue; }
                if (cmd == "tag" || cmd == "label" || cmd == "ref" || cmd == "eqref") {
                    while (p < in.size() && (in[p] == ' ' || in[p] == '\t' || in[p] == '\n' || in[p] == '\r')) ++p;
                    std::string value = group(in, p);
                    if (cmd == "tag") explicit_tag = value;
                    else if (cmd == "label") label = value;
                    else {
                        auto it = labels.find(value);
                        std::string found = it == labels.end() ? "??" : it->second;
                        cleaned += "\\text{" + (cmd == "eqref" ? "(" + found + ")" : found) + "}";
                    }
                } else cleaned.append(in, first, p - first);
            }
            std::optional<std::string> tag;
            if (explicit_tag) tag = star_tag ? *explicit_tag : "(" + *explicit_tag + ")";
            else if (automatic && !suppress) tag = "(" + std::to_string(++count) + ")";
            if (!label.empty() && tag) labels[label] = explicit_tag ? *explicit_tag : std::to_string(count);
            result.tags.push_back(std::move(tag));
            if (row) result.text += "\\\\";
            result.text += cleaned;
        }
        if (multiline && body_start) result.text += source.substr(body_end);
        return result;
    }

private:
    static std::string group(const std::string& s, size_t& p) {
        if (p >= s.size() || s[p++] != '{') throw texmath::ParseError("expected group after numbering command");
        size_t begin = p, depth = 1;
        while (p < s.size()) {
            if (s[p] == '\\' && p + 1 < s.size()) { p += 2; continue; }
            char c = s[p++];
            if (c == '{') ++depth;
            else if (c == '}' && --depth == 0) return s.substr(begin, p - begin - 1);
        }
        throw texmath::ParseError("unclosed numbering command");
    }
};
}  // namespace texcli
