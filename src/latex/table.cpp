// LaTeX table layout (tabular, tabular*, tabularx, array in text, table/table* float) with booktabs.
#include "table.h"
#include "text_draw.h"
#include "text_reader.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace latex {
namespace {

// Exact booktabs.sty constants (at 10pt: 1em = 10pt, 1ex = 0.431em).
constexpr float kHeavyRuleW = 0.08f;
constexpr float kLightRuleW = 0.05f;
constexpr float kCmidRuleW = 0.03f;
constexpr float kHlineW = 0.04f;
constexpr float kVlineW = 0.04f;
constexpr float kAboveRuleSep = 0.4f * 0.431f;   // 0.1724 em
constexpr float kBelowRuleSep = 0.65f * 0.431f;  // 0.28015 em
constexpr float kCmidRuleKern = 0.5f;
constexpr float kTabColSep = 0.6f;               // 6pt = 0.6em on each side of a column

bool is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

void skip_ws(std::string_view s, size_t& p) {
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

std::string read_cmd(std::string_view s, size_t& p) {
    if (p >= s.size() || s[p] != '\\') return {};
    ++p;
    if (p >= s.size()) return {};
    size_t start = p;
    if (is_alpha(s[p])) {
        while (p < s.size() && is_alpha(s[p])) ++p;
    } else {
        ++p;
    }
    return std::string(s.substr(start, p - start));
}

bool read_group(std::string_view s, size_t& p, char open, char close, std::string& out) {
    skip_ws(s, p);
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

struct ColSpec {
    char align = 'l';      // 'l', 'c', 'r'
    char valign = 't';     // 't' (p), 'm' (m), 'b' (b)
    bool wrap = false;     // p{}, m{}, b{}, X
    bool is_x = false;     // tabularx X column
    float width_em = 0.0f; // explicit width for p/m/b
    int vrules_before = 0; // number of | before this column
    bool custom_pad_before = false;
    std::string at_before;
    std::string pre_decl;  // from >{...}
    std::string post_decl; // from <{...}
};

struct TableCols {
    std::vector<ColSpec> cols;
    int vrules_after = 0;
    bool custom_pad_after = false;
    std::string at_after;
};

struct ColSpecParseState {
    int pending_vrules = 0;
    bool pending_at = false;
    std::string pending_at_str;
    std::string pending_pre;
};

void parse_col_spec_impl(std::string_view spec, float text_width_em, TableCols& out, ColSpecParseState& st,
                         int depth) {
    if (depth > 8) return;
    size_t p = 0;

    while (p < spec.size()) {
        skip_ws(spec, p);
        if (p >= spec.size()) break;
        char c = spec[p++];
        if (c == '|') {
            ++st.pending_vrules;
        } else if (c == '@') {
            std::string expr;
            read_group(spec, p, '{', '}', expr);
            st.pending_at = true;
            st.pending_at_str = expr;
        } else if (c == '>') {
            std::string decl;
            read_group(spec, p, '{', '}', decl);
            st.pending_pre += decl;
            st.pending_pre.push_back(' ');
        } else if (c == '<') {
            std::string decl;
            read_group(spec, p, '{', '}', decl);
            if (!out.cols.empty()) out.cols.back().post_decl += decl;
        } else if (c == '*') {
            std::string count_str, sub_spec;
            read_group(spec, p, '{', '}', count_str);
            read_group(spec, p, '{', '}', sub_spec);
            int n = std::clamp(std::atoi(count_str.c_str()), 0, 64);
            for (int i = 0; i < n; ++i) parse_col_spec_impl(sub_spec, text_width_em, out, st, depth + 1);
        } else if (c == 'l' || c == 'c' || c == 'r' || c == 'p' || c == 'm' || c == 'b' || c == 'X' || c == 'S') {
            ColSpec col;
            col.vrules_before = st.pending_vrules;
            col.custom_pad_before = st.pending_at;
            col.at_before = st.pending_at_str;
            col.pre_decl = st.pending_pre;
            st.pending_vrules = 0;
            st.pending_at = false;
            st.pending_at_str.clear();
            st.pending_pre.clear();

            if (c == 'l' || c == 'c' || c == 'r') {
                col.align = c;
            } else if (c == 'S') {
                col.align = 'r';  // siunitx S column best-effort
            } else if (c == 'X') {
                col.align = 'l';
                col.wrap = true;
                col.is_x = true;
            } else {
                col.align = 'l';
                col.valign = c;
                col.wrap = true;
                std::string w_str;
                read_group(spec, p, '{', '}', w_str);
                col.width_em = std::max(1.0f, parse_length_em(w_str, text_width_em, 8.0f));
            }
            // Honour alignment declarations inside >{...}
            if (col.pre_decl.find("\\centering") != std::string::npos) col.align = 'c';
            else if (col.pre_decl.find("\\raggedleft") != std::string::npos) col.align = 'r';
            else if (col.pre_decl.find("\\raggedright") != std::string::npos) col.align = 'l';

            out.cols.push_back(std::move(col));
        } else if (c == '{') {
            // Skip stray group
            --p;
            std::string dummy;
            read_group(spec, p, '{', '}', dummy);
        }
    }
}

void parse_col_spec(std::string_view spec, float text_width_em, TableCols& out) {
    ColSpecParseState st;
    parse_col_spec_impl(spec, text_width_em, out, st, 0);
    out.vrules_after += st.pending_vrules;
    if (st.pending_at) {
        out.custom_pad_after = true;
        out.at_after = st.pending_at_str;
    }
}

struct HRule {
    enum Kind { Hline, Cline, TopRule, MidRule, BottomRule, CmidRule } kind = Hline;
    int col_start = 1;  // 1-based inclusive (0 = full width)
    int col_end = 0;
    bool trim_left = false;
    bool trim_right = false;
    float thickness = kHlineW;
    float above_sep = 0.0f;
    float below_sep = 0.0f;
};

struct CellData {
    std::string raw;
    int col_span = 1;
    int row_span = 1;
    bool has_custom_spec = false;
    char align = 'l';
    bool wrap = false;
    float wrap_width_em = 0.0f;
    int vrules_left = -1;   // -1 = inherit
    int vrules_right = -1;  // -1 = inherit
};

struct RowData {
    std::vector<HRule> rules_before;
    std::vector<CellData> cells;
    float extra_after_em = 0.0f;
    bool is_empty_trailing = false;
};

// Parse \multicolumn{n}{spec}{content} or \multirow[vmove]{n}{w}{content} if cell begins with it.
CellData parse_cell(std::string_view raw, float text_width_em) {
    CellData cell;
    std::string s = trim(raw);
    size_t p = 0;
    skip_ws(s, p);
    if (p < s.size() && s[p] == '\\') {
        size_t save = p;
        std::string cmd = read_cmd(s, p);
        if (cmd == "multicolumn") {
            std::string n_str, spec_str, body;
            read_group(s, p, '{', '}', n_str);
            read_group(s, p, '{', '}', spec_str);
            read_group(s, p, '{', '}', body);
            cell.col_span = std::clamp(std::atoi(n_str.c_str()), 1, 64);
            cell.has_custom_spec = true;
            TableCols mc;
            parse_col_spec(spec_str, text_width_em, mc);
            if (!mc.cols.empty()) {
                cell.align = mc.cols[0].align;
                cell.wrap = mc.cols[0].wrap;
                cell.wrap_width_em = mc.cols[0].width_em;
                cell.vrules_left = mc.cols[0].vrules_before;
                cell.vrules_right = mc.vrules_after;
                cell.raw = mc.cols[0].pre_decl + body + mc.cols[0].post_decl;
            } else {
                cell.raw = body;
            }
            // Check if body itself starts with \multirow
            CellData inner = parse_cell(cell.raw, text_width_em);
            if (inner.row_span > 1) {
                cell.row_span = inner.row_span;
                cell.raw = inner.raw;
                if (inner.wrap) {
                    cell.wrap = true;
                    cell.wrap_width_em = inner.wrap_width_em;
                }
            }
            return cell;
        }
        if (cmd == "multirow") {
            std::string vmove, n_str, w_str, body;
            skip_ws(s, p);
            if (p < s.size() && s[p] == '[') read_group(s, p, '[', ']', vmove);
            read_group(s, p, '{', '}', n_str);
            read_group(s, p, '{', '}', w_str);
            skip_ws(s, p);
            if (p < s.size() && s[p] == '[') read_group(s, p, '[', ']', vmove);  // optional [fixup]
            read_group(s, p, '{', '}', body);
            cell.row_span = std::clamp(std::atoi(n_str.c_str()), 1, 64);
            std::string wt = trim(w_str);
            if (!wt.empty() && wt != "*" && wt != "=") {
                float w = parse_length_em(wt, text_width_em, 0.0f);
                if (w > 0.0f) {
                    cell.wrap = true;
                    cell.wrap_width_em = w;
                }
            }
            cell.raw = body;
            return cell;
        }
        p = save;
    }
    cell.raw = std::move(s);
    return cell;
}

void parse_col_range(std::string_view s, int& a, int& b) {
    a = 1;
    b = 1;
    size_t dash = s.find('-');
    if (dash == std::string_view::npos) {
        a = b = std::max(1, std::atoi(std::string(s).c_str()));
    } else {
        a = std::max(1, std::atoi(std::string(s.substr(0, dash)).c_str()));
        b = std::max(a, std::atoi(std::string(s.substr(dash + 1)).c_str()));
    }
}

// Parse the body inside \begin{tabular}... \end{tabular} into rows and horizontal rules.
void parse_tabular_body(std::string_view body, float text_width_em, std::vector<RowData>& rows,
                        std::vector<HRule>& trailing_rules) {
    std::vector<HRule> pending_rules;
    std::vector<std::string> cur_cells;
    std::string cur_cell;
    int brace_depth = 0;
    int env_depth = 0;

    auto flush_row = [&](float extra_after) {
        cur_cells.push_back(std::move(cur_cell));
        cur_cell.clear();
        RowData row;
        row.rules_before = std::move(pending_rules);
        pending_rules.clear();
        row.extra_after_em = extra_after;
        for (const auto& c : cur_cells) row.cells.push_back(parse_cell(c, text_width_em));
        cur_cells.clear();
        rows.push_back(std::move(row));
    };

    size_t p = 0;
    while (p < body.size()) {
        char c = body[p];
        if (c == '%') {
            while (p < body.size() && body[p] != '\n') ++p;
            continue;
        }
        if (c == '{') {
            ++brace_depth;
            cur_cell.push_back(c);
            ++p;
            continue;
        }
        if (c == '}') {
            if (brace_depth > 0) --brace_depth;
            cur_cell.push_back(c);
            ++p;
            continue;
        }
        if (brace_depth == 0 && env_depth == 0 && c == '&') {
            cur_cells.push_back(std::move(cur_cell));
            cur_cell.clear();
            ++p;
            continue;
        }
        if (c == '\\') {
            size_t save = p;
            std::string cmd = read_cmd(body, p);
            if (cmd == "begin") {
                std::string env;
                size_t p2 = p;
                if (read_group(body, p2, '{', '}', env)) {
                    ++env_depth;
                    cur_cell.append(body.substr(save, p2 - save));
                    p = p2;
                    continue;
                }
            } else if (cmd == "end") {
                std::string env;
                size_t p2 = p;
                if (read_group(body, p2, '{', '}', env)) {
                    if (env_depth > 0) --env_depth;
                    cur_cell.append(body.substr(save, p2 - save));
                    p = p2;
                    continue;
                }
            }
            if (brace_depth == 0 && env_depth == 0) {
                if (cmd == "\\" || cmd == "tabularnewline") {
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '*') ++p;
                    float extra = 0.0f;
                    std::string len_str;
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '[') {
                        read_group(body, p, '[', ']', len_str);
                        extra = std::max(0.0f, parse_length_em(len_str, text_width_em, 0.0f));
                    }
                    flush_row(extra);
                    continue;
                }
                if (cmd == "hline") {
                    HRule r;
                    r.kind = HRule::Hline;
                    r.thickness = kHlineW;
                    pending_rules.push_back(r);
                    continue;
                }
                if (cmd == "cline") {
                    std::string rng;
                    read_group(body, p, '{', '}', rng);
                    HRule r;
                    r.kind = HRule::Cline;
                    r.thickness = kHlineW;
                    parse_col_range(rng, r.col_start, r.col_end);
                    pending_rules.push_back(r);
                    continue;
                }
                if (cmd == "toprule" || cmd == "midrule" || cmd == "bottomrule") {
                    std::string wd;
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', wd);
                    HRule r;
                    if (cmd == "toprule") {
                        r.kind = HRule::TopRule;
                        r.thickness = wd.empty() ? kHeavyRuleW : parse_length_em(wd, text_width_em, kHeavyRuleW);
                        r.above_sep = 0.0f;
                        r.below_sep = kBelowRuleSep;
                    } else if (cmd == "midrule") {
                        r.kind = HRule::MidRule;
                        r.thickness = wd.empty() ? kLightRuleW : parse_length_em(wd, text_width_em, kLightRuleW);
                        r.above_sep = kAboveRuleSep;
                        r.below_sep = kBelowRuleSep;
                    } else {
                        r.kind = HRule::BottomRule;
                        r.thickness = wd.empty() ? kHeavyRuleW : parse_length_em(wd, text_width_em, kHeavyRuleW);
                        r.above_sep = kAboveRuleSep;
                        r.below_sep = 0.0f;
                    }
                    pending_rules.push_back(r);
                    continue;
                }
                if (cmd == "cmidrule") {
                    std::string wd, trim_opt, rng;
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', wd);
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '(') read_group(body, p, '(', ')', trim_opt);
                    read_group(body, p, '{', '}', rng);
                    HRule r;
                    r.kind = HRule::CmidRule;
                    r.thickness = wd.empty() ? kCmidRuleW : parse_length_em(wd, text_width_em, kCmidRuleW);
                    r.above_sep = kAboveRuleSep;
                    r.below_sep = kBelowRuleSep;
                    r.trim_left = trim_opt.find('l') != std::string::npos;
                    r.trim_right = trim_opt.find('r') != std::string::npos;
                    parse_col_range(rng, r.col_start, r.col_end);
                    pending_rules.push_back(r);
                    continue;
                }
                if (cmd == "addlinespace") {
                    std::string len;
                    skip_ws(body, p);
                    if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', len);
                    float sp = len.empty() ? 0.5f : parse_length_em(len, text_width_em, 0.5f);
                    if (!rows.empty()) rows.back().extra_after_em += std::max(0.0f, sp);
                    continue;
                }
            }
            cur_cell.append(body.substr(save, p - save));
            continue;
        }
        cur_cell.push_back(c);
        ++p;
    }

