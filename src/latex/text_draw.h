// Draw parsed LaTeX text spans into texmath::MBox (Latin Modern Math, or optional runtime text font family).
#pragma once

#include "../texmath/layout.h"
#include "text_font.h"
#include "text_reader.h"
#include <vector>

namespace latex {

// Lay out spans on a single horizontal line (ignoring explicit LineBreak except as space).
texmath::MBox layout_inline(const texmath::Layouter& lay, const std::vector<TextSpan>& spans,
                            const texmath::MacroTable* macros = nullptr,
                            const TextFontFamily* text_fonts = nullptr);

// Lay out spans wrapped to `max_width_em` (if > 0), with `hanging_indent_em` on wrapped lines.
// `align` is 'l', 'c', or 'r'. `line_pitch` is the baseline-to-baseline distance in em (scaled by line max scale).
// If `last_line` is given it receives the last line's baseline offset (<= 0, relative to the first baseline) and depth,
// so a caller can apply \baselineskip/\lineskip between the last line of this item and the next one.
struct WrappedLastLine {
    float baseline = 0.0f;
    float depth = 0.0f;
};
texmath::MBox layout_wrapped(const texmath::Layouter& lay, const std::vector<TextSpan>& spans,
                             float max_width_em, float hanging_indent_em = 0.0f, char align = 'l',
                             const texmath::MacroTable* macros = nullptr, float line_pitch = 1.25f,
                             const TextFontFamily* text_fonts = nullptr, WrappedLastLine* last_line = nullptr);

// Scale every item and dimension in an MBox by `s`.
texmath::MBox scale_box(const texmath::MBox& b, float s);

}  // namespace latex
