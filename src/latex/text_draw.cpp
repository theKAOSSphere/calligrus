// Text drawing in calligrus-tex using Latin Modern Math's glyphs and Math Alphanumeric Symbols.
#include "text_draw.h"
#include "../texmath/symbols.h"
#include <algorithm>
#include <cmath>

namespace latex {
namespace {

texmath::FontStyle to_math_style(TextStyle st) {
    switch (st) {
        case TextStyle::Bold: return texmath::FontStyle::Bold;
        case TextStyle::Italic: return texmath::FontStyle::Italic;
        case TextStyle::BoldItalic: return texmath::FontStyle::BoldItalic;
        case TextStyle::Mono: return texmath::FontStyle::Mono;
        case TextStyle::Sans: return texmath::FontStyle::Sans;
        case TextStyle::Regular:
        case TextStyle::SmallCaps:
        default: return texmath::FontStyle::Roman;
    }
}

// Fallback character when Latin Modern Math lacks a code point.
char32_t fallback_char(char32_t c) {
    switch (c) {
        case 0x2013: case 0x2014: return U'-';
        case 0x2018: case 0x2019: return U'\'';
        case 0x201C: case 0x201D: return U'"';
        case 0x00A0: return U' ';
        case 0x0153: return U'o';  // oe
        case 0x0152: return U'O';  // OE
        case 0x0131: return U'i';
        case 0x0237: return U'j';
        default: return U'?';
    }
}

texmath::MBox draw_char(const texmath::Layouter& lay, char32_t c, TextStyle style, float scale,
                        const TextFontFamily* text_fonts) {
    if (c == U' ' || c == 0x00A0) {
        float w = (style == TextStyle::Mono ? 0.525f : (text_fonts ? 0.25f : 0.33f)) * scale;
        return texmath::MBox::space(w);
    }

    float char_scale = scale;
    char32_t base = c;
    if (style == TextStyle::SmallCaps && c >= U'a' && c <= U'z') {
        base = c - U'a' + U'A';
        char_scale = scale * 0.78f;
    }

    if (text_fonts) {
        if (const texmath::Font* tf = text_fonts->pick(style)) {
            auto gid = tf->glyph_index(base);
            if (!gid) gid = tf->glyph_index(fallback_char(base));
            if (gid) {
                const float upem = static_cast<float>(tf->units_per_em());
                texmath::MBox b;
                auto adv = tf->glyph_hor_advance(*gid);
                b.w = (adv ? static_cast<float>(*adv) / upem : 0.5f) * char_scale;
                if (auto bb = tf->glyph_bounding_box(*gid)) {
                    b.h = std::max(0.0f, static_cast<float>(bb->y_max) / upem * char_scale);
                    b.d = std::max(0.0f, static_cast<float>(-bb->y_min) / upem * char_scale);
                }
                b.items.push_back(texmath::GlyphItem{*gid, 0.0f, 0.0f, char_scale, char_scale, tf});
                return b;
            }
        }
    }

    const texmath::Font& f = lay.face();
    const float upem = lay.upem();
    char32_t mapped = texmath::style_char(base, to_math_style(style));
    auto gid = f.glyph_index(mapped);
    if (!gid) gid = f.glyph_index(base);
    if (!gid) gid = f.glyph_index(fallback_char(base));
    if (!gid) return texmath::MBox::space(0.33f * char_scale);

    texmath::MBox b;
    auto adv = f.glyph_hor_advance(*gid);
    b.w = (adv ? static_cast<float>(*adv) / upem : 0.5f) * char_scale;
    if (auto bb = f.glyph_bounding_box(*gid)) {
        b.h = std::max(0.0f, static_cast<float>(bb->y_max) / upem * char_scale);
        b.d = std::max(0.0f, static_cast<float>(-bb->y_min) / upem * char_scale);
    }
    b.items.push_back(texmath::GlyphItem{*gid, 0.0f, 0.0f, char_scale, char_scale});
    // Mathematical Alphanumeric Symbols lack bold punctuation (e.g. ':', '.', '-', '(', ')').
    // Synthetically bold unmapped glyphs when Bold/BoldItalic is requested so bold colons and punctuation match weight.
    const bool wants_bold = (style == TextStyle::Bold || style == TextStyle::BoldItalic);
    if (wants_bold && mapped == base) {
        const float dx = 0.036f * char_scale;
        b.items.push_back(texmath::GlyphItem{*gid, dx, 0.0f, char_scale, char_scale});
        if (base == U':' || base == U'.' || base == U';' || base == U'!' || base == U'?') {
            const float dy = 0.022f * char_scale;
            b.items.push_back(texmath::GlyphItem{*gid, dx * 0.5f, dy, char_scale, char_scale});
            b.items.push_back(texmath::GlyphItem{*gid, dx * 0.5f, -dy * 0.5f, char_scale, char_scale});
        }
        b.w += dx;
    }
    return b;
}

texmath::MBox draw_math_span(const texmath::Layouter& lay, const TextSpan& sp,
                             const texmath::MacroTable* macros) {
    try {
        texmath::MacroTable local = macros ? *macros : texmath::MacroTable{};
        texmath::Parsed parsed = texmath::parse(sp.text, local);
        texmath::MBox m = lay.layout(parsed.nodes, false);
        if (std::abs(sp.scale - 1.0f) > 1e-4f) m = scale_box(m, sp.scale);
        return m;
    } catch (const std::exception&) {
        // Never fail: render raw math text upright if the math parser rejects it.
        texmath::MBox fallback;
        float x = 0.0f;
        for (char32_t c : sp.text) {
            texmath::MBox g = draw_char(lay, c, TextStyle::Regular, sp.scale, nullptr);
            fallback.place(g, x, 0.0f);
            x += g.w;
        }
        fallback.w = x;
        return fallback;
    }
}

struct Token {
    enum Kind { Word, Space, Break } kind = Word;
    texmath::MBox box;
    bool nbsp = false;
    bool underline = false;
    float scale = 1.0f;
};

void add_underline(texmath::MBox& b, float x0, float x1, float scale) {
    if (x1 <= x0) return;
    float t = 0.045f * scale;
    float y = -0.15f * scale;
    b.items.push_back(texmath::RuleItem{x0, y, x1 - x0, t});
    b.d = std::max(b.d, -y);
}

std::vector<Token> tokenize(const texmath::Layouter& lay, const std::vector<TextSpan>& spans,
                            const texmath::MacroTable* macros, const TextFontFamily* text_fonts) {
    std::vector<Token> tokens;
    auto flush_word = [&](texmath::MBox& cur, bool& has_cur, bool ul, float sc) {
        if (!has_cur) return;
        if (ul) add_underline(cur, 0.0f, cur.w, sc);
        tokens.push_back(Token{Token::Word, std::move(cur), false, ul, sc});
        cur = texmath::MBox{};
        has_cur = false;
    };

    texmath::MBox cur;
    bool has_cur = false;
    bool cur_ul = false;
    float cur_sc = 1.0f;

    for (const auto& sp : spans) {
        if (sp.kind == TextSpan::Kind::LineBreak) {
            flush_word(cur, has_cur, cur_ul, cur_sc);
            tokens.push_back(Token{Token::Break, {}, false, false, sp.scale});
            continue;
        }
        if (sp.kind == TextSpan::Kind::Space) {
            if (sp.nbsp) {
                // Non-breaking space glues to the current word so lines won't break here.
                float w = sp.space_em * sp.scale;
                cur.w += w;
                has_cur = true;
                cur_sc = std::max(cur_sc, sp.scale);
            } else {
                flush_word(cur, has_cur, cur_ul, cur_sc);
                tokens.push_back(Token{Token::Space, texmath::MBox::space(sp.space_em * sp.scale), false,
                                       sp.underline, sp.scale});
            }
            continue;
        }
        if (sp.kind == TextSpan::Kind::Math) {
            texmath::MBox m = draw_math_span(lay, sp, macros);
            if (!has_cur) {
                cur_ul = sp.underline;
                cur_sc = sp.scale;
            }
            cur.place(m, cur.w, 0.0f);
            cur.w += m.w;
            has_cur = true;
            cur_sc = std::max(cur_sc, sp.scale);
            continue;
        }
        // Text span: split on regular spaces into breakable words, and allow breaks after
        // explicit hyphens and en/em dashes (never after a leading hyphen like "-1").
        for (char32_t c : sp.text) {
            if (c == U' ') {
                flush_word(cur, has_cur, cur_ul, cur_sc);
                float sw = (sp.style == TextStyle::Mono ? 0.525f : (text_fonts ? 0.25f : 0.33f)) * sp.scale;
                // Collapse consecutive regular spaces.
                if (tokens.empty() || tokens.back().kind != Token::Space) {
                    tokens.push_back(Token{Token::Space, texmath::MBox::space(sw), false, sp.underline, sp.scale});
                }
            } else {
                bool had_cur = has_cur;
                texmath::MBox g = draw_char(lay, c, sp.style, sp.scale, text_fonts);
                if (has_cur && cur_ul != sp.underline) {
                    // Style underline changed mid-word; keep glued by drawing underline segment right away.
                    if (cur_ul) add_underline(cur, 0.0f, cur.w, cur_sc);
                    cur_ul = sp.underline;
                }
                if (!has_cur) {
                    cur_ul = sp.underline;
                    cur_sc = sp.scale;
                }
                float gx = cur.w;
                cur.place(g, gx, 0.0f);
                cur.w += g.w;
                has_cur = true;
                cur_sc = std::max(cur_sc, sp.scale);
                if (had_cur && (c == U'-' || c == 0x2013 || c == 0x2014)) {
                    flush_word(cur, has_cur, cur_ul, cur_sc);
                }
            }
        }
    }
    flush_word(cur, has_cur, cur_ul, cur_sc);
    return tokens;
}

}  // namespace

texmath::MBox scale_box(const texmath::MBox& b, float s) {
    if (std::abs(s - 1.0f) < 1e-5f) return b;
    texmath::MBox out;
    out.w = b.w * s;
    out.h = b.h * s;
    out.d = b.d * s;
    out.ic = b.ic * s;
    out.items.reserve(b.items.size());
    for (const auto& item : b.items) {
        if (const auto* g = std::get_if<texmath::GlyphItem>(&item)) {
            out.items.push_back(texmath::GlyphItem{g->gid, g->x * s, g->y * s, g->sx * s, g->sy * s, g->font});
        } else if (const auto* r = std::get_if<texmath::RuleItem>(&item)) {
            out.items.push_back(texmath::RuleItem{r->x * s, r->y * s, r->w * s, r->h * s});
        } else {
            const auto& l = std::get<texmath::LineItem>(item);
            out.items.push_back(texmath::LineItem{l.x1 * s, l.y1 * s, l.x2 * s, l.y2 * s, l.t * s});
        }
    }
    return out;
}

texmath::MBox layout_inline(const texmath::Layouter& lay, const std::vector<TextSpan>& spans,
                            const texmath::MacroTable* macros, const TextFontFamily* text_fonts) {
    auto tokens = tokenize(lay, spans, macros, text_fonts);
    // Trim leading/trailing spaces on an inline cell.
    size_t first = 0, last = tokens.size();
    while (first < last && tokens[first].kind == Token::Space) ++first;
    while (last > first && tokens[last - 1].kind == Token::Space) --last;

    texmath::MBox out;
    float x = 0.0f;
    for (size_t i = first; i < last; ++i) {
        if (tokens[i].kind == Token::Break) {
            x += 0.33f * tokens[i].scale;
            continue;
        }
        out.place(tokens[i].box, x, 0.0f);
        x += tokens[i].box.w;
    }
    out.w = x;
    return out;
}

texmath::MBox layout_wrapped(const texmath::Layouter& lay, const std::vector<TextSpan>& spans,
                             float max_width_em, float hanging_indent_em, char align,
                             const texmath::MacroTable* macros, float line_pitch,
                             const TextFontFamily* text_fonts, WrappedLastLine* last_line) {
    auto tokens = tokenize(lay, spans, macros, text_fonts);

    struct Line {
        texmath::MBox box;
        float indent = 0.0f;
        float scale = 0.0f;
    };
    std::vector<Line> lines;
    Line cur;
    bool has_content = false;
    bool pending_space = false;
    texmath::MBox space_box;

    auto push_line = [&]() {
        if (cur.scale <= 0.0f) cur.scale = 1.0f;
        lines.push_back(std::move(cur));
        cur = Line{};
        cur.indent = hanging_indent_em;
        has_content = false;
        pending_space = false;
    };

    for (const auto& tok : tokens) {
        if (tok.kind == Token::Break) {
            push_line();
            continue;
        }
        if (tok.kind == Token::Space) {
            if (has_content) {
                pending_space = true;
                space_box = tok.box;
            }
            continue;
        }
        float avail = max_width_em > 0.0f ? std::max(1.0f, max_width_em - cur.indent) : 1e9f;
        float needed = (pending_space ? space_box.w : 0.0f) + tok.box.w;
        if (has_content && max_width_em > 0.0f && cur.box.w + needed > avail) {
            push_line();
        }
        if (pending_space && has_content) {
            cur.box.w += space_box.w;
            pending_space = false;
        }
        cur.box.place(tok.box, cur.box.w, 0.0f);
        cur.box.w += tok.box.w;
        cur.scale = has_content ? std::max(cur.scale, tok.scale) : tok.scale;
        has_content = true;
    }
    if (has_content || lines.empty()) {
        if (cur.scale <= 0.0f) cur.scale = 1.0f;
        lines.push_back(std::move(cur));
    }

    float total_w = 0.0f;
    for (const auto& ln : lines) total_w = std::max(total_w, ln.indent + ln.box.w);
    if (max_width_em > 0.0f && align != 'l' && lines.size() > 1) {
        total_w = std::max(total_w, max_width_em);
    }

    // Stack lines downward from baseline y = 0 (first line at y = 0).
    texmath::MBox out;
    float y = 0.0f;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& ln = lines[i];
        if (i > 0) {
            const auto& prev = lines[i - 1];
            // TeX interline glue: \baselineskip, or \lineskip (1pt) below the lines when they would come closer.
            const float bskip = line_pitch * std::max(prev.scale, ln.scale);
            const bool tight = prev.box.d + ln.box.h > bskip;
            y -= tight ? prev.box.d + ln.box.h + 0.10f * ln.scale : bskip;
        }
        float x = ln.indent;
        if (align == 'c') x = ln.indent + (total_w - ln.indent - ln.box.w) * 0.5f;
        else if (align == 'r') x = total_w - ln.box.w;
        out.place(ln.box, x, y);
    }
    out.w = total_w;
    if (last_line) {
        last_line->baseline = y;
        last_line->depth = lines.back().box.d;
    }
    if (out.h < 0.7f * lines.front().scale) out.h = 0.7f * lines.front().scale;
    if (out.d < 0.25f * lines.back().scale) out.d = 0.25f * lines.back().scale;
    return out;
}

}  // namespace latex
