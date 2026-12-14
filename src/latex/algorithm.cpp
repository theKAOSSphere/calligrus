// LaTeX algorithm layout for algorithm2e, algpseudocode/algorithmicx, and old algorithmic.
#include "algorithm.h"
#include "text_draw.h"
#include "text_reader.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace latex {
namespace {

constexpr int kMaxBlockDepth = 32;
constexpr size_t kMaxLines = 2000;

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

// A single logical line in a rendered algorithm.
struct AlgoLine {
    int indent = 0;
    bool numbered = false;
    bool force_number = false;  // \nl in LinesNumberedHidden
    bool is_blank = false;
    bool is_inout = false;      // \SetKwInOut: label left, bold ':' aligned to \inoutsize, hanging value
    bool is_input = false;      // \SetKwInput (\KwIn, \KwOut, \KwData, \KwResult): bold 'label:', hanging value
    bool flush_left = false;    // \Require / \Ensure in algorithmic start at x = 0
    float font_scale = 1.0f;    // active size declaration (\footnotesize, \small, ...)
    std::string inout_label;    // e.g. "Input" for \KwIn, "Data" for \KwData
    std::vector<std::string> inout_snapshot;  // all \SetKwInOut labels declared up to this line (for \inoutsize)
    std::vector<std::string> line_labels;     // from \nllabel{x}
    std::string text;           // LaTeX text for main content
    std::string right_comment;  // right-aligned side comment (LaTeX text)
    int line_number = 0;        // assigned during layout
};

// A vertical block bar drawn in algorithm2e vlined / lined mode.
struct VLineSpan {
    int indent = 0;             // indent level of the block header
    size_t first_line = 0;      // first line inside the block body
    size_t last_line = 0;       // last line inside the block body
    bool tick = true;           // horizontal tick at bottom (vlined)
};

// ============================================================================
// algorithm2e parser & renderer
// ============================================================================

std::string format_algo2e_comment(const PreambleState& pre, const std::string& cmd, const std::string& body) {
    std::string st = "// ", en;
    if (cmd == "tcc") {
        st = "/* ";
        en = " */";
    } else if (auto it = pre.kw_comment.find(cmd); it != pre.kw_comment.end()) {
        st = it->second.start;
        en = it->second.end;
    }
    return "\\texttt{" + st + body + en + "}";
}

// Parse a side comment like (\tcp*[f]{note}) or (note) that appears right after a block command.
std::string parse_side_comment(std::string_view s, size_t& p, const PreambleState& pre) {
    size_t save = p;
    skip_ws(s, p);
    if (p >= s.size() || s[p] != '(') {
        p = save;
        return {};
    }
    std::string inner;
    read_group(s, p, '(', ')', inner);
    inner = trim(inner);
    if (inner.empty()) return {};
    size_t q = 0;
    if (inner[q] == '\\') {
        std::string cmd = read_cmd(inner, q);
        if (q < inner.size() && inner[q] == '*') ++q;
        std::string opt, body;
        skip_ws(inner, q);
        if (q < inner.size() && inner[q] == '[') read_group(inner, q, '[', ']', opt);
        if (read_group(inner, q, '{', '}', body)) {
            if (cmd == "tcp" || cmd == "tcc" || pre.kw_comment.count(cmd)) {
                return format_algo2e_comment(pre, cmd, body);
            }
        }
    }
    return inner;
}

class Algo2eParser {
public:
    Algo2eParser(PreambleState pre) : pre_(std::move(pre)) {}

    Algo2eOptions& opts() { return pre_.algo2e; }
    const PreambleState& preamble() const { return pre_; }

    std::string caption;
    std::string label;
    std::vector<AlgoLine> lines;
    std::vector<VLineSpan> vlines;

