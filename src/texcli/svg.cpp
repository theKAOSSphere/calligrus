#include "svg.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace texcli {
namespace {
struct Outline : texmath::OutlineSink {
    std::ostringstream path;
    Outline() {
        path.imbue(std::locale::classic());
        path << std::setprecision(8);
    }

    void move_to(float x, float y) override { path << "M" << x << " " << y; }
    void line_to(float x, float y) override { path << "L" << x << " " << y; }
    void curve_to(float x1, float y1, float x2, float y2, float x, float y) override {
        path << "C" << x1 << " " << y1 << " " << x2 << " " << y2 << " " << x << " " << y;
    }

    void close() override { path << "Z"; }
};
}  // namespace

float x_height(const texmath::Layouter& lay) {
    if (auto gid = lay.face().glyph_index(U'x'))
        if (auto b = lay.face().glyph_bounding_box(*gid); b && b->y_max > 0) return b->y_max / lay.upem();
    return 0.5f;
}

std::string svg(const texmath::Layouter& lay, const texmath::MBox& box, float scale, std::string_view color,
                float darken, std::string_view background) {
    // Include ink overhangs as well as logical extents so the viewBox does not clip glyphs or rules.
    float left = 0, right = box.w, bottom = -box.d, top = box.h;
    const float halo = darken / 2;  // how far a darkening stroke reaches outside a glyph's outline (at full size)
    for (const auto& item : box.items) {
        if (const auto* g = std::get_if<texmath::GlyphItem>(&item)) {
            if (auto b = lay.face().glyph_bounding_box(g->gid)) {
                left = std::min(left, g->x + b->x_min * g->sx / lay.upem() - halo * g->sx);
                right = std::max(right, g->x + b->x_max * g->sx / lay.upem() + halo * g->sx);
                bottom = std::min(bottom, g->y + b->y_min * g->sy / lay.upem() - halo * g->sy);
                top = std::max(top, g->y + b->y_max * g->sy / lay.upem() + halo * g->sy);
            }
        } else if (const auto* r = std::get_if<texmath::RuleItem>(&item)) {
            left = std::min(left, r->x);
            right = std::max(right, r->x + r->w);
            bottom = std::min(bottom, r->y);
            top = std::max(top, r->y + r->h);
        } else {
            const auto& l = std::get<texmath::LineItem>(item);
            left = std::min(left, std::min(l.x1, l.x2) - l.t);
            right = std::max(right, std::max(l.x1, l.x2) + l.t);
            bottom = std::min(bottom, std::min(l.y1, l.y2) - l.t);
            top = std::max(top, std::max(l.y1, l.y2) + l.t);
        }
    }

    const float width = std::max(right - left, 0.001f), height = std::max(top - bottom, 0.001f);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(8);
    // Sizes are in ex, and one ex is the maths font's x-height, as in MathJax's SVG output (its ex() divides by its
    // font's x_height): math-preview and browsers then show formulas at the size MathJax would. The negative bottom
    // extent sets vertical-align so inline images sit on the text baseline.
    const float ex = x_height(lay);
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width * scale / ex << "ex\" height=\""
        << height * scale / ex << "ex\" style=\"vertical-align: " << std::min(bottom, 0.0f) * scale / ex
        << "ex\" viewBox=\"" << left << " " << -top << " " << width << " " << height << "\" fill=\"" << color << "\">";
    if (!background.empty())
        out << "<rect x=\"" << left << "\" y=\"" << -top << "\" width=\"" << width
            << "\" height=\"" << height << "\" fill=\"" << background << "\"/>";
    // Stem darkening: a same-colour stroke around each glyph thickens every stroke by `darken` em (half on each side),
    // so thin strokes that would fall below a pixel at small sizes stay solid. The stroke is in the glyph's own units
    // (font units, scaled with the glyph like its outline); round joins keep sharp corners from growing spikes.
    std::string stroke;
    if (darken > 0) {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s << " stroke=\"" << color << "\" stroke-width=\"" << darken * lay.upem() << "\" stroke-linejoin=\"round\"";
        stroke = s.str();
    }
    for (const auto& item : box.items) {
        if (const auto* g = std::get_if<texmath::GlyphItem>(&item)) {
            Outline p;
            if (lay.face().outline_glyph(g->gid, p))
                out << "<path transform=\"translate(" << g->x << " " << -g->y << ") scale(" << g->sx / lay.upem() << " "
                    << -g->sy / lay.upem() << ")\"" << stroke << " d=\"" << p.path.str() << "\"/>";
        } else if (const auto* r = std::get_if<texmath::RuleItem>(&item)) {
            out << "<rect x=\"" << r->x << "\" y=\"" << -r->y - r->h << "\" width=\"" << r->w << "\" height=\"" << r->h
                << "\"/>";
        } else {
            const auto& l = std::get<texmath::LineItem>(item);
            out << "<path d=\"M" << l.x1 << " " << -l.y1 << "L" << l.x2 << " " << -l.y2 << "\" fill=\"none\" stroke=\""
                << color << "\" stroke-width=\"" << l.t << "\"/>";
        }
    }
    return out.str() + "</svg>";
}
}  // namespace texcli
