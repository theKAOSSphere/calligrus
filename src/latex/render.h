// Top-level entry point for rendering LaTeX text environments (tables and algorithms).
#pragma once

#include "../texmath/layout.h"
#include "preamble.h"
#include "text_font.h"
#include <map>
#include <string>
#include <string_view>

namespace latex {

struct RenderContext {
    const texmath::Layouter& lay;
    PreambleState* preamble = nullptr;
    float text_width_em = 45.5244f;  // 16 cm fallback (or explicit --text-width override)
    int* table_counter = nullptr;
    int* algo_counter = nullptr;
    std::map<std::string, std::string>* labels = nullptr;
    bool override_text_width = false;  // true when --text-width explicitly overrides preamble width
    // Optional override for the text font family (nullptr => auto-select Termes when preamble uses Times).
    const TextFontFamily* text_fonts_override = nullptr;
    bool disable_auto_text_fonts = false;  // for tests simulating missing system TeX fonts

    const TextFontFamily* active_text_fonts() const {
        if (text_fonts_override) return text_fonts_override->loaded() ? text_fonts_override : nullptr;
        if (disable_auto_text_fonts) return nullptr;
        if (preamble && preamble->layout.use_times_text) return cached_termes_family();
        return nullptr;
    }
};

// Render a table or algorithm environment (determined by first_environment(src)) into an MBox.
texmath::MBox render_environment(std::string_view src, const RenderContext& ctx);

}  // namespace latex
