#pragma once
#include "../texmath/layout.h"
#include <string>
#include <string_view>

namespace texcli {
// Render a parsed math box as font-independent SVG. Coordinates are in em; the SVG's width, height and
// vertical-align are in ex, where 1 ex is the maths font's x-height (as MathJax does).
// `darken` (em, 0 = none) thickens every glyph stroke by that much, for formulas shown at small pixel sizes.
// When `emit_cuts` is true, horizontal safe-cut y positions (blank gaps between lines/rows/rules, in the same
// top-down `ex` units as `height`) are emitted on the root `<svg>` as `data-calligrus-cuts="y1,y2,..."`.
std::string svg(const texmath::Layouter& lay, const texmath::MBox& box, float scale, std::string_view color,
                float darken = 0, std::string_view background = {}, bool emit_cuts = false);

// Stem darkening used in --math-preview mode, where formulas are always shown small (about 15 px per em in Emacs):
// 0.015 em puts Latin Modern at about MathJax's weight there (chosen by eye against MathJax, 2026-12-01).
constexpr float kPreviewDarken = 0.015f;

// The maths font's x-height in em: the height of its "x" glyph (0.5 if the font has none).
float x_height(const texmath::Layouter& lay);
}  // namespace texcli