    if (!trim(cur_cell).empty() || !cur_cells.empty()) {
        flush_row(0.0f);
    }
    trailing_rules = std::move(pending_rules);
}

// Forward declaration for recursive nested tabular cells.
texmath::MBox layout_tabular(std::string_view env_name, std::string_view spec_str, std::string_view body_str,
                             float target_width_em, float font_scale, float tabcolsep_em, float arraystretch,
                             const TableContext& ctx, int depth = 0);

// Find matching \end{env} for a \begin{env} starting after \begin{env}.
size_t find_matching_end(std::string_view s, size_t pos, std::string_view env) {
    std::string begin_tok = "\\begin{" + std::string(env) + "}";
    std::string end_tok = "\\end{" + std::string(env) + "}";
    int depth = 1;
    size_t p = pos;
    while (p < s.size()) {
        if (s[p] == '%') {
            while (p < s.size() && s[p] != '\n') ++p;
            continue;
        }
        if (s[p] == '\\') {
            if (s.compare(p, begin_tok.size(), begin_tok) == 0) {
                ++depth;
                p += begin_tok.size();
                continue;
            }
            if (s.compare(p, end_tok.size(), end_tok) == 0) {
                if (--depth == 0) return p;
                p += end_tok.size();
                continue;
            }
        }
        ++p;
    }
    return s.size();
}

