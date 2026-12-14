// LaTeX table parser and layout engine (tabular, tabular*, tabularx, array in text, table float).
#pragma once

#include "../texmath/layout.h"
#include "preamble.h"
#include "text_font.h"
#include <map>
#include <string>
#include <string_view>

namespace latex {

struct TableContext {
    const texmath::Layouter& lay;
    const PreambleState* preamble = nullptr;
    float text_width_em = 45.5244f;  // 16 cm at 10 pt
    int* table_counter = nullptr;
    std::map<std::string, std::string>* labels = nullptr;
    const TextFontFamily* text_fonts = nullptr;

    const TextFontFamily* active_text_fonts() const { return text_fonts; }
};

// Render a table float or tabular/tabular*/tabularx/array environment into an MBox.
texmath::MBox render_table(std::string_view src, const TableContext& ctx);

}  // namespace latex
