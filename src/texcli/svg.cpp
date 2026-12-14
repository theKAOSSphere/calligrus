#include "svg.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>
#include <vector>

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
                float darken, std::string_view background, bool emit_cuts) {
    // Include ink overhangs as well as logical extents so the viewBox does not clip glyphs or rules.
    float left = 0, right = box.w, bottom = -box.d, top = box.h;
    const float halo = darken / 2;  // how far a darkening stroke reaches outside a glyph's outline (at full size)
    std::vector<std::pair<float, float>> ink_bands;
    if (emit_cuts) ink_bands.reserve(box.items.size());
    for (const auto& item : box.items) {
        if (const auto* g = std::get_if<texmath::GlyphItem>(&item)) {
            const texmath::Font& f = g->font ? *g->font : lay.face();
            const float fu = g->font ? static_cast<float>(f.units_per_em()) : lay.upem();
            if (auto b = f.glyph_bounding_box(g->gid)) {
                float y0 = g->y + b->y_min * g->sy / fu - halo * g->sy;
                float y1 = g->y + b->y_max * g->sy / fu + halo * g->sy;
                left = std::min(left, g->x + b->x_min * g->sx / fu - halo * g->sx);
                right = std::max(right, g->x + b->x_max * g->sx / fu + halo * g->sx);
                bottom = std::min(bottom, y0);
                top = std::max(top, y1);
                if (emit_cuts && y1 > y0) ink_bands.emplace_back(y0, y1);
            }
        } else if (const auto* r = std::get_if<texmath::RuleItem>(&item)) {
            left = std::min(left, r->x);
            right = std::max(right, r->x + r->w);
            bottom = std::min(bottom, r->y);
            top = std::max(top, r->y + r->h);
            if (emit_cuts) {
                // Exclude thin vertical rules (table borders and algorithm2e vlined bars) so cuts can cross them.
                bool is_vrule = (r->w <= 0.12f && r->h > r->w * 2.0f);
                if (!is_vrule && r->h > 0.0f) ink_bands.emplace_back(r->y, r->y + r->h);
            }
        } else {
            const auto& l = std::get<texmath::LineItem>(item);
            float y0 = std::min(l.y1, l.y2) - l.t;
            float y1 = std::max(l.y1, l.y2) + l.t;
            left = std::min(left, std::min(l.x1, l.x2) - l.t);
            right = std::max(right, std::max(l.x1, l.x2) + l.t);
            bottom = std::min(bottom, y0);
            top = std::max(top, y1);
            if (emit_cuts && y1 > y0) ink_bands.emplace_back(y0, y1);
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
    const float height_ex = height * scale / ex;
    std::vector<float> cuts_ex;
    if (emit_cuts && ink_bands.size() >= 2) {
        std::sort(ink_bands.begin(), ink_bands.end());
        std::vector<std::pair<float, float>> merged;
        merged.reserve(ink_bands.size());
        constexpr float kMinGapEm = 0.08f;  // ignore intra-glyph / accent gaps (< 0.8 pt)
        for (const auto& b : ink_bands) {
            if (merged.empty() || b.first > merged.back().second + kMinGapEm) {
                merged.push_back(b);
            } else if (b.second > merged.back().second) {
                merged.back().second = b.second;
            }
        }
        // Emit cuts in ascending top-down SVG y order (0 = top, height_ex = bottom).
        for (size_t i = merged.size() - 1; i > 0; --i) {
            float y_mid = 0.5f * (merged[i - 1].second + merged[i].first);
            float cy = (top - y_mid) * scale / ex;
            if (cy > 0.01f && cy < height_ex - 0.01f) cuts_ex.push_back(cy);
        }
    }
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width * scale / ex << "ex\" height=\""
        << height_ex << "ex\" style=\"vertical-align: " << std::min(bottom, 0.0f) * scale / ex
        << "ex\" viewBox=\"" << left << " " << -top << " " << width << " " << height << "\" fill=\"" << color << "\"";
    if (!cuts_ex.empty()) {
        out << " data-calligrus-cuts=\"";
        for (size_t i = 0; i < cuts_ex.size(); ++i) {
            if (i > 0) out << ',';
            out << cuts_ex[i];
        }
        out << "\"";
    }
    out << ">";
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
            const texmath::Font& f = g->font ? *g->font : lay.face();
            const float fu = g->font ? static_cast<float>(f.units_per_em()) : lay.upem();
            Outline p;
            if (f.outline_glyph(g->gid, p)) {
                out << "<path transform=\"translate(" << g->x << " " << -g->y << ") scale(" << g->sx / fu << " "
                    << -g->sy / fu << ")\"";
                if (darken > 0) {
                    out << " stroke=\"" << color << "\" stroke-width=\"" << darken * fu
                        << "\" stroke-linejoin=\"round\"";
                }
                out << " d=\"" << p.path.str() << "\"/>";
            }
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