// Lay out a \makecell[align]{a \\ b} or \shortstack[align]{a \\ b} cell.
texmath::MBox layout_stacked_cell(std::string_view body, char halign, char valign, float font_scale,
                                  const TextReadOptions& tro, const TableContext& ctx) {
    // Split body on top-level \\.
    std::vector<std::string> lines;
    std::string cur;
    int brace = 0;
    size_t p = 0;
    while (p < body.size()) {
        if (body[p] == '{') { ++brace; cur.push_back(body[p++]); continue; }
        if (body[p] == '}') { if (brace > 0) --brace; cur.push_back(body[p++]); continue; }
        if (brace == 0 && body[p] == '\\' && p + 1 < body.size() && body[p + 1] == '\\') {
            p += 2;
            skip_ws(body, p);
            std::string dummy;
            if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', dummy);
            lines.push_back(trim(cur));
            cur.clear();
            continue;
        }
        cur.push_back(body[p++]);
    }
    lines.push_back(trim(cur));

    const texmath::MacroTable* macros = ctx.preamble ? &ctx.preamble->macros : nullptr;
    std::vector<texmath::MBox> boxes;
    float max_w = 0.0f;
    for (const auto& ln : lines) {
        auto sp = read_text(ln, tro);
        auto b = layout_inline(ctx.lay, sp, macros, ctx.active_text_fonts());
        max_w = std::max(max_w, b.w);
        boxes.push_back(std::move(b));
    }
    if (boxes.empty()) return texmath::MBox{};

    // Stack downward from first line at y = 0.
    texmath::MBox stacked;
    float y = 0.0f;
    for (size_t i = 0; i < boxes.size(); ++i) {
        if (i > 0) {
            float pitch = std::max(1.2f * font_scale, boxes[i - 1].d + boxes[i].h + 0.16f * font_scale);
            y -= pitch;
        }
        float x = 0.0f;
        if (halign == 'c') x = (max_w - boxes[i].w) * 0.5f;
        else if (halign == 'r') x = max_w - boxes[i].w;
        stacked.place(boxes[i], x, y);
    }
    stacked.w = max_w;
    stacked.h = std::max(stacked.h, 0.7f * font_scale);
    stacked.d = std::max(stacked.d, 0.25f * font_scale);

    // Adjust vertical baseline according to valign ('t', 'c', 'b').
    float shift = 0.0f;
    if (valign == 'b') {
        shift = stacked.d - boxes.back().d;
    } else if (valign == 'c') {
        float total_h = stacked.h + stacked.d;
        float mid = 0.25f * font_scale;  // math axis
        shift = mid - (stacked.h - total_h * 0.5f);
    }
    if (std::abs(shift) > 1e-4f) {
        texmath::MBox out;
        out.place(stacked, 0.0f, shift);
        out.w = stacked.w;
        return out;
    }
    return stacked;
}

// Try to parse a cell whose content is a nested tabular/array, \makecell, or \shortstack.
bool try_render_special_cell(std::string_view raw, float font_scale, const TextReadOptions& tro,
                             const TableContext& ctx, int depth, texmath::MBox& out) {
    if (depth >= 8) return false;
    size_t p = 0;
    float local_scale = font_scale;
    while (p < raw.size()) {
        skip_ws(raw, p);
        if (p >= raw.size() || raw[p] != '\\') return false;
        size_t save = p;
        std::string cmd = read_cmd(raw, p);
        if (cmd == "tiny") { local_scale = 0.5f; continue; }
        if (cmd == "scriptsize") { local_scale = 0.7f; continue; }
        if (cmd == "footnotesize") { local_scale = 0.8f; continue; }
        if (cmd == "small") { local_scale = 0.9f; continue; }
        if (cmd == "normalsize") { local_scale = 1.0f; continue; }
        if (cmd == "large") { local_scale = 1.2f; continue; }
        if (cmd == "centering" || cmd == "raggedright" || cmd == "raggedleft") continue;

        if (cmd == "begin") {
            std::string env;
            if (!read_group(raw, p, '{', '}', env)) return false;
            env = trim(env);
            if (env != "tabular" && env != "tabular*" && env != "tabularx" && env != "array") return false;
            size_t body_start = p;
            size_t body_end = find_matching_end(raw, body_start, env);
            std::string_view inner = raw.substr(body_start, body_end - body_start);
            size_t q = 0;
            float tw = 0.0f;
            if (env == "tabular*" || env == "tabularx") {
                std::string w_str;
                read_group(inner, q, '{', '}', w_str);
                tw = parse_length_em(w_str, ctx.text_width_em, ctx.text_width_em);
            }
            char valign = 'c';
            skip_ws(inner, q);
            std::string opt;
            if (q < inner.size() && inner[q] == '[') {
                read_group(inner, q, '[', ']', opt);
                opt = trim(opt);
                if (!opt.empty() && (opt[0] == 't' || opt[0] == 'b' || opt[0] == 'c')) valign = opt[0];
            }
            std::string spec;
            read_group(inner, q, '{', '}', spec);
            float tcs = ctx.preamble ? ctx.preamble->layout.tabcolsep_em() : kTabColSep;
            float ast = ctx.preamble ? ctx.preamble->layout.arraystretch : 1.0f;
            texmath::MBox nested = layout_tabular(env, spec, inner.substr(q), tw, local_scale, tcs, ast, ctx, depth + 1);
            // Adjust nested tabular's baseline according to [t]/[c]/[b].
            float total_h = nested.h + nested.d;
            float dy = 0.0f;
            if (valign == 'c') {
                dy = 0.25f * local_scale - total_h * 0.5f;
            } else if (valign == 't') {
                dy = 0.75f * local_scale - total_h;
            }
            out = texmath::MBox{};
            out.place(nested, 0.0f, dy);
            out.w = nested.w;
            return true;
        }
        if (cmd == "makecell" || cmd == "shortstack") {
            char halign = 'c';
            char valign = (cmd == "shortstack") ? 'b' : 'c';
            skip_ws(raw, p);
            std::string opt;
            if (p < raw.size() && raw[p] == '[') {
                read_group(raw, p, '[', ']', opt);
                for (char ch : opt) {
                    if (ch == 'l' || ch == 'c' || ch == 'r') halign = ch;
                    else if (ch == 't' || ch == 'b') valign = ch;
                }
            }
            std::string body;
            read_group(raw, p, '{', '}', body);
            TextReadOptions local_tro = tro;
            local_tro.initial_format.scale = local_scale;
            out = layout_stacked_cell(body, halign, valign, local_scale, local_tro, ctx);
            return true;
        }
        (void)save;
        return false;
    }
    return false;
}