    void parse(std::string_view body, int indent, int depth) {
        if (depth > kMaxBlockDepth || lines.size() >= kMaxLines) return;
        std::string cur;
        std::string cur_comment;
        std::vector<std::string> cur_labels;
        bool cur_force_nl = false;

        auto flush_stmt = [&](bool add_semi) {
            std::string t = trim(cur);
            if (!t.empty() || !cur_comment.empty()) {
                if (add_semi && !pre_.algo2e.dont_print_semicolon && !t.empty()) t += ";";
                AlgoLine ln;
                ln.indent = indent;
                ln.numbered = true;
                ln.force_number = cur_force_nl;
                ln.font_scale = cur_scale_;
                ln.line_labels = std::move(cur_labels);
                cur_labels.clear();
                ln.text = std::move(t);
                ln.right_comment = std::move(cur_comment);
                lines.push_back(std::move(ln));
            }
            cur.clear();
            cur_comment.clear();
            cur_force_nl = false;
        };

        auto emit_block = [&](const std::string& header, const std::string& side_cmt, std::string_view sub_body,
                              const std::string& end_kw, bool emit_end) {
            flush_stmt(false);
            if (lines.size() >= kMaxLines) return;
            AlgoLine hdr;
            hdr.indent = indent;
            hdr.numbered = true;
            hdr.force_number = cur_force_nl;
            hdr.font_scale = cur_scale_;
            hdr.line_labels = std::move(cur_labels);
            cur_labels.clear();
            hdr.text = header;
            hdr.right_comment = side_cmt;
            lines.push_back(std::move(hdr));
            cur_force_nl = false;

            size_t body_first = lines.size();
            parse(sub_body, indent + 1, depth + 1);
            size_t body_last = lines.size();

            if (body_last > body_first && (pre_.algo2e.vlined || pre_.algo2e.lined)) {
                vlines.push_back(VLineSpan{indent, body_first, body_last - 1, pre_.algo2e.vlined && emit_end});
            }
            if (emit_end && !end_kw.empty() && !pre_.algo2e.noend && !pre_.algo2e.vlined && lines.size() < kMaxLines) {
                AlgoLine end_ln;
                end_ln.indent = indent;
                end_ln.numbered = true;
                end_ln.font_scale = cur_scale_;
                end_ln.text = "\\textbf{" + end_kw + "}";
                lines.push_back(std::move(end_ln));
            }
        };

        size_t p = 0;
        while (p < body.size() && lines.size() < kMaxLines) {
            char c = body[p];
            if (c == '%') {
                while (p < body.size() && body[p] != '\n') ++p;
                continue;
            }
            if (c != '\\') {
                if (c == '\r' || c == '\n') {
                    if (!cur.empty() && cur.back() != ' ') cur.push_back(' ');
                } else {
                    cur.push_back(c);
                }
                ++p;
                continue;
            }

            size_t save = p;
            std::string cmd = read_cmd(body, p);

            // Statement terminators
            if (cmd == ";") {
                flush_stmt(true);
                continue;
            }
            if (cmd == "\\") {
                // Optional [len]
                skip_ws(body, p);
                std::string dummy;
                if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', dummy);
                flush_stmt(false);
                continue;
            }
            if (cmd == "BlankLine") {
                flush_stmt(false);
                AlgoLine bl;
                bl.indent = indent;
                bl.is_blank = true;
                lines.push_back(std::move(bl));
                continue;
            }
            if (cmd == "nl") {
                cur_force_nl = true;
                continue;
            }

            // Caption and label
            if (cmd == "caption") {
                std::string opt, cap;
                skip_ws(body, p);
                if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', opt);
                read_group(body, p, '{', '}', cap);
                caption = cap;
                continue;
            }
            if (cmd == "label") {
                std::string lbl;
                read_group(body, p, '{', '}', lbl);
                label = trim(lbl);
                continue;
            }
            if (cmd == "nllabel") {
                std::string lbl;
                read_group(body, p, '{', '}', lbl);
                lbl = trim(lbl);
                if (!lbl.empty()) {
                    // If \nllabel immediately follows a terminated statement (e.g. ...;\nllabel{x}),
                    // attach it to that just-emitted numbered line; otherwise to the current line.
                    if (trim(cur).empty() && !lines.empty() && lines.back().numbered) {
                        lines.back().line_labels.push_back(lbl);
                    } else {
                        cur_labels.push_back(lbl);
                    }
                }
                continue;
            }

            // Size and grouping declarations at statement level: apply to subsequent lines without emitting a line.
            if (cmd == "begingroup" || cmd == "endgroup" || cmd == "centering" || cmd == "noindent" ||
                cmd == "indent") {
                continue;
            }
            if (trim(cur).empty() &&
                (cmd == "tiny" || cmd == "scriptsize" || cmd == "footnotesize" || cmd == "small" ||
                 cmd == "normalsize" || cmd == "large" || cmd == "Large" || cmd == "LARGE")) {
                if (cmd == "tiny") cur_scale_ = 0.5f;
                else if (cmd == "scriptsize") cur_scale_ = 0.7f;
                else if (cmd == "footnotesize") cur_scale_ = 0.8f;
                else if (cmd == "small") cur_scale_ = 0.9f;
                else if (cmd == "normalsize") cur_scale_ = 1.0f;
                else if (cmd == "large") cur_scale_ = 1.2f;
                else if (cmd == "Large") cur_scale_ = 1.44f;
                else if (cmd == "LARGE") cur_scale_ = 1.728f;
                continue;
            }

            // Local option overrides
            if (cmd == "DontPrintSemicolon") { pre_.algo2e.dont_print_semicolon = true; continue; }
            if (cmd == "PrintSemicolon") { pre_.algo2e.dont_print_semicolon = false; continue; }
            if (cmd == "SetAlgoLined") { pre_.algo2e.lined = true; pre_.algo2e.vlined = false; pre_.algo2e.noline = false; continue; }
            if (cmd == "SetAlgoVlined") { pre_.algo2e.vlined = true; pre_.algo2e.lined = false; pre_.algo2e.noline = false; pre_.algo2e.noend = true; continue; }
            if (cmd == "SetAlgoNoEnd") { pre_.algo2e.noend = true; continue; }
            if (cmd == "SetAlgoNoLine") { pre_.algo2e.noline = true; pre_.algo2e.vlined = false; pre_.algo2e.lined = false; continue; }
            if (cmd == "LinesNumbered") { pre_.algo2e.linesnumbered = true; pre_.algo2e.lines_hidden = false; continue; }
            if (cmd == "LinesNotNumbered") { pre_.algo2e.linesnumbered = false; continue; }
            if (cmd == "LinesNumberedHidden") { pre_.algo2e.linesnumbered = true; pre_.algo2e.lines_hidden = true; continue; }

            // Local \SetKw* and \ResetInOut declarations inside the algorithm body
            if (cmd == "SetKwData" || cmd == "SetKwFunction" || cmd == "SetKwInput" || cmd == "SetKwInOut" ||
                cmd == "SetKw" || cmd == "SetKwProg" || cmd == "SetKwBlock" || cmd == "SetKwComment" ||
                cmd == "ResetInOut") {
                // Re-parse this single command using parse_preamble
                size_t end_p = p;
                std::string dummy;
                int n_args = (cmd == "ResetInOut") ? 1
                             : ((cmd == "SetKwProg") ? 4 : ((cmd == "SetKwBlock" || cmd == "SetKwComment") ? 3 : 2));
                for (int i = 0; i < n_args; ++i) read_group(body, end_p, '{', '}', dummy);
                parse_preamble(body.substr(save, end_p - save), pre_);
                p = end_p;
                continue;
            }

            // Input / Output / Data / Result lines (not numbered in algorithm2e).
            // Per algorithm2e.sty lines 2911-2914, built-in \KwIn, \KwOut, \KwData, \KwResult are \SetKwInput
            // (unaligned); only commands declared via \SetKwInOut align to \inoutsize.
            if (cmd == "KwIn" || cmd == "KwOut" || cmd == "KwData" || cmd == "KwResult" ||
                pre_.kw_input.count(cmd) || pre_.kw_inout.count(cmd)) {
                flush_stmt(false);
                std::string arg;
                read_group(body, p, '{', '}', arg);
                std::string lbl;
                bool is_io = false;
                if (auto it = pre_.kw_inout.find(cmd); it != pre_.kw_inout.end()) {
                    lbl = it->second;
                    is_io = true;
                } else if (auto it2 = pre_.kw_input.find(cmd); it2 != pre_.kw_input.end()) {
                    lbl = it2->second;
                } else if (cmd == "KwIn") {
                    lbl = "Input";
                } else if (cmd == "KwOut") {
                    lbl = "Output";
                } else if (cmd == "KwData") {
                    lbl = "Data";
                } else if (cmd == "KwResult") {
                    lbl = "Result";
                }
                AlgoLine ln;
                ln.indent = indent;
                ln.numbered = false;
                ln.is_inout = is_io;
                ln.is_input = !is_io;
                ln.font_scale = cur_scale_;
                ln.inout_label = lbl;
                if (is_io) ln.inout_snapshot = pre_.inout_labels;
                ln.text = arg;
                lines.push_back(std::move(ln));
                continue;
            }

            // Comments: \tcp, \tcc, and user \SetKwComment
            if (cmd == "tcp" || cmd == "tcc" || pre_.kw_comment.count(cmd)) {
                bool star = (p < body.size() && body[p] == '*');
                if (star) ++p;
                std::string opt, text;
                skip_ws(body, p);
                if (p < body.size() && body[p] == '[') read_group(body, p, '[', ']', opt);
                read_group(body, p, '{', '}', text);
                std::string formatted = format_algo2e_comment(pre_, cmd, text);
                if (star) {
                    if (opt == "h") {
                        // \tcp*[h] / \tcc*[h]: header/inline left side comment, no semicolon.
                        if (!cur.empty()) cur += " ";
                        cur += formatted;
                    } else if (opt == "f") {
                        // \tcp*[f] / \tcc*[f]: header/inline flush-right side comment, no semicolon.
                        if (!trim(cur).empty()) {
                            cur_comment = formatted;
                            flush_stmt(false);
                        } else if (!lines.empty() && lines.back().right_comment.empty()) {
                            lines.back().right_comment = formatted;
                        } else {
                            AlgoLine ln;
                            ln.indent = indent;
                            ln.numbered = false;
                            ln.font_scale = cur_scale_;
                            ln.right_comment = formatted;
                            lines.push_back(std::move(ln));
                        }
                    } else if (opt == "l") {
                        // \tcp*[l] / \tcc*[l]: emits \@endalgocfline (;) + left comment and ends the line.
                        if (!trim(cur).empty()) {
                            if (!pre_.algo2e.dont_print_semicolon) cur += "; ";
                            else cur += " ";
                            cur += formatted;
                            flush_stmt(false);
                        } else {
                            AlgoLine ln;
                            ln.indent = indent;
                            ln.numbered = false;
                            ln.font_scale = cur_scale_;
                            ln.text = (!pre_.algo2e.dont_print_semicolon ? "; " : "") + formatted;
                            lines.push_back(std::move(ln));
                        }
                    } else {
                        // \tcp*[r] / \tcc*[r] (or default \tcp*): emits \@endalgocfline (;) + flush-right comment
                        // and ends the line. When nothing precedes it on the line (e.g. start of an \Else body),
                        // algorithm2e.sty sets an unnumbered line with ";" and the right-aligned comment.
                        if (!trim(cur).empty()) {
                            cur_comment = formatted;
                            flush_stmt(true);
                        } else {
                            AlgoLine ln;
                            ln.indent = indent;
                            ln.numbered = false;
                            ln.font_scale = cur_scale_;
                            if (!pre_.algo2e.dont_print_semicolon) ln.text = ";";
                            ln.right_comment = formatted;
                            lines.push_back(std::move(ln));
                        }
                    }
                } else {
                    flush_stmt(false);
                    AlgoLine ln;
                    ln.indent = indent;
                    ln.numbered = false;
                    ln.font_scale = cur_scale_;
                    // For block comments with a closing delimiter (e.g. \tcc: /* ... */), algorithm2e puts the
                    // closing delimiter flush right on the line.
                    std::string st_tok = "// ", en_tok;
                    if (cmd == "tcc") {
                        st_tok = "/* ";
                        en_tok = "*/";
                    } else if (auto cit = pre_.kw_comment.find(cmd); cit != pre_.kw_comment.end()) {
                        st_tok = cit->second.start;
                        en_tok = trim(cit->second.end);
                    }
                    if (!en_tok.empty()) {
                        ln.text = "\\texttt{" + st_tok + text + "}";
                        ln.right_comment = "\\texttt{" + en_tok + "}";
                    } else {
                        ln.text = formatted;
                    }
                    lines.push_back(std::move(ln));
                }
                continue;
            }

            // Control-flow blocks: If / uIf / lIf / eIf / leIf / ElseIf / uElseIf / lElseIf / Else / uElse / lElse
            auto emit_inline_stmt = [&](std::string text, std::string side) {
                flush_stmt(false);
                // Strip trailing \; if present, then append ; per algorithm2e's \l... rules.
                while (text.size() >= 2 && text.substr(text.size() - 2) == "\\;") {
                    text = trim(text.substr(0, text.size() - 2));
                }
                if (!pre_.algo2e.dont_print_semicolon && !text.empty() && text.back() != ';') {
                    text += ";";
                }
                AlgoLine ln;
                ln.indent = indent;
                ln.numbered = true;
                ln.font_scale = cur_scale_;
                ln.text = std::move(text);
                ln.right_comment = std::move(side);
                lines.push_back(std::move(ln));
            };
            if (cmd == "If" || cmd == "uIf") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{if} \\emph{" + cond + "} \\textbf{then}", side, blk, "end if", cmd == "If");
                continue;
            }
            if (cmd == "lIf") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, stmt;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', stmt);
                emit_inline_stmt("\\textbf{if} \\emph{" + cond + "} \\textbf{then} " + trim(stmt), side);
                continue;
            }
            if (cmd == "eIf") {
                std::string side1 = parse_side_comment(body, p, pre_);
                std::string cond, then_blk, else_blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', then_blk);
                std::string side2 = parse_side_comment(body, p, pre_);
                read_group(body, p, '{', '}', else_blk);
                emit_block("\\textbf{if} \\emph{" + cond + "} \\textbf{then}", side1, then_blk, "", false);
                emit_block("\\textbf{else}", side2, else_blk, "end if", true);
                continue;
            }
            if (cmd == "leIf") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, then_stmt, else_stmt;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', then_stmt);
                read_group(body, p, '{', '}', else_stmt);
                emit_inline_stmt("\\textbf{if} \\emph{" + cond + "} \\textbf{then} " + trim(then_stmt) +
                                     " \\textbf{else} " + trim(else_stmt),
                                 side);
                continue;
            }
            if (cmd == "ElseIf" || cmd == "uElseIf") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{else if} \\emph{" + cond + "} \\textbf{then}", side, blk, "end if", cmd == "ElseIf");
                continue;
            }
            if (cmd == "lElseIf") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, stmt;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', stmt);
                emit_inline_stmt("\\textbf{else if} \\emph{" + cond + "} \\textbf{then} " + trim(stmt), side);
                continue;
            }
            if (cmd == "Else" || cmd == "uElse") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string blk;
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{else}", side, blk, "end if", cmd == "Else");
                continue;
            }
            if (cmd == "lElse") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string stmt;
                read_group(body, p, '{', '}', stmt);
                emit_inline_stmt("\\textbf{else} " + trim(stmt), side);
                continue;
            }

            // Loops: For, ForPar, ForEach, ForAll, While, single-line lFor/lForEach/lForAll/lWhile, Repeat
            if (cmd == "For" || cmd == "ForPar" || cmd == "ForEach" || cmd == "ForAll" || cmd == "While") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', blk);
                if (cmd == "ForPar") {
                    emit_block("\\textbf{for} \\emph{" + cond + "} \\textbf{do in parallel}", side, blk, "end forpar", true);
                } else {
                    std::string kw = (cmd == "For") ? "for" : (cmd == "ForEach" ? "foreach" : (cmd == "ForAll" ? "forall" : "while"));
                    emit_block("\\textbf{" + kw + "} \\emph{" + cond + "} \\textbf{do}", side, blk, "end " + kw, true);
                }
                continue;
            }
            if (cmd == "lFor" || cmd == "lForEach" || cmd == "lForAll" || cmd == "lWhile") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, stmt;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', stmt);
                std::string kw = (cmd == "lFor") ? "for" : (cmd == "lForEach" ? "foreach" : (cmd == "lForAll" ? "forall" : "while"));
                emit_inline_stmt("\\textbf{" + kw + "} \\emph{" + cond + "} \\textbf{do} " + trim(stmt), side);
                continue;
            }
            if (cmd == "Repeat") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', blk);
                flush_stmt(false);
                AlgoLine hdr;
                hdr.indent = indent;
                hdr.numbered = true;
                hdr.text = "\\textbf{repeat}";
                hdr.right_comment = side;
                lines.push_back(std::move(hdr));
                size_t body_first = lines.size();
                parse(blk, indent + 1, depth + 1);
                size_t body_last = lines.size();
                if (body_last > body_first && (pre_.algo2e.vlined || pre_.algo2e.lined)) {
                    vlines.push_back(VLineSpan{indent, body_first, body_last - 1, false});
                }
                AlgoLine unt;
                unt.indent = indent;
                unt.numbered = true;
                unt.text = "\\textbf{until} \\emph{" + cond + "}" + (pre_.algo2e.dont_print_semicolon ? "" : ";");
                lines.push_back(std::move(unt));
                continue;
            }

            // Switch / Case / uCase / Other / Begin
            if (cmd == "Switch") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string cond, blk;
                read_group(body, p, '{', '}', cond);
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{switch} \\emph{" + cond + "} \\textbf{do}", side, blk, "end switch", true);
                continue;
            }
            if (cmd == "Case" || cmd == "uCase") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string val, blk;
                read_group(body, p, '{', '}', val);
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{case} \\emph{" + val + "} \\textbf{do}", side, blk, "end case", cmd == "Case");
                continue;
            }
            if (cmd == "lCase") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string val, stmt;
                read_group(body, p, '{', '}', val);
                read_group(body, p, '{', '}', stmt);
                emit_inline_stmt("\\textbf{case} \\emph{" + val + "} \\textbf{do} " + trim(stmt), side);
                continue;
            }
            if (cmd == "Other" || cmd == "uOther") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string blk;
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{otherwise}", side, blk, "end case", cmd == "Other");
                continue;
            }
            if (cmd == "lOther") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string stmt;
                read_group(body, p, '{', '}', stmt);
                emit_inline_stmt("\\textbf{otherwise do} " + trim(stmt), side);
                continue;
            }
            if (cmd == "Begin") {
                std::string side = parse_side_comment(body, p, pre_);
                std::string blk;
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{begin}", side, blk, "end", true);
                continue;
            }

            // User-defined \SetKwProg and \SetKwBlock
            // algorithm2e.sty: \KwSty{#2} \ProgSty{##2}\KwSty{#3} where \ProgSty defaults to \ArgSty (\emph).
            if (auto it = pre_.kw_prog.find(cmd); it != pre_.kw_prog.end()) {
                std::string side = parse_side_comment(body, p, pre_);
                std::string hdr_arg, blk;
                read_group(body, p, '{', '}', hdr_arg);
                read_group(body, p, '{', '}', blk);
                std::string hdr = "\\textbf{" + it->second.name + "} \\emph{" + hdr_arg + "}";
                if (!it->second.before.empty()) {
                    bool punct = (it->second.before == ":" || it->second.before == ";");
                    hdr += (punct ? "" : " ") + std::string("\\textbf{") + it->second.before + "}";
                }
                emit_block(hdr, side, blk, it->second.after, true);
                continue;
            }
            if (auto it = pre_.kw_block.find(cmd); it != pre_.kw_block.end()) {
                std::string side = parse_side_comment(body, p, pre_);
                std::string blk;
                read_group(body, p, '{', '}', blk);
                emit_block("\\textbf{" + it->second.begin + "}", side, blk, it->second.end, !it->second.end.empty());
                continue;
            }

            // Anything else belongs to the current statement text.
            cur.append(body.substr(save, p - save));
        }

        flush_stmt(false);
    }

