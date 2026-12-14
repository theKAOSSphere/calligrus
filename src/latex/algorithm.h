// LaTeX algorithm layout engine: algorithm2e, algpseudocode/algorithmicx, and old algorithmic.
#pragma once

#include "../texmath/layout.h"
#include "preamble.h"
#include "text_font.h"
#include <map>
#include <string>
#include <string_view>

namespace latex {

struct AlgoContext {
    const texmath::Layouter& lay;
    PreambleState* preamble = nullptr;
    float text_width_em = 45.5244f;  // 16 cm at 10 pt
    int* algo_counter = nullptr;
    std::map<std::string, std::string>* labels = nullptr;
    const TextFontFamily* text_fonts = nullptr;

    const TextFontFamily* active_text_fonts() const { return text_fonts; }
};

// Render an algorithm, algorithm*, algorithm2e, procedure, function, or algorithmic environment into an MBox.
texmath::MBox render_algorithm(std::string_view src, const AlgoContext& ctx);

}  // namespace latex