// Lay out a single tabular/tabular*/tabularx/array environment.
texmath::MBox layout_tabular(std::string_view env_name, std::string_view spec_str, std::string_view body_str,
                             float target_width_em, float font_scale, float tabcolsep_em, float arraystretch,
                             const TableContext& ctx, int depth) {
    TableCols tcols;
    parse_col_spec(spec_str, ctx.text_width_em, tcols);

    std::vector<RowData> rows;
    std::vector<HRule> trailing_rules;
    parse_tabular_body(body_str, ctx.text_width_em, rows, trailing_rules);

    size_t ncols = tcols.cols.size();
    for (const auto& r : rows) {
        size_t c = 0;
        for (const auto& cell : r.cells) c += static_cast<size_t>(cell.col_span);
        ncols = std::max(ncols, c);
    }
    if (ncols == 0) return texmath::MBox{};
    while (tcols.cols.size() < ncols) tcols.cols.push_back(ColSpec{});

    // Compute per-column left/right padding and @{} boxes.
    const float pad = tabcolsep_em * font_scale;
    std::vector<float> pad_left(ncols, pad), pad_right(ncols, pad);
    std::vector<texmath::MBox> at_boxes(ncols + 1);
    TextReadOptions tro;
    tro.preamble = ctx.preamble;
    tro.labels = ctx.labels;
    tro.initial_format.scale = font_scale;

    for (size_t c = 0; c < ncols; ++c) {
        if (tcols.cols[c].custom_pad_before) {
            pad_left[c] = 0.0f;
            if (c > 0) pad_right[c - 1] = 0.0f;
            if (!tcols.cols[c].at_before.empty()) {
                auto sp = read_text(tcols.cols[c].at_before, tro);
                at_boxes[c] = layout_inline(ctx.lay, sp, ctx.preamble ? &ctx.preamble->macros : nullptr,
                                            ctx.active_text_fonts());
            }
        }
    }
    if (tcols.custom_pad_after) {
        pad_right[ncols - 1] = 0.0f;
        if (!tcols.at_after.empty()) {
            auto sp = read_text(tcols.at_after, tro);
            at_boxes[ncols] = layout_inline(ctx.lay, sp, ctx.preamble ? &ctx.preamble->macros : nullptr,
                                            ctx.active_text_fonts());
        }
    }

    const texmath::MacroTable* macros = ctx.preamble ? &ctx.preamble->macros : nullptr;
    const size_t nrows = rows.size();

    // First pass: render non-X cells to determine natural column widths.
    struct LaidCell {
        size_t col = 0;
        int col_span = 1;
        int row_span = 1;
        bool has_custom_spec = false;
        char align = 'l';
        char valign = 't';
        int vrules_left = -1;
        int vrules_right = -1;
        texmath::MBox box;
    };
    std::vector<std::vector<LaidCell>> grid(nrows);
    std::vector<float> col_w(ncols, 0.0f);
    for (size_t c = 0; c < ncols; ++c) {
        if (tcols.cols[c].wrap && !tcols.cols[c].is_x) col_w[c] = tcols.cols[c].width_em;
    }

    auto render_cell_box = [&](const CellData& cd, size_t col_idx, float wrap_w) -> texmath::MBox {
        texmath::MBox special;
        if (try_render_special_cell(cd.raw, font_scale, tro, ctx, depth, special)) {
            return special;
        }
        std::string src_cell = cd.raw;
        if (!cd.has_custom_spec && col_idx < ncols) {
            src_cell = tcols.cols[col_idx].pre_decl + src_cell + tcols.cols[col_idx].post_decl;
        }
        auto spans = read_text(src_cell, tro);
        if (wrap_w > 0.0f) {
            char al = cd.has_custom_spec ? cd.align : (col_idx < ncols ? tcols.cols[col_idx].align : 'l');
            return layout_wrapped(ctx.lay, spans, wrap_w, 0.0f, al, macros, 1.25f, ctx.active_text_fonts());
        }
        return layout_inline(ctx.lay, spans, macros, ctx.active_text_fonts());
    };

    for (size_t r = 0; r < nrows; ++r) {
        size_t col = 0;
        for (const auto& cd : rows[r].cells) {
            if (col >= ncols) break;
            LaidCell lc;
            lc.col = col;
            lc.col_span = std::min(cd.col_span, static_cast<int>(ncols - col));
            lc.row_span = std::min(cd.row_span, static_cast<int>(nrows - r));
            lc.has_custom_spec = cd.has_custom_spec;
            lc.align = cd.has_custom_spec ? cd.align : tcols.cols[col].align;
            lc.valign = tcols.cols[col].valign;
            lc.vrules_left = cd.vrules_left;
            lc.vrules_right = cd.vrules_right;
            float wrap_w = 0.0f;
            if (cd.wrap && cd.wrap_width_em > 0.0f) wrap_w = cd.wrap_width_em;
            else if (lc.col_span == 1 && tcols.cols[col].wrap && !tcols.cols[col].is_x) wrap_w = tcols.cols[col].width_em;
            lc.box = render_cell_box(cd, col, wrap_w);
            if (lc.col_span == 1 && !tcols.cols[col].is_x) {
                col_w[col] = std::max(col_w[col], lc.box.w);
            }
            grid[r].push_back(std::move(lc));
            col += static_cast<size_t>(cd.col_span);
        }
    }

    // Distribute width to tabularx X columns.
    int x_count = 0;
    for (size_t c = 0; c < ncols; ++c) {
        if (tcols.cols[c].is_x) ++x_count;
    }
    if (x_count > 0) {
        float used = 0.0f;
        for (size_t c = 0; c < ncols; ++c) {
            used += pad_left[c] + pad_right[c] + at_boxes[c].w;
            if (!tcols.cols[c].is_x) used += col_w[c];
        }
        used += at_boxes[ncols].w;
        float tw = target_width_em > 0.0f ? target_width_em : ctx.text_width_em;
        float xw = std::max(4.0f, (tw - used) / static_cast<float>(x_count));
        for (size_t c = 0; c < ncols; ++c) {
            if (tcols.cols[c].is_x) col_w[c] = xw;
        }
        // Re-render X-column cells wrapped at xw.
        for (size_t r = 0; r < nrows; ++r) {
            for (size_t i = 0; i < grid[r].size() && i < rows[r].cells.size(); ++i) {
                auto& lc = grid[r][i];
                if (lc.col_span == 1 && tcols.cols[lc.col].is_x) {
                    lc.box = render_cell_box(rows[r].cells[i], lc.col, xw);
                }
            }
        }
    }

    // Expand columns if any \multicolumn cell is wider than its spanned columns.
    for (size_t r = 0; r < nrows; ++r) {
        for (const auto& lc : grid[r]) {
            if (lc.col_span > 1) {
                float span_w = 0.0f;
                for (int k = 0; k < lc.col_span; ++k) {
                    size_t c = lc.col + static_cast<size_t>(k);
                    span_w += col_w[c];
                    if (k > 0) span_w += pad_right[c - 1] + pad_left[c] + at_boxes[c].w;
                }
                if (lc.box.w > span_w) {
                    float extra = (lc.box.w - span_w) / static_cast<float>(lc.col_span);
                    for (int k = 0; k < lc.col_span; ++k) col_w[lc.col + static_cast<size_t>(k)] += extra;
                }
            }
        }
    }

    // Reserve horizontal space for outer vertical rules so left/right borders always sit inside [0, total_w].
    int max_left_vrules = tcols.cols[0].vrules_before;
    int max_right_vrules = tcols.vrules_after;
    for (size_t r = 0; r < nrows; ++r) {
        for (const auto& lc : grid[r]) {
            if (lc.has_custom_spec) {
                if (lc.col == 0 && lc.vrules_left > max_left_vrules) max_left_vrules = lc.vrules_left;
                if (lc.col + static_cast<size_t>(lc.col_span) == ncols && lc.vrules_right > max_right_vrules) {
                    max_right_vrules = lc.vrules_right;
                }
            }
        }
    }
    const float vrule_pitch = 0.14f;
    auto vrule_band_w = [&](int count) -> float {
        return count > 0 ? (kVlineW + static_cast<float>(count - 1) * vrule_pitch) : 0.0f;
    };
    const float left_band = vrule_band_w(max_left_vrules);
    const float right_band = vrule_band_w(max_right_vrules);

    // Compute x coordinates of each column's outer left/right edge and content left edge.
    std::vector<float> col_outer_l(ncols, 0.0f), col_content_l(ncols, 0.0f), col_outer_r(ncols, 0.0f);
    float cur_x = left_band;
    for (size_t c = 0; c < ncols; ++c) {
        cur_x += at_boxes[c].w;
        col_outer_l[c] = cur_x;
        cur_x += pad_left[c];
        col_content_l[c] = cur_x;
        cur_x += col_w[c];
        cur_x += pad_right[c];
        col_outer_r[c] = cur_x;
    }
    cur_x += at_boxes[ncols].w + right_band;
    const float total_w = cur_x;

    // Compute row heights and depths (excluding multirow cells from single-row inflation unless needed).
    const float strut_h = 0.85f * font_scale * arraystretch;
    const float strut_d = 0.35f * font_scale * arraystretch;
    std::vector<float> row_h(nrows, strut_h), row_d(nrows, strut_d);
    for (size_t r = 0; r < nrows; ++r) {
        for (const auto& lc : grid[r]) {
            if (lc.row_span == 1) {
                row_h[r] = std::max(row_h[r], lc.box.h + 0.12f * font_scale);
                row_d[r] = std::max(row_d[r], lc.box.d + 0.12f * font_scale);
            }
        }
    }

    // Compute vertical positions top-down (y starts at 0 and grows negative downward).
    std::vector<float> row_top(nrows, 0.0f);
    std::vector<float> row_base(nrows, 0.0f);
    std::vector<float> row_bot(nrows, 0.0f);

    texmath::MBox out;
    float y = 0.0f;

    auto emit_rules = [&](const std::vector<HRule>& rules) {
        if (rules.empty()) return;
        // Group consecutive cmidrule/cline rules on the same horizontal band!
        size_t i = 0;
        while (i < rules.size()) {
            const auto& r = rules[i];
            if (r.kind == HRule::CmidRule || r.kind == HRule::Cline) {
                float max_above = r.above_sep, max_below = r.below_sep, max_t = r.thickness;
                size_t j = i;
                while (j < rules.size() && rules[j].kind == r.kind) {
                    max_above = std::max(max_above, rules[j].above_sep);
                    max_below = std::max(max_below, rules[j].below_sep);
                    max_t = std::max(max_t, rules[j].thickness);
                    ++j;
                }
                y -= max_above;
                for (size_t k = i; k < j; ++k) {
                    const auto& cr = rules[k];
                    size_t c1 = static_cast<size_t>(std::clamp(cr.col_start - 1, 0, static_cast<int>(ncols) - 1));
                    size_t c2 = static_cast<size_t>(std::clamp(cr.col_end - 1, static_cast<int>(c1), static_cast<int>(ncols) - 1));
                    float x0 = col_outer_l[c1] + (cr.trim_left ? kCmidRuleKern * font_scale : 0.0f);
                    float x1 = col_outer_r[c2] - (cr.trim_right ? kCmidRuleKern * font_scale : 0.0f);
                    if (x1 > x0) {
                        out.items.push_back(texmath::RuleItem{x0, y - cr.thickness, x1 - x0, cr.thickness});
                    }
                }
                y -= max_t + max_below;
                i = j;
            } else {
                y -= r.above_sep;
                out.items.push_back(texmath::RuleItem{0.0f, y - r.thickness, total_w, r.thickness});
                y -= r.thickness + r.below_sep;
                ++i;
            }
        }
    };

    for (size_t r = 0; r < nrows; ++r) {
        emit_rules(rows[r].rules_before);
        row_top[r] = y;
        row_base[r] = y - row_h[r];
        row_bot[r] = row_base[r] - row_d[r] - rows[r].extra_after_em;
        y = row_bot[r];
    }
    emit_rules(trailing_rules);
    const float total_bottom = y;

    // Draw vertical rules per row, honouring \multicolumn border overrides (including removing omitted rules).
    auto draw_vrules_centered = [&](float x, int count, float y_top, float y_bot) {
        if (count <= 0 || y_top <= y_bot) return;
        for (int k = 0; k < count; ++k) {
            float rx = x + (k - (count - 1) * 0.5f) * vrule_pitch;
            out.items.push_back(texmath::RuleItem{rx - kVlineW * 0.5f, y_bot, kVlineW, y_top - y_bot});
        }
    };
    auto draw_vrules_left_edge = [&](int count, float y_top, float y_bot) {
        if (count <= 0 || y_top <= y_bot) return;
        for (int k = 0; k < count; ++k) {
            out.items.push_back(texmath::RuleItem{static_cast<float>(k) * vrule_pitch, y_bot, kVlineW, y_top - y_bot});
        }
    };
    auto draw_vrules_right_edge = [&](int count, float y_top, float y_bot) {
        if (count <= 0 || y_top <= y_bot) return;
        const float start_x = total_w - vrule_band_w(count);
        for (int k = 0; k < count; ++k) {
            out.items.push_back(texmath::RuleItem{start_x + static_cast<float>(k) * vrule_pitch, y_bot, kVlineW,
                                                  y_top - y_bot});
        }
    };

    for (size_t r = 0; r < nrows; ++r) {
        float y_top = row_top[r];
        float y_bot = row_bot[r];
        // Build per-boundary vertical rule counts for this row from column spec, then apply \multicolumn overrides.
        std::vector<int> vrules(ncols + 1, 0);
        for (size_t c = 0; c < ncols; ++c) vrules[c] = tcols.cols[c].vrules_before;
        vrules[ncols] = tcols.vrules_after;
        for (const auto& lc : grid[r]) {
            if (lc.has_custom_spec) {
                for (int k = 1; k < lc.col_span; ++k) vrules[lc.col + static_cast<size_t>(k)] = 0;
                const size_t right_b = lc.col + static_cast<size_t>(lc.col_span);
                if (right_b <= ncols) vrules[right_b] = std::max(0, lc.vrules_right);
                if (lc.col == 0) {
                    vrules[0] = std::max(0, lc.vrules_left);
                } else if (lc.vrules_left > 0) {
                    vrules[lc.col] = lc.vrules_left;
                }
            } else {
                for (int k = 1; k < lc.col_span; ++k) vrules[lc.col + static_cast<size_t>(k)] = 0;
            }
        }

        draw_vrules_left_edge(vrules[0], y_top, y_bot);
        for (size_t c = 1; c < ncols; ++c) {
            draw_vrules_centered(col_outer_l[c], vrules[c], y_top, y_bot);
        }
        draw_vrules_right_edge(vrules[ncols], y_top, y_bot);

        // Place @{} separator boxes on each row baseline.
        for (size_t c = 0; c <= ncols; ++c) {
            if (!at_boxes[c].items.empty()) {
                float ax = (c < ncols) ? (col_outer_l[c] - at_boxes[c].w) : col_outer_r[ncols - 1];
                out.place(at_boxes[c], ax, row_base[r]);
            }
        }
    }

    // Place cell contents.
    for (size_t r = 0; r < nrows; ++r) {
        for (const auto& lc : grid[r]) {
            size_t c1 = lc.col;
            size_t c2 = lc.col + static_cast<size_t>(lc.col_span) - 1;
            float avail_l = col_content_l[c1];
            float avail_r = col_outer_r[c2] - pad_right[c2];
            float avail_w = std::max(0.0f, avail_r - avail_l);

            float x = avail_l;
            if (lc.align == 'c') x = avail_l + (avail_w - lc.box.w) * 0.5f;
            else if (lc.align == 'r') x = avail_r - lc.box.w;

            float cell_y = row_base[r];
            if (lc.row_span > 1) {
                size_t r2 = std::min(nrows - 1, r + static_cast<size_t>(lc.row_span) - 1);
                float span_mid = (row_top[r] + row_bot[r2]) * 0.5f;
                float box_mid = (lc.box.h - lc.box.d) * 0.5f;
                cell_y = span_mid - box_mid;
            } else if (lc.valign == 'm') {
                float row_mid = (row_top[r] + row_bot[r]) * 0.5f;
                float box_mid = (lc.box.h - lc.box.d) * 0.5f;
                cell_y = row_mid - box_mid;
            } else if (lc.valign == 'b') {
                cell_y = row_bot[r] + lc.box.d;
            }
            out.place(lc.box, x, cell_y);
        }
    }

    // Shift everything up so baseline is at bottom (h = total_h, d = 0) for clean SVG/PNG framing.
    texmath::MBox final_box;
    final_box.place(out, 0.0f, -total_bottom);
    final_box.w = total_w;
    final_box.h = -total_bottom;
    final_box.d = 0.0f;
    (void)env_name;
    return final_box;
}