private:
    PreambleState pre_;
    float cur_scale_ = 1.0f;
};

// ============================================================================
// algpseudocode / algorithmicx and old algorithmic parser
// ============================================================================

std::string kw_rename(const PreambleState* pre, const std::string& key, const std::string& def_val) {
    if (pre) {
        if (auto it = pre->alg_renames.find(key); it != pre->alg_renames.end()) return it->second;
    }
    return def_val;
}

bool is_old_algorithmic(std::string_view body) {
    return body.find("\\STATE") != std::string_view::npos || body.find("\\IF") != std::string_view::npos ||
           body.find("\\FOR") != std::string_view::npos || body.find("\\WHILE") != std::string_view::npos ||
           body.find("\\REQUIRE") != std::string_view::npos || body.find("\\ENSURE") != std::string_view::npos;
}

// Extract trailing \Comment{...} or \COMMENT{...} from a statement line.
void extract_trailing_comment(std::string& text, std::string& right_comment, bool old_pkg) {
    const std::string tag = old_pkg ? "\\COMMENT" : "\\Comment";
    size_t pos = text.find(tag);
    if (pos == std::string::npos) return;
    size_t p = pos + tag.size();
    std::string cmt;
    if (read_group(text, p, '{', '}', cmt)) {
        if (old_pkg) {
            // algorithmic.sty defines \algorithmiccomment[1]{\{#1\}} inline (no \hfill).
            text.replace(pos, p - pos, "\\{" + cmt + "\\}");
        } else {
            text.erase(pos, p - pos);
            text = trim(text);
            right_comment = "$\\triangleright$ " + cmt;
        }
    }
}

