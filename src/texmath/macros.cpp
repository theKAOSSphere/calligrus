// User macro expansion before the math parser. Macro tables may outlive a formula.
#include "parse.h"
#include "utf.h"

namespace texmath {
namespace {
constexpr size_t kMaxExpansionDepth = 64;
constexpr size_t kMaxExpandedSize = 1000000;

class Expander {
public:
    explicit Expander(MacroTable& macros) : macros_(macros) {}

    std::u32string expand(const std::u32string& input, size_t depth = 0) {
        if (depth > kMaxExpansionDepth) throw ParseError("macro expansion depth exceeded");
        std::u32string out;
        size_t pos = 0;
        while (pos < input.size()) {
            if (input[pos] != U'\\') {
                append(out, input.substr(pos++, 1));
                continue;
            }
            const std::u32string name = command(input, pos);
            if (name == U"newcommand" || name == U"renewcommand" || name == U"providecommand") {
                define_command(input, pos, name == U"providecommand");
            } else if (name == U"def") {
                define_tex(input, pos);
            } else if (name == U"let") {
                define_let(input, pos);
            } else if (name == U"DeclareMathOperator" && operator_declaration(input, pos)) {
                define_operator(input, pos);
            } else if (auto it = macros_.find(name); it != macros_.end()) {
                const Macro macro = it->second; // expansion may redefine the same macro
                if (macro.raw) {
                    std::u32string expanded = macro.body;
                    if (!expanded.empty() && pos < input.size() && is_ascii_alpha(input[pos])) {
                        size_t end = expanded.size();
                        while (end && is_ascii_alpha(expanded[end - 1])) --end;
                        if (end && expanded[end - 1] == U'\\') expanded += U' ';
                    }
                    append(out, expanded);
                    continue;
                }
                if (macro.arguments > 9 || (macro.default_argument && macro.arguments == 0))
                    throw ParseError("invalid macro argument count");
                std::vector<std::u32string> args;
                if (macro.default_argument) {
                    whitespace(input, pos);
                    args.push_back(pos < input.size() && input[pos] == U'['
                                       ? group(input, pos, U'[', U']') : *macro.default_argument);
                }
                while (args.size() < macro.arguments) args.push_back(argument(input, pos));
                std::u32string body;
                for (size_t i = 0; i < macro.body.size(); ++i) {
                    if (macro.body[i] == U'#' && i + 1 < macro.body.size()) {
                        char32_t c = macro.body[++i];
                        if (c == U'#') body += U'#';
                        else if (c >= U'1' && c <= U'9' && size_t(c - U'1') < args.size())
                            append(body, args[size_t(c - U'1')]);
                        else throw ParseError("invalid macro parameter reference");
                    } else {
                        body += macro.body[i];
                    }
                    if (body.size() > kMaxExpandedSize) throw ParseError("macro expansion size exceeded");
                }
                std::u32string expanded;
                try {
                    expanded = expand(body, depth + 1);
                } catch (const ParseError& e) {
                    // A macro at the end of the replacement may take its argument from the caller's remaining input.
                    if (std::string_view(e.what()) != "missing macro argument" || pos == input.size()) throw;
                    append(out, expand(body + input.substr(pos), depth + 1));
                    return out;
                }
                // A control word at an expansion boundary must not absorb following letters.
                if (!expanded.empty() && pos < input.size() && is_ascii_alpha(input[pos])) {
                    size_t end = expanded.size();
                    while (end && is_ascii_alpha(expanded[end - 1])) --end;
                    if (end && expanded[end - 1] == U'\\') expanded += U' ';
                }
                append(out, expanded);
            } else {
                append(out, U"\\" + name);
            }
        }
        return out;
    }

