// LaTeX text-mode reader: turns text-mode LaTeX into styled inline spans and math segments.
// Designed for reuse by both calligrus-tex (tables, algorithms) and the viewer.
#pragma once

#include "preamble.h"
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace latex {

enum class TextStyle : uint8_t {
    Regular,
    Bold,
    Italic,
    BoldItalic,
    Mono,
    SmallCaps,
    Sans,
};

struct TextFormat {
    bool bold = false;
    bool italic = false;
    bool mono = false;
    bool sans = false;
    bool small_caps = false;
    bool underline = false;
    float scale = 1.0f;

    TextStyle style() const {
        if (mono) return TextStyle::Mono;
        if (sans) return TextStyle::Sans;
        if (small_caps) return TextStyle::SmallCaps;
        if (bold && italic) return TextStyle::BoldItalic;
        if (bold) return TextStyle::Bold;
        if (italic) return TextStyle::Italic;
        return TextStyle::Regular;
    }
};

struct TextSpan {
    enum class Kind : uint8_t { Text, Math, Space, LineBreak } kind = Kind::Text;
    std::u32string text;      // decoded Unicode for Text, or raw TeX source for Math
    TextStyle style = TextStyle::Regular;
    bool underline = false;
    float scale = 1.0f;
    float space_em = 0.0f;    // for Space
    bool nbsp = false;        // non-breaking space (~)
};

struct TextReadOptions {
    const PreambleState* preamble = nullptr;
    const std::map<std::string, std::string>* labels = nullptr;
    TextFormat initial_format;
    bool allow_algo_keywords = false;  // expand algorithm2e \SetKw* and \Call in text
};

// Parse text-mode LaTeX into a flat list of spans. Never throws; malformed input degrades gracefully.
std::vector<TextSpan> read_text(std::string_view src, const TextReadOptions& opts = {});

// Render a .aux label number string (e.g. "{\\mbox  {II-D}}") through the text reader to plain text.
std::string clean_aux_number(std::string_view raw);

// Helper: parse a LaTeX length string (e.g. "3cm", "12pt", "0.4\\textwidth", "1.5em") into em units.
// Uses 1em = 10pt, 1ex = 0.431em, 1cm = 2.845275em, 1in = 7.227em. Returns fallback_em on failure.
float parse_length_em(std::string_view str, float text_width_em, float fallback_em = 0.0f);

}  // namespace latex