void parse_algorithmic_body(std::string_view body, const PreambleState* pre, bool old_pkg, bool noend,
                            std::vector<AlgoLine>& lines) {
    int indent = 0;
    size_t p = 0;

    auto read_until_next_stmt = [&]() -> std::string {
        size_t start = p;
        int brace = 0;
        while (p < body.size()) {
            if (body[p] == '%') {
                while (p < body.size() && body[p] != '\n') ++p;
                continue;
            }
            if (body[p] == '{') { ++brace; ++p; continue; }
            if (body[p] == '}') { if (brace > 0) --brace; ++p; continue; }
            if (brace == 0 && body[p] == '\\') {
                size_t look = p;
                std::string c = read_cmd(body, look);
                if (c == "State" || c == "Statex" || c == "If" || c == "ElsIf" || c == "Else" || c == "EndIf" ||
                    c == "For" || c == "ForAll" || c == "EndFor" || c == "While" || c == "EndWhile" ||
                    c == "Repeat" || c == "Until" || c == "Loop" || c == "EndLoop" ||
                    c == "Function" || c == "EndFunction" || c == "Procedure" || c == "EndProcedure" ||
                    c == "Require" || c == "Ensure" ||
                    c == "STATE" || c == "IF" || c == "ELSIF" || c == "ELSE" || c == "ENDIF" ||
                    c == "FOR" || c == "FORALL" || c == "ENDFOR" || c == "WHILE" || c == "ENDWHILE" ||
                    c == "REPEAT" || c == "UNTIL" || c == "LOOP" || c == "ENDLOOP" ||
                    c == "REQUIRE" || c == "ENSURE") {
                    break;
                }
                p = look;
                continue;
            }
            ++p;
        }
        return trim(body.substr(start, p - start));
    };

    auto push_line = [&](int ind, bool numbered, std::string text, std::string cmt = {}) {
        if (lines.size() >= kMaxLines) return;
        extract_trailing_comment(text, cmt, old_pkg);
        AlgoLine ln;
        ln.indent = std::max(0, ind);
        ln.numbered = numbered;
        ln.text = std::move(text);
        ln.right_comment = std::move(cmt);
        lines.push_back(std::move(ln));
    };

    const std::string kw_if = kw_rename(pre, "algorithmicif", "\\textbf{if}");
    const std::string kw_then = kw_rename(pre, "algorithmicthen", "\\textbf{then}");
    const std::string kw_else = kw_rename(pre, "algorithmicelse", "\\textbf{else}");
    const std::string kw_end = kw_rename(pre, "algorithmicend", "\\textbf{end}");
    const std::string kw_for = kw_rename(pre, "algorithmicfor", "\\textbf{for}");
    const std::string kw_forall = kw_rename(pre, "algorithmicforall", "\\textbf{for all}");
    const std::string kw_do = kw_rename(pre, "algorithmicdo", "\\textbf{do}");
    const std::string kw_while = kw_rename(pre, "algorithmicwhile", "\\textbf{while}");
    const std::string kw_repeat = kw_rename(pre, "algorithmicrepeat", "\\textbf{repeat}");
    const std::string kw_until = kw_rename(pre, "algorithmicuntil", "\\textbf{until}");
    const std::string kw_loop = kw_rename(pre, "algorithmicloop", "\\textbf{loop}");
    const std::string kw_func = kw_rename(pre, "algorithmicfunction", "\\textbf{function}");
    const std::string kw_proc = kw_rename(pre, "algorithmicprocedure", "\\textbf{procedure}");
    const std::string kw_req = kw_rename(pre, "algorithmicrequire", "\\textbf{Require:}");
    const std::string kw_ens = kw_rename(pre, "algorithmicensure", "\\textbf{Ensure:}");

    while (p < body.size() && lines.size() < kMaxLines) {
        skip_ws(body, p);
        if (p >= body.size()) break;
        if (body[p] != '\\') {
            std::string rest = read_until_next_stmt();
            if (!rest.empty()) push_line(indent, true, std::move(rest));
            continue;
        }
        std::string cmd = read_cmd(body, p);

        auto opt_comment = [&]() -> std::string {
            std::string cmt;
            skip_ws(body, p);
            if (p < body.size() && body[p] == '[') {
                read_group(body, p, '[', ']', cmt);
                if (!cmt.empty()) return old_pkg ? ("\\{" + cmt + "\\}") : ("$\\triangleright$ " + cmt);
            }
            return {};
        };

        if (cmd == "State" || cmd == "STATE") {
            std::string cmt = opt_comment();
            std::string rest = read_until_next_stmt();
            push_line(indent, true, std::move(rest), std::move(cmt));
        } else if (cmd == "Statex") {
            std::string rest = read_until_next_stmt();
            push_line(indent, false, std::move(rest));
        } else if (cmd == "Require" || cmd == "REQUIRE") {
            std::string rest = read_until_next_stmt();
            push_line(0, false, kw_req + " " + rest);
            lines.back().flush_left = true;
        } else if (cmd == "Ensure" || cmd == "ENSURE") {
            std::string rest = read_until_next_stmt();
            push_line(0, false, kw_ens + " " + rest);
            lines.back().flush_left = true;
        } else if (cmd == "If" || cmd == "IF") {
            std::string cmt = opt_comment();
            std::string cond;
            read_group(body, p, '{', '}', cond);
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_if + " " + cond + " " + kw_then + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "ElsIf" || cmd == "ELSIF") {
            if (indent > 0) --indent;
            std::string cmt = opt_comment();
            std::string cond;
            read_group(body, p, '{', '}', cond);
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_else + " " + kw_if + " " + cond + " " + kw_then + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "Else" || cmd == "ELSE") {
            if (indent > 0) --indent;
            std::string cmt = opt_comment();
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_else + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "EndIf" || cmd == "ENDIF") {
            if (indent > 0) --indent;
            if (!noend) push_line(indent, true, kw_end + " " + kw_if);
        } else if (cmd == "For" || cmd == "FOR") {
            std::string cmt = opt_comment();
            std::string cond;
            read_group(body, p, '{', '}', cond);
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_for + " " + cond + " " + kw_do + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "ForAll" || cmd == "FORALL") {
            std::string cmt = opt_comment();
            std::string cond;
            read_group(body, p, '{', '}', cond);
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_forall + " " + cond + " " + kw_do + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "EndFor" || cmd == "ENDFOR") {
            if (indent > 0) --indent;
            if (!noend) push_line(indent, true, kw_end + " " + kw_for);
        } else if (cmd == "While" || cmd == "WHILE") {
            std::string cmt = opt_comment();
            std::string cond;
            read_group(body, p, '{', '}', cond);
            std::string tail = read_until_next_stmt();
            push_line(indent, true, kw_while + " " + cond + " " + kw_do + (tail.empty() ? "" : " " + tail), cmt);
            ++indent;
        } else if (cmd == "EndWhile" || cmd == "ENDWHILE") {
            if (indent > 0) --indent;
            if (!noend) push_line(indent, true, kw_end + " " + kw_while);
        } else if (cmd == "Loop" || cmd == "LOOP") {
            std::string cmt = opt_comment();
            push_line(indent, true, kw_loop, cmt);
            ++indent;
        } else if (cmd == "EndLoop" || cmd == "ENDLOOP") {
            if (indent > 0) --indent;
            if (!noend) push_line(indent, true, kw_end + " " + kw_loop);
        } else if (cmd == "Repeat" || cmd == "REPEAT") {
            std::string cmt = opt_comment();
            push_line(indent, true, kw_repeat, cmt);
            ++indent;
        } else if (cmd == "Until" || cmd == "UNTIL") {
            if (indent > 0) --indent;
            std::string cond;
            read_group(body, p, '{', '}', cond);
            push_line(indent, true, kw_until + " " + cond);
        } else if (cmd == "Function" || cmd == "Procedure") {
            std::string name, args;
            read_group(body, p, '{', '}', name);
            read_group(body, p, '{', '}', args);
            std::string kw = (cmd == "Function") ? kw_func : kw_proc;
            std::string sig = kw + " \\textsc{" + name + "}";
            if (!args.empty()) sig += "(" + args + ")";
            push_line(indent, true, sig);
            ++indent;
        } else if (cmd == "EndFunction" || cmd == "EndProcedure") {
            if (indent > 0) --indent;
            if (!noend) push_line(indent, true, kw_end + " " + (cmd == "EndFunction" ? kw_func : kw_proc));
        } else {
            std::string rest = read_until_next_stmt();
            if (!rest.empty()) push_line(indent, true, "\\" + cmd + " " + rest);
        }
    }
}