struct BoxScaling {
    float max_width_em = 0.0f;
    float max_height_em = 0.0f;
    float exact_width_em = 0.0f;
    float exact_height_em = 0.0f;
    float scale_factor = 1.0f;
};

void parse_adjustbox_opts(std::string_view opts, float text_width_em, BoxScaling& sc) {
    size_t start = 0;
    int depth = 0;
    for (size_t i = 0; i <= opts.size(); ++i) {
        if (i < opts.size()) {
            if (opts[i] == '{') ++depth;
            else if (opts[i] == '}' && depth > 0) --depth;
        }
        if (i == opts.size() || (opts[i] == ',' && depth == 0)) {
            std::string item = trim(opts.substr(start, i - start));
            start = i + 1;
            if (item.empty()) continue;
            size_t eq = item.find('=');
            if (eq == std::string::npos) continue;
            std::string key = trim(item.substr(0, eq));
            std::string val = trim(item.substr(eq + 1));
            if (!val.empty() && val.front() == '{' && val.back() == '}') {
                val = trim(val.substr(1, val.size() - 2));
            }
            if (key == "max width") {
                float w = parse_length_em(val, text_width_em, 0.0f);
                if (w > 0.0f) sc.max_width_em = w;
            } else if (key == "max height" || key == "max totalheight") {
                float h = parse_length_em(val, text_width_em, 0.0f);
                if (h > 0.0f) sc.max_height_em = h;
            } else if (key == "width") {
                float w = parse_length_em(val, text_width_em, 0.0f);
                if (w > 0.0f) sc.exact_width_em = w;
            } else if (key == "height" || key == "totalheight") {
                float h = parse_length_em(val, text_width_em, 0.0f);
                if (h > 0.0f) sc.exact_height_em = h;
            } else if (key == "scale") {
                char* end = nullptr;
                double f = std::strtod(val.c_str(), &end);
                if (end && end != val.c_str() && std::isfinite(f) && f > 0.05 && f <= 20.0) {
                    sc.scale_factor *= static_cast<float>(f);
                }
            }
        }
    }
}