    void collect(const std::u32string& input) {
        size_t pos = 0;
        while (pos < input.size()) {
            if (input[pos] == U'%') {
                while (pos < input.size() && input[pos] != U'\n') ++pos;
            } else if (input[pos] == U'\\') {
                auto name = command(input, pos);
                if (name == U"newcommand" || name == U"renewcommand" || name == U"providecommand")
                    define_command(input, pos, name == U"providecommand");
                else if (name == U"def") define_tex(input, pos);
                else if (name == U"let") define_let(input, pos);
                else if (name == U"DeclareMathOperator" && operator_declaration(input, pos)) define_operator(input, pos);
            } else ++pos;
        }
    }

private:
    MacroTable& macros_;
    static void append(std::u32string& out, const std::u32string& value) {
        if (value.size() > kMaxExpandedSize - out.size()) throw ParseError("macro expansion size exceeded");
        out += value;
    }
    static void whitespace(const std::u32string& s, size_t& p) {
        while (p < s.size() && is_whitespace(s[p])) ++p;
    }
    // A TeX control word or a one-character control symbol, without its backslash.
    static std::u32string command(const std::u32string& s, size_t& p) {
        if (p >= s.size() || s[p++] != U'\\' || p >= s.size()) throw ParseError("expected control sequence");
        size_t start = p;
        if (is_ascii_alpha(s[p])) while (p < s.size() && is_ascii_alpha(s[p])) ++p;
        else ++p;
        return s.substr(start, p - start);
    }
    static std::u32string group(const std::u32string& s, size_t& p, char32_t open, char32_t close) {
        if (p >= s.size() || s[p++] != open) throw ParseError("expected macro group");
        size_t start = p, nesting = 1;
        while (p < s.size()) {
            if (s[p] == U'\\') { command(s, p); continue; }
            char32_t c = s[p++];
            if (c == open) ++nesting;
            else if (c == close && --nesting == 0) return s.substr(start, p - start - 1);
        }
        throw ParseError("unclosed macro group");
    }
    static std::u32string argument(const std::u32string& s, size_t& p) {
        whitespace(s, p);
        if (p >= s.size()) throw ParseError("missing macro argument");
        if (s[p] == U'{') return group(s, p, U'{', U'}');
        if (s[p] == U'\\') return U"\\" + command(s, p);
        return s.substr(p++, 1);
    }
    static std::u32string macro_name(const std::u32string& s, size_t& p) {
        whitespace(s, p);
        if (p < s.size() && s[p] == U'{') {
            auto value = group(s, p, U'{', U'}');
            size_t q = 0;
            whitespace(value, q);
            auto name = command(value, q);
            whitespace(value, q);
            if (q != value.size()) throw ParseError("invalid macro name");
            return name;
        }
        return command(s, p);
    }
    // Preserve the older one-argument \DeclareMathOperator{text} parser form.
    static bool operator_declaration(const std::u32string& s, size_t p) {
        if (p < s.size() && s[p] == U'*') ++p;
        whitespace(s, p);
        if (p < s.size() && s[p] == U'{') { ++p; whitespace(s, p); }
        return p < s.size() && s[p] == U'\\';
    }
    void define_operator(const std::u32string& s, size_t& p) {
        bool starred = p < s.size() && s[p] == U'*';
        if (starred) ++p;
        auto name = macro_name(s, p);
        whitespace(s, p);
        auto text = group(s, p, U'{', U'}');
        Macro macro;
        macro.body = starred ? U"\\operatorname*{" : U"\\operatorname{";
        macro.body += text + U"}";
        macros_[std::move(name)] = std::move(macro);
    }
    void define_command(const std::u32string& s, size_t& p, bool provide = false) {
        if (p < s.size() && s[p] == U'*') ++p;
        auto name = macro_name(s, p);
        Macro m;
        whitespace(s, p);
        if (p < s.size() && s[p] == U'[') {
            auto count = group(s, p, U'[', U']');
            if (count.size() != 1 || count[0] < U'0' || count[0] > U'9')
                throw ParseError("macro argument count must be 0 through 9");
            m.arguments = unsigned(count[0] - U'0');
            whitespace(s, p);
            if (p < s.size() && s[p] == U'[') {
                if (!m.arguments) throw ParseError("optional macro argument requires at least one parameter");
                m.default_argument = group(s, p, U'[', U']');
            }
        }
        whitespace(s, p);
        m.body = group(s, p, U'{', U'}');
        if (!provide || macros_.find(name) == macros_.end())
            macros_[std::move(name)] = std::move(m);
    }
    void define_let(const std::u32string& s, size_t& p) {
        whitespace(s, p);
        auto lhs = command(s, p);
        whitespace(s, p);
        if (p < s.size() && s[p] == U'=') {
            ++p;
            whitespace(s, p);
        }
        if (p >= s.size()) throw ParseError("missing target after \\let");
        if (s[p] == U'\\') {
            auto rhs = command(s, p);
            if (auto it = macros_.find(rhs); it != macros_.end()) {
                macros_[std::move(lhs)] = it->second;
            } else {
                Macro m;
                m.body = U"\\" + rhs;
                m.raw = true;
                macros_[std::move(lhs)] = std::move(m);
            }
        } else {
            Macro m;
            m.body = s.substr(p++, 1);
            m.raw = true;
            macros_[std::move(lhs)] = std::move(m);
        }
    }
    void define_tex(const std::u32string& s, size_t& p) {
        auto name = macro_name(s, p);
        Macro m;
        whitespace(s, p);
        while (p < s.size() && s[p] == U'#') {
            ++p;
            if (p >= s.size() || s[p++] != U'1' + m.arguments || m.arguments == 9)
                throw ParseError("invalid undelimited \\def parameter");
            ++m.arguments;
        }
        whitespace(s, p);
        if (p >= s.size() || s[p] != U'{') throw ParseError("delimited \\def parameters are not supported");
        m.body = group(s, p, U'{', U'}');
        macros_[std::move(name)] = std::move(m);
    }
};
}  // namespace

std::u32string expand_macros(const std::u32string& src, MacroTable& macros) {
    return Expander(macros).expand(src);
}
void collect_macro_definitions(const std::u32string& src, MacroTable& macros) {
    Expander(macros).collect(src);
}
}  // namespace texmath