// ============================================================================
// Common visual layout for parsed algorithm lines
// ============================================================================

struct LayoutConfig {
    float indent_step_em = 1.54f;  // algorithm2e: 0.5 + 1.0 + 0.04; algpseudocode: 1.5; old algorithmic: 1.0
    float vline_offset_em = 0.5f;  // algorithm2e \skiprule
    float vline_tick_em = 0.5f;    // algorithm2e \Hlne width
    bool show_numbers = false;
    bool numbers_hidden = false;
    int number_every = 1;          // 1 for algorithm2e / [1], n for [n]
    bool number_bold = true;       // algorithm2e uses bold; algpseudocode uses regular footnotesize with ':'
    bool number_colon = false;
    float number_scale = 0.7f;
    bool ruled = true;
    bool float_ruled_style = false;  // true for algorithm.sty (0.8pt top, 0.4pt mid/bot, no colon after number)
    std::string title_prefix = "Algorithm";
    std::string caption;
    std::string label;
};

texmath::MBox layout_algorithm_lines(const std::vector<AlgoLine>& lines_in, const std::vector<VLineSpan>& vlines,
                                     const LayoutConfig& cfg, const PreambleState& pre, const AlgoContext& ctx) {
    const texmath::MacroTable* macros = &pre.macros;
    TextReadOptions tro;
    tro.preamble = &pre;
    tro.labels = ctx.labels;
    tro.allow_algo_keywords = true;

    // Assign line numbers and record \nllabel{x} -> line number in session labels before rendering.
    std::vector<AlgoLine> lines = lines_in;
    int cur_num = 0;
    for (auto& ln : lines) {
        if (ln.numbered) {
            ++cur_num;
            if (cfg.show_numbers && (!cfg.numbers_hidden || ln.force_number)) {
                if (cfg.number_every > 0 && (cur_num % cfg.number_every == 0)) {
                    ln.line_number = cur_num;
                }
            }
            if (ctx.labels && !ln.line_labels.empty()) {
                for (const auto& k : ln.line_labels) {
                    // Do not overwrite an .aux label if one is present.
                    if (ctx.preamble && ctx.preamble->aux_labels.count(k)) continue;
                    (*ctx.labels)[k] = std::to_string(cur_num);
                }
            }
        }
    }

    // Compute \inoutsize for a \SetKwInOut line from all \SetKwInOut labels declared up to that point
    // (preamble + earlier session requests + earlier body declarations), matching algorithm2e.sty lines 1939-1954.
    auto measure_inout_size = [&](const std::vector<std::string>& labels) -> float {
        float w = 0.0f;
        for (const auto& lbl : labels) {
            auto sp = read_text("\\textbf{" + lbl + ":}", tro);
            auto b = layout_inline(ctx.lay, sp, macros, ctx.active_text_fonts());
            w = std::max(w, b.w);
        }
        return w;
    };

    // Match algorithm2e.sty indents: \algomargin = \parindent (1.0em IEEEtran, 1.5em article),
    // \SetInd{0.5em}{1em} -> indent step 1.54em, vertical rule at +0.5em of parent's left edge.
    const bool is_ieee = (ctx.preamble && ctx.preamble->layout.use_times_text &&
                          ctx.preamble->layout.caption.table_name == "TABLE");
    float body_scale = 1.0f;
    for (const auto& ln : lines) {
        if (!ln.is_blank) { body_scale = ln.font_scale; break; }
    }
    const float base_algomargin = (is_ieee ? 1.25f : 1.5f) * body_scale;
    const float nl_gap = 0.60f * body_scale;
    float max_num_w = 0.0f;
    if (cfg.show_numbers && cur_num > 0) {
        TextReadOptions nopts;
        nopts.initial_format.bold = cfg.number_bold;
        nopts.initial_format.scale = cfg.number_scale * body_scale;
        auto nsp = read_text(std::to_string(cur_num) + (cfg.number_colon ? ":" : ""), nopts);
        max_num_w = layout_inline(ctx.lay, nsp, nullptr, ctx.active_text_fonts()).w;
    }
    const float gutter_w = cfg.show_numbers ? std::max(base_algomargin, max_num_w + nl_gap) : 0.0f;
    // algorithm2e body has \algomargin on both left and right (\tcc "*/" and \tcp*[r] sit inside right margin).
    const float right_margin = cfg.float_ruled_style ? 0.0f : base_algomargin;
    const float indent_step = cfg.indent_step_em * body_scale;
    const float vline_offset = cfg.vline_offset_em * body_scale;
    const float vline_tick = cfg.vline_tick_em * body_scale;
    const float skiphlne = 0.35f * body_scale;  // algorithm2e.sty line 1793: \skiphlne = .8ex (~0.35em)

    // Class \baselineskip at each font size, in em of the base font (size10/11/12.clo; IEEEtran.cls lines 650-660).
    const float base_pt = ctx.preamble ? ctx.preamble->layout.base_font_pt : 10.0f;
    auto baselineskip_em = [&](float sc) -> float {
        if (is_ieee) {
            if (sc <= 0.55f) return 0.60f;
            if (sc <= 0.75f) return 0.80f;
            if (sc <= 0.85f) return 0.90f;
            if (sc <= 0.95f) return 1.00f;
            return 1.20f * sc;
        }
        // \baselineskip in pt for tiny, scriptsize, footnotesize, small, normalsize of the class base size.
        float pt[5] = {6.0f, 8.0f, 9.5f, 11.0f, 12.0f};  // 10pt
        if (base_pt > 11.5f) {
            const float t12[5] = {7.0f, 9.5f, 12.0f, 13.6f, 14.5f};
            std::copy(t12, t12 + 5, pt);
        } else if (base_pt > 10.5f) {
            const float t11[5] = {7.0f, 9.5f, 11.0f, 12.0f, 13.6f};
            std::copy(t11, t11 + 5, pt);
        }
        if (sc <= 0.55f) return pt[0] / base_pt;
        if (sc <= 0.75f) return pt[1] / base_pt;
        if (sc <= 0.85f) return pt[2] / base_pt;
        if (sc <= 0.95f) return pt[3] / base_pt;
        return pt[4] / base_pt * sc;
    };

    // Measure and lay out each line's main box and optional right comment box.
    struct RenderedLine {
        texmath::MBox main;
        texmath::MBox comment;
        texmath::MBox num_box;
        float x_main = 0.0f;
        float last_base = 0.0f;   // last wrapped line's baseline relative to the first
        float last_depth = -1.0f; // its depth; < 0: use the whole box depth
        float y_top = 0.0f;
        float y_base = 0.0f;
        float y_bot = 0.0f;
        bool is_blank = false;
    };

    std::vector<RenderedLine> rlines(lines.size());
    float max_content_w = 0.0f;

    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& ln = lines[i];
        auto& rl = rlines[i];
        rl.is_blank = ln.is_blank;
        if (ln.is_blank) continue;

        TextReadOptions ltro = tro;
        ltro.initial_format.scale = ln.font_scale;
        float ind_x = (ln.flush_left ? 0.0f : gutter_w) + static_cast<float>(ln.indent) * indent_step;
        rl.x_main = ind_x;
        float pitch_ratio = baselineskip_em(ln.font_scale) / std::max(0.1f, ln.font_scale);

        if (ln.line_number > 0) {
            std::string ns = std::to_string(ln.line_number) + (cfg.number_colon ? ":" : "");
            TextReadOptions nopts;
            nopts.initial_format.bold = cfg.number_bold;
            nopts.initial_format.scale = cfg.number_scale * ln.font_scale;
            auto nsp = read_text(ns, nopts);
            rl.num_box = layout_inline(ctx.lay, nsp, nullptr, ctx.active_text_fonts());
        }

        if (!ln.right_comment.empty()) {
            auto csp = read_text(ln.right_comment, ltro);
            rl.comment = layout_inline(ctx.lay, csp, macros, ctx.active_text_fonts());
        }

        float avail_w = std::max(6.0f, ctx.text_width_em - right_margin - ind_x);
        if (ln.is_inout) {
            // algorithm2e.sty: \parbox[t]{\inoutsize}{\KwSty{#2\hfill:}}~#1 with hanging indent under value column.
            float inout_w = measure_inout_size(ln.inout_snapshot) * ln.font_scale;
            auto lsp = read_text("\\textbf{" + ln.inout_label + "}", ltro);
            auto lbox = layout_inline(ctx.lay, lsp, macros, ctx.active_text_fonts());
            auto csp = read_text("\\textbf{:}", ltro);
            auto cbox = layout_inline(ctx.lay, csp, macros, ctx.active_text_fonts());
            inout_w = std::max(inout_w, lbox.w + cbox.w);
            float colon_x = inout_w - cbox.w;
            float val_x = inout_w + 0.30f * ln.font_scale;
            auto vsp = read_text(ln.text, ltro);
            WrappedLastLine wl;
            auto vbox = layout_wrapped(ctx.lay, vsp, std::max(6.0f, avail_w - val_x), 0.0f, 'l', macros, pitch_ratio,
                                       ctx.active_text_fonts(), &wl);
            rl.last_base = wl.baseline;
            rl.last_depth = wl.depth;
            rl.main.place(lbox, 0.0f, 0.0f);
            rl.main.place(cbox, colon_x, 0.0f);
            rl.main.place(vbox, val_x, 0.0f);
            rl.main.w = val_x + vbox.w;
        } else if (ln.is_input) {
            // algorithm2e.sty \SetKwInput: \KwSty{#2:} followed by space and hanging-indented value.
            auto lsp = read_text("\\textbf{" + ln.inout_label + ":}", ltro);
            auto lbox = layout_inline(ctx.lay, lsp, macros, ctx.active_text_fonts());
            float val_x = lbox.w + 0.30f * ln.font_scale;
            auto vsp = read_text(ln.text, ltro);
            WrappedLastLine wl;
            auto vbox = layout_wrapped(ctx.lay, vsp, std::max(6.0f, avail_w - val_x), 0.0f, 'l', macros, pitch_ratio,
                                       ctx.active_text_fonts(), &wl);
            rl.last_base = wl.baseline;
            rl.last_depth = wl.depth;
            rl.main.place(lbox, 0.0f, 0.0f);
            rl.main.place(vbox, val_x, 0.0f);
            rl.main.w = val_x + vbox.w;
        } else {
            auto msp = read_text(ln.text, ltro);
            WrappedLastLine wl;
            rl.main = layout_wrapped(ctx.lay, msp, avail_w, 1.5f * ln.font_scale, 'l', macros, pitch_ratio,
                                     ctx.active_text_fonts(), &wl);
            rl.last_base = wl.baseline;
            rl.last_depth = wl.depth;
        }

        float line_w = ind_x + rl.main.w;
        if (!rl.comment.items.empty()) line_w += 1.5f + rl.comment.w;
        max_content_w = std::max(max_content_w, line_w);
    }

    // Prepare caption box if present.
    texmath::MBox cap_box;
    bool has_caption = !cfg.caption.empty();
    if (has_caption) {
        std::string num_str;
        bool from_aux = false;
        if (!cfg.label.empty() && ctx.preamble) {
            if (auto it = ctx.preamble->aux_labels.find(cfg.label); it != ctx.preamble->aux_labels.end()) {
                num_str = clean_aux_number(it->second.num);
                from_aux = !num_str.empty();
            }
        }
        if (!from_aux) {
            int num = 1;
            if (ctx.algo_counter) num = ++(*ctx.algo_counter);
            num_str = std::to_string(num);
        }
        if (!cfg.label.empty() && ctx.labels) (*ctx.labels)[cfg.label] = num_str;

        std::string cap_src;
        if (cfg.float_ruled_style) {
            // float.sty \floatc@ruled: {\bfseries Algorithm n} caption (no colon)
            cap_src = "\\textbf{" + cfg.title_prefix + " " + num_str + "} " + cfg.caption;
        } else {
            // algorithm2e ruled: \textbf{Algorithm n:} caption
            cap_src = "\\textbf{" + cfg.title_prefix + " " + num_str + ":} " + cfg.caption;
        }
        auto csp = read_text(cap_src, tro);
        const float cap_indent = cfg.float_ruled_style ? 0.0f : 0.5f * base_algomargin;  // \SetAlCapHSkip{.5\algomargin}
        cap_box = layout_wrapped(ctx.lay, csp, std::max(6.0f, ctx.text_width_em - cap_indent), 0.0f, 'l', macros, 1.20f,
                                 ctx.active_text_fonts());
        max_content_w = std::max(max_content_w, cap_indent + cap_box.w);
    }

    // In LaTeX, a ruled/boxed/plain algorithm float spans the full \hsize (\columnwidth or \textwidth).
    const float total_w = std::max(ctx.text_width_em, max_content_w);
    const float cap_x = cfg.float_ruled_style ? 0.0f : 0.5f * base_algomargin;
    const float top_rule_w = 0.08f;  // 0.8pt
    const float mid_rule_w = cfg.float_ruled_style ? 0.04f : 0.08f;
    const float bot_rule_w = cfg.float_ruled_style ? 0.04f : 0.08f;
    const float rule_gap = 0.16f;    // \interspacetitleruled = 2pt (visually tight to strut)

    texmath::MBox out;
    float y = 0.0f;

    // Top rule + caption (ruled mode)
    if (cfg.ruled) {
        out.items.push_back(texmath::RuleItem{0.0f, y - top_rule_w, total_w, top_rule_w});
        y -= top_rule_w + rule_gap;
        if (has_caption) {
            float cy = y - cap_box.h;
            out.place(cap_box, cap_x, cy);
            y = cy - cap_box.d - rule_gap;
            out.items.push_back(texmath::RuleItem{0.0f, y - mid_rule_w, total_w, mid_rule_w});
            y -= mid_rule_w + (cfg.float_ruled_style ? 0.0f : 0.16f * body_scale);  // float.sty: strut hangs right under the rule
        }
    }

    // Group vlined closing ticks by last_line (innermost indent first) so nested ticks stagger by \skiphlne.
    std::vector<std::vector<size_t>> ticks_at_line(rlines.size());
    std::vector<float> vline_y_bot(vlines.size(), 0.0f);
    for (size_t vi = 0; vi < vlines.size(); ++vi) {
        if (vlines[vi].tick && vlines[vi].last_line < rlines.size()) {
            ticks_at_line[vlines[vi].last_line].push_back(vi);
        }
    }
    for (auto& vec : ticks_at_line) {
        std::sort(vec.begin(), vec.end(), [&](size_t a, size_t b) {
            return vlines[a].indent > vlines[b].indent;
        });
    }

    // Body lines using TeX's exact \baselineskip + \lineskip rule (\lineskiplimit = 0pt, \lineskip = 1pt = 0.10em).
    bool has_prev_base = false;
    float prev_y_base = 0.0f;
    float prev_d = 0.0f;
    for (size_t i = 0; i < rlines.size(); ++i) {
        auto& rl = rlines[i];
        if (rl.is_blank) {
            rl.y_top = y;
            y -= 0.5f * baselineskip_em(lines[i].font_scale);
            rl.y_bot = y;
            has_prev_base = false;
            prev_d = 0.0f;
            continue;
        }
        const float bskip = baselineskip_em(lines[i].font_scale);
        float lh = rl.main.h;
        float ld = rl.main.d;
        if (!rl.comment.items.empty()) {
            lh = std::max(lh, rl.comment.h);
            ld = std::max(ld, rl.comment.d);
        }
        // Every line carries a \strut (0.7 / 0.3 \baselineskip: algorithm2e ends each line with \strut\par), so
        // the line box is at least that tall/deep even when its glyphs are smaller.
        lh = std::max(lh, 0.70f * bskip);
        ld = std::max(ld, 0.30f * bskip);
        rl.y_top = y;
        if (!has_prev_base) {
            rl.y_base = y - std::max(0.70f * bskip, lh);
        } else {
            // TeX interline glue: exact \baselineskip unless prev_depth + height > \baselineskip.
            if (prev_d + lh <= bskip) {
                rl.y_base = prev_y_base - bskip;
            } else {
                rl.y_base = prev_y_base - prev_d - 0.10f - lh;
            }
        }
        rl.y_bot = std::min(rl.y_base - 0.30f * bskip, rl.y_base - ld);
        has_prev_base = true;
        // The next line follows the item's LAST line (each wrapped line is its own hbox in TeX).
        prev_y_base = rl.y_base + rl.last_base;
        prev_d = rl.last_depth >= 0.0f ? std::max(rl.last_depth, 0.30f * bskip) : ld;
        if (!rl.comment.items.empty()) prev_d = std::max(prev_d, rl.comment.d);

        if (!rl.num_box.items.empty()) {
            float nx = gutter_w - 0.60f * lines[i].font_scale - rl.num_box.w;
            out.place(rl.num_box, std::max(0.0f, nx), rl.y_base);
        }
        out.place(rl.main, rl.x_main, rl.y_base);
        if (!rl.comment.items.empty()) {
            float cx = total_w - right_margin - rl.comment.w;
            float min_cx = rl.x_main + rl.main.w + 0.8f;
            if (cx < min_cx) cx = min_cx;
            out.place(rl.comment, cx, rl.y_base);
        }
        y = rl.y_bot;

        // Stagger closing vlined ticks (\Hlne + \vskip\skiphlne per closing block, innermost first).
        if (!ticks_at_line[i].empty()) {
            for (size_t vi : ticks_at_line[i]) {
                vline_y_bot[vi] = y;
                y -= skiphlne;
            }
            rl.y_bot = y;
            has_prev_base = false;
            prev_d = 0.0f;
        }
    }

    // Draw algorithm2e vlined / lined vertical bars and ticks.
    for (size_t vi = 0; vi < vlines.size(); ++vi) {
        const auto& vl = vlines[vi];
        if (vl.first_line >= rlines.size() || vl.last_line >= rlines.size()) continue;
        float vx = gutter_w + static_cast<float>(vl.indent) * indent_step + vline_offset;
        float vy_top = rlines[vl.first_line].y_top + 0.04f;
        float vy_bot = vl.tick ? vline_y_bot[vi] : rlines[vl.last_line].y_bot;
        // For non-tick blocks (e.g. Repeat/Until), extend bar down to just above the closing line.
        if (!vl.tick && vl.last_line + 1 < rlines.size()) {
            vy_bot = std::min(vy_bot, rlines[vl.last_line + 1].y_top);
        }
        if (vy_top > vy_bot) {
            out.items.push_back(texmath::RuleItem{vx, vy_bot, 0.04f, vy_top - vy_bot});
            if (vl.tick) {
                out.items.push_back(texmath::RuleItem{vx, vy_bot, vline_tick, 0.04f});
            }
        }
    }

    // Bottom rule (ruled mode) or caption below (plain mode)
    if (cfg.ruled) {
        if (!cfg.float_ruled_style) y -= 0.16f;  // float.sty: the last line's strut depth ends right at the rule
        out.items.push_back(texmath::RuleItem{0.0f, y - bot_rule_w, total_w, bot_rule_w});
        y -= bot_rule_w;
    } else if (has_caption) {
        y -= 0.5f;
        float cy = y - cap_box.h;
        out.place(cap_box, 0.0f, cy);
        y = cy - cap_box.d;
    }

    // Shift up so baseline is at bottom (h = total_h, d = 0).
    texmath::MBox final_box;
    final_box.place(out, 0.0f, -y);
    final_box.w = total_w;
    final_box.h = -y;
    final_box.d = 0.0f;
    return final_box;
}

}  // namespace