float compute_box_scale(const texmath::MBox& b, const BoxScaling& sc) {
    float s = sc.scale_factor;
    if (sc.exact_width_em > 0.0f && b.w > 1e-4f) {
        float sw = sc.exact_width_em / b.w;
        if (sc.exact_height_em > 0.0f && (b.h + b.d) > 1e-4f) {
            s *= std::min(sw, sc.exact_height_em / (b.h + b.d));
        } else {
            s *= sw;
        }
    } else if (sc.exact_height_em > 0.0f && (b.h + b.d) > 1e-4f) {
        s *= sc.exact_height_em / (b.h + b.d);
    }
    if (sc.max_width_em > 0.0f && b.w * s > sc.max_width_em) {
        s = sc.max_width_em / b.w;
    }
    if (sc.max_height_em > 0.0f && (b.h + b.d) * s > sc.max_height_em) {
        s = sc.max_height_em / (b.h + b.d);
    }
    return std::clamp(s, 0.05f, 20.0f);
}

}  // namespace

texmath::MBox render_table(std::string_view src, const TableContext& ctx) {
    // Unwrap outer table/table* float, size declarations, \setlength{\tabcolsep}, \renewcommand{\arraystretch},
    // and adjustbox / \resizebox / \scalebox with real scaling.
    std::string caption_text;
    std::string label_key;
    bool caption_below = false;
    bool saw_tabular = false;
    bool is_float = false;
    float font_scale = 1.0f;
    float caption_scale = ctx.preamble ? ctx.preamble->layout.caption_scale : 1.0f;
    bool explicit_size_set = false;
    float tabcolsep_em = ctx.preamble ? ctx.preamble->layout.tabcolsep_em() : kTabColSep;
    float arraystretch = ctx.preamble ? ctx.preamble->layout.arraystretch : 1.0f;
    BoxScaling box_scale;

    std::string tab_env, tab_spec, tab_body;
    float target_width_em = 0.0f;

    auto scan_content = [&](auto& self, std::string_view s, int depth) -> void {
        if (depth > 16) return;
        size_t p = 0;
        while (p < s.size()) {
            skip_ws(s, p);
            if (p >= s.size()) break;
            if (s[p] != '\\') {
                ++p;
                continue;
            }
            std::string cmd = read_cmd(s, p);
            if (cmd == "begingroup" || cmd == "endgroup") {
                continue;
            }
            if (cmd == "begin") {
                std::string env;
                if (!read_group(s, p, '{', '}', env)) continue;
                env = trim(env);
                size_t body_start = p;
                size_t body_end = find_matching_end(s, body_start, env);
                std::string_view inner = s.substr(body_start, body_end - body_start);
                p = std::min(s.size(), body_end + 6 + env.size());

                if (env == "table" || env == "table*") {
                    is_float = true;
                    // Skip optional placement [htbp!]
                    size_t q = 0;
                    skip_ws(inner, q);
                    std::string dummy;
                    if (q < inner.size() && inner[q] == '[') read_group(inner, q, '[', ']', dummy);
                    self(self, inner.substr(q), depth + 1);
                } else if (env == "adjustbox") {
                    size_t q = 0;
                    std::string opts;
                    read_group(inner, q, '{', '}', opts);
                    parse_adjustbox_opts(opts, ctx.text_width_em, box_scale);
                    self(self, inner.substr(q), depth + 1);
                } else if (env == "center" || env == "flushleft" || env == "flushright" || env == "minipage") {
                    size_t q = 0;
                    std::string dummy;
                    if (env == "minipage") {
                        skip_ws(inner, q);
                        if (q < inner.size() && inner[q] == '[') read_group(inner, q, '[', ']', dummy);
                        read_group(inner, q, '{', '}', dummy);
                    }
                    self(self, inner.substr(q), depth + 1);
                } else if (env == "tabular" || env == "tabular*" || env == "tabularx" || env == "array") {
                    saw_tabular = true;
                    tab_env = env;
                    size_t q = 0;
                    if (env == "tabular*" || env == "tabularx") {
                        std::string w_str;
                        read_group(inner, q, '{', '}', w_str);
                        target_width_em = parse_length_em(w_str, ctx.text_width_em, ctx.text_width_em);
                    }
                    skip_ws(inner, q);
                    std::string opt;
                    if (q < inner.size() && inner[q] == '[') read_group(inner, q, '[', ']', opt);
                    read_group(inner, q, '{', '}', tab_spec);
                    tab_body = std::string(inner.substr(q));
                }
            } else if (cmd == "caption") {
                std::string opt, cap;
                skip_ws(s, p);
                if (p < s.size() && s[p] == '[') read_group(s, p, '[', ']', opt);
                read_group(s, p, '{', '}', cap);
                caption_text = cap;
                caption_below = saw_tabular;
                if (explicit_size_set) caption_scale = font_scale;
            } else if (cmd == "label") {
                std::string lbl;
                read_group(s, p, '{', '}', lbl);
                label_key = trim(lbl);
            } else if (cmd == "setlength" || cmd == "addtolength") {
                std::string target, val;
                read_group(s, p, '{', '}', target);
                read_group(s, p, '{', '}', val);
                target = trim(target);
                if (!target.empty() && target[0] == '\\') target.erase(0, 1);
                if (target == "tabcolsep") {
                    float em = parse_length_em(val, ctx.text_width_em, -1.0f);
                    if (em >= 0.0f) tabcolsep_em = (cmd == "addtolength") ? std::max(0.0f, tabcolsep_em + em) : em;
                }
            } else if (cmd == "renewcommand") {
                skip_ws(s, p);
                if (p < s.size() && s[p] == '*') ++p;
                std::string target, val;
                read_group(s, p, '{', '}', target);
                read_group(s, p, '{', '}', val);
                target = trim(target);
                if (!target.empty() && target[0] == '\\') target.erase(0, 1);
                if (target == "arraystretch") {
                    char* end = nullptr;
                    double v = std::strtod(trim(val).c_str(), &end);
                    if (end && end != val.c_str() && std::isfinite(v) && v > 0.1 && v <= 10.0) {
                        arraystretch = static_cast<float>(v);
                    }
                }
            } else if (cmd == "resizebox") {
                std::string w, h, body;
                read_group(s, p, '{', '}', w);
                read_group(s, p, '{', '}', h);
                read_group(s, p, '{', '}', body);
                w = trim(w);
                h = trim(h);
                if (!w.empty() && w != "!") {
                    float wem = parse_length_em(w, ctx.text_width_em, 0.0f);
                    if (wem > 0.0f) box_scale.exact_width_em = wem;
                }
                if (!h.empty() && h != "!") {
                    float hem = parse_length_em(h, ctx.text_width_em, 0.0f);
                    if (hem > 0.0f) box_scale.exact_height_em = hem;
                }
                self(self, body, depth + 1);
            } else if (cmd == "scalebox") {
                std::string fstr, vstr, body;
                read_group(s, p, '{', '}', fstr);
                skip_ws(s, p);
                if (p < s.size() && s[p] == '[') read_group(s, p, '[', ']', vstr);
                read_group(s, p, '{', '}', body);
                char* end = nullptr;
                double f = std::strtod(trim(fstr).c_str(), &end);
                if (end && end != fstr.c_str() && std::isfinite(f) && f > 0.05 && f <= 20.0) {
                    box_scale.scale_factor *= static_cast<float>(f);
                }
                self(self, body, depth + 1);
            } else if (cmd == "adjustbox") {
                std::string opts, body;
                read_group(s, p, '{', '}', opts);
                read_group(s, p, '{', '}', body);
                parse_adjustbox_opts(opts, ctx.text_width_em, box_scale);
                self(self, body, depth + 1);
            } else if (cmd == "tiny") { font_scale = 0.5f; explicit_size_set = true; }
            else if (cmd == "scriptsize") { font_scale = 0.7f; explicit_size_set = true; }
            else if (cmd == "footnotesize") { font_scale = 0.8f; explicit_size_set = true; }
            else if (cmd == "small") { font_scale = 0.9f; explicit_size_set = true; }
            else if (cmd == "normalsize") { font_scale = 1.0f; explicit_size_set = true; }
            else if (cmd == "large") { font_scale = 1.2f; explicit_size_set = true; }
            else if (cmd == "Large") { font_scale = 1.44f; explicit_size_set = true; }
        }
    };

    scan_content(scan_content, src, 0);

    texmath::MBox tab_box = layout_tabular(tab_env, tab_spec, tab_body, target_width_em, font_scale, tabcolsep_em,
                                           arraystretch, ctx);
    float s = compute_box_scale(tab_box, box_scale);
    if (std::abs(s - 1.0f) > 1e-4f) tab_box = scale_box(tab_box, s);

    // Handle table float counter, label, and class-styled caption.
    if (is_float && !caption_text.empty()) {
        const CaptionStyle cs = ctx.preamble ? ctx.preamble->layout.caption : CaptionStyle{};
        std::string num_str;
        bool from_aux = false;
        if (!label_key.empty() && ctx.preamble) {
            if (auto it = ctx.preamble->aux_labels.find(label_key); it != ctx.preamble->aux_labels.end()) {
                num_str = clean_aux_number(it->second.num);
                from_aux = !num_str.empty();
            }
        }
        if (!from_aux) {
            int num = 1;
            if (ctx.table_counter) num = ++(*ctx.table_counter);
            num_str = format_counter(num, cs.table_counter);
        }
        if (!label_key.empty() && ctx.labels) (*ctx.labels)[label_key] = num_str;

        const float cap_sc = caption_scale;
        const texmath::MacroTable* macros = ctx.preamble ? &ctx.preamble->macros : nullptr;

        auto make_label_opts = [&]() {
            TextReadOptions o;
            o.preamble = ctx.preamble;
            o.labels = ctx.labels;
            o.initial_format.scale = cap_sc;
            o.initial_format.bold = cs.label_bold;
            o.initial_format.italic = cs.label_italic;
            o.initial_format.small_caps = cs.label_sc;
            o.initial_format.sans = cs.label_sans;
            return o;
        };
        auto make_text_opts = [&]() {
            TextReadOptions o;
            o.preamble = ctx.preamble;
            o.labels = ctx.labels;
            o.initial_format.scale = cap_sc;
            o.initial_format.bold = cs.text_bold;
            o.initial_format.italic = cs.text_italic;
            o.initial_format.small_caps = cs.text_sc;
            o.initial_format.sans = cs.text_sans;
            return o;
        };

        texmath::MBox cap_box;
        bool cap_centered = false;
        bool cap_right = false;

        if (cs.sep_newline) {
            // Two-part caption: label on its own line (e.g. IEEEtran "TABLE V"), followed by caption text.
            auto lbl_spans = read_text(cs.table_name + " " + num_str, make_label_opts());
            auto txt_spans = read_text(caption_text, make_text_opts());
            texmath::MBox lbl_box = layout_inline(ctx.lay, lbl_spans, macros, ctx.active_text_fonts());
            texmath::MBox txt_single = layout_inline(ctx.lay, txt_spans, macros, ctx.active_text_fonts());

            char wrap_align = 'l';
            if (cs.align == CaptionStyle::Align::Center) {
                wrap_align = 'c';
                cap_centered = true;
            } else if (cs.align == CaptionStyle::Align::Right) {
                wrap_align = 'r';
                cap_right = true;
            } else if (cs.align == CaptionStyle::Align::Standard && cs.singlelinecheck &&
                       txt_single.w <= ctx.text_width_em) {
                wrap_align = 'c';
                cap_centered = true;
            }
            texmath::MBox txt_box = (txt_single.w <= ctx.text_width_em)
                                        ? txt_single
                                        : layout_wrapped(ctx.lay, txt_spans, ctx.text_width_em, 0.0f, wrap_align, macros,
                                                         1.25f, ctx.active_text_fonts());

            float cw = std::max(lbl_box.w, txt_box.w);
            float line_gap = 0.28f * cap_sc;
            float lbl_x = (wrap_align == 'c') ? (cw - lbl_box.w) * 0.5f
                                              : (wrap_align == 'r' ? cw - lbl_box.w : 0.0f);
            float txt_x = (wrap_align == 'c') ? (cw - txt_box.w) * 0.5f
                                              : (wrap_align == 'r' ? cw - txt_box.w : 0.0f);
            float txt_h = txt_box.h + txt_box.d;
            cap_box.place(txt_box, txt_x, txt_box.d);
            cap_box.place(lbl_box, lbl_x, txt_h + line_gap + lbl_box.d);
            cap_box.w = cw;
            cap_box.h = txt_h + line_gap + lbl_box.h + lbl_box.d;
            cap_box.d = 0.0f;
        } else {
            std::string lbl_str = cs.table_name + " " + num_str + (cs.sep_in_label_font ? cs.sep : "");
            auto cap_spans = read_text(lbl_str, make_label_opts());
            if (!cs.sep_in_label_font && !cs.sep.empty()) {
                auto sep_spans = read_text(cs.sep, make_text_opts());
                cap_spans.insert(cap_spans.end(), sep_spans.begin(), sep_spans.end());
            }
            auto txt_spans = read_text(caption_text, make_text_opts());
            cap_spans.insert(cap_spans.end(), txt_spans.begin(), txt_spans.end());

            texmath::MBox single_line = layout_inline(ctx.lay, cap_spans, macros, ctx.active_text_fonts());
            bool fits_one = (single_line.w <= ctx.text_width_em);
            char wrap_align = 'l';
            if (cs.align == CaptionStyle::Align::Center) {
                wrap_align = 'c';
                cap_centered = true;
            } else if (cs.align == CaptionStyle::Align::Right) {
                wrap_align = 'r';
                cap_right = true;
            } else if (cs.align == CaptionStyle::Align::Standard && cs.singlelinecheck && fits_one) {
                wrap_align = 'c';
                cap_centered = true;
            }
            cap_box = fits_one ? single_line
                               : layout_wrapped(ctx.lay, cap_spans, ctx.text_width_em, 0.0f, wrap_align, macros,
                                                1.25f, ctx.active_text_fonts());
        }

        const float gap = 0.8f * cap_sc;
        const float out_w = std::max(tab_box.w, cap_box.w);
        const float tab_x = (out_w - tab_box.w) * 0.5f;
        const float cap_x = cap_centered ? (out_w - cap_box.w) * 0.5f
                                         : (cap_right ? (out_w - cap_box.w) : 0.0f);

        texmath::MBox out;
        if (!caption_below) {
            // Caption above table
            float tab_h = tab_box.h + tab_box.d;
            out.place(tab_box, tab_x, tab_box.d);
            out.place(cap_box, cap_x, tab_h + gap + cap_box.d);
            out.w = out_w;
            out.h = tab_h + gap + cap_box.h + cap_box.d;
            out.d = 0.0f;
        } else {
            // Caption below table
            float cap_h = cap_box.h + cap_box.d;
            out.place(cap_box, cap_x, cap_box.d);
            out.place(tab_box, tab_x, cap_h + gap + tab_box.d);
            out.w = out_w;
            out.h = cap_h + gap + tab_box.h + tab_box.d;
            out.d = 0.0f;
        }
        return out;
    }

    return tab_box;
}

}  // namespace latex