texmath::MBox render_algorithm(std::string_view src, const AlgoContext& ctx) {
    PreambleState pre = ctx.preamble ? *ctx.preamble : PreambleState{};

    // Find outer environment
    size_t p = 0;
    std::string outer_env;
    std::string_view outer_body = src;
    while (p < src.size()) {
        skip_ws(src, p);
        if (p >= src.size()) break;
        if (src[p] == '\\') {
            std::string cmd = read_cmd(src, p);
            if (cmd == "begin") {
                if (read_group(src, p, '{', '}', outer_env)) {
                    outer_env = trim(outer_env);
                    size_t body_start = p;
                    size_t body_end = find_matching_end(src, body_start, outer_env);
                    outer_body = src.substr(body_start, body_end - body_start);
                    // Skip optional placement [H] / [htbp]
                    size_t q = 0;
                    skip_ws(outer_body, q);
                    std::string dummy;
                    if (q < outer_body.size() && outer_body[q] == '[' && outer_env != "algorithmic") {
                        read_group(outer_body, q, '[', ']', dummy);
                        outer_body = outer_body.substr(q);
                    }
                    break;
                }
            }
        } else {
            ++p;
        }
    }

    // Detect if this is an algorithmic / algpseudocode block (either directly or inside an algorithm float).
    size_t algic_pos = outer_body.find("\\begin{algorithmic}");
    if (outer_env == "algorithmic" || algic_pos != std::string_view::npos) {
        LayoutConfig cfg;
        std::string_view algic_body = outer_body;
        bool has_float = (outer_env == "algorithm" || outer_env == "algorithm*");
        cfg.ruled = has_float;
        cfg.float_ruled_style = has_float;
        cfg.number_bold = false;
        cfg.number_colon = true;
        cfg.number_scale = 0.8f;

        if (has_float) {
            // Extract \caption and \label from the algorithm float outside algorithmic.
            size_t scan = 0;
            while (scan < outer_body.size()) {
                skip_ws(outer_body, scan);
                if (scan >= outer_body.size()) break;
                if (outer_body[scan] == '\\') {
                    std::string cmd = read_cmd(outer_body, scan);
                    if (cmd == "caption") {
                        std::string opt, cap;
                        skip_ws(outer_body, scan);
                        if (scan < outer_body.size() && outer_body[scan] == '[') read_group(outer_body, scan, '[', ']', opt);
                        read_group(outer_body, scan, '{', '}', cap);
                        cfg.caption = cap;
                    } else if (cmd == "label") {
                        std::string lbl;
                        read_group(outer_body, scan, '{', '}', lbl);
                        cfg.label = trim(lbl);
                    } else if (cmd == "begin") {
                        std::string env;
                        if (read_group(outer_body, scan, '{', '}', env) && trim(env) == "algorithmic") {
                            size_t bs = scan;
                            size_t be = find_matching_end(outer_body, bs, "algorithmic");
                            algic_body = outer_body.substr(bs, be - bs);
                            scan = std::min(outer_body.size(), be + 17);
                        }
                    }
                } else {
                    ++scan;
                }
            }
        }

        // Parse optional [n] line-numbering interval on \begin{algorithmic}[n]
        size_t q = 0;
        skip_ws(algic_body, q);
        if (q < algic_body.size() && algic_body[q] == '[') {
            std::string n_str;
            read_group(algic_body, q, '[', ']', n_str);
            int n = std::atoi(n_str.c_str());
            if (n > 0) {
                cfg.show_numbers = true;
                cfg.number_every = n;
            }
            algic_body = algic_body.substr(q);
        }

        bool old_pkg = is_old_algorithmic(algic_body);
        cfg.indent_step_em = old_pkg ? 1.0f : 1.5f;  // algorithmic.sty = 1em, algorithmicx.sty = 1.5em

        std::vector<AlgoLine> lines;
        parse_algorithmic_body(algic_body, &pre, old_pkg, pre.algpseudo.noend, lines);
        return layout_algorithm_lines(lines, {}, cfg, pre, ctx);
    }

    // Otherwise: algorithm2e
    Algo2eParser parser(pre);
    parser.parse(outer_body, 0, 0);

    // Propagate any \SetKwInOut / \ResetInOut updates made in the algorithm body back to session preamble state
    // so subsequent algorithms in a --math-preview session see the grown \inoutsize (matching algorithm2e.sty).
    if (ctx.preamble) {
        ctx.preamble->kw_inout = parser.preamble().kw_inout;
        ctx.preamble->inout_labels = parser.preamble().inout_labels;
    }

    LayoutConfig cfg;
    cfg.indent_step_em = 1.54f;  // algorithm2e \SetInd{0.5em}{1em} + 0.04em rule
    cfg.vline_offset_em = 0.5f;
    cfg.vline_tick_em = 0.5f;
    cfg.show_numbers = parser.opts().linesnumbered;
    cfg.numbers_hidden = parser.opts().lines_hidden;
    cfg.number_every = 1;
    cfg.number_bold = true;
    cfg.number_colon = false;
    cfg.number_scale = 0.7f;
    cfg.ruled = parser.opts().ruled;
    cfg.float_ruled_style = false;
    if (outer_env == "procedure") cfg.title_prefix = "Procedure";
    else if (outer_env == "function") cfg.title_prefix = "Function";
    else cfg.title_prefix = "Algorithm";
    cfg.caption = parser.caption;
    cfg.label = parser.label;

    return layout_algorithm_lines(parser.lines, parser.vlines, cfg, parser.preamble(), ctx);
}

}  // namespace latex
