// Runtime loader for optional OpenType text font families (e.g. TeX Gyre Termes for Times-based classes).
// Never bundles font data in the binary; returns nullptr cleanly when not installed (no error or warning).
#pragma once

#include "../texmath/font.h"
#include "text_reader.h"
#include <memory>
#include <string>

namespace latex {

struct TextFontFamily {
    std::unique_ptr<texmath::Font> regular;
    std::unique_ptr<texmath::Font> bold;
    std::unique_ptr<texmath::Font> italic;
    std::unique_ptr<texmath::Font> bold_italic;

    bool loaded() const { return regular != nullptr; }

    // Pick the face for a text style; returns nullptr for Mono/Sans so those stay on Latin Modern Math.
    const texmath::Font* pick(TextStyle style) const {
        if (!regular) return nullptr;
        switch (style) {
            case TextStyle::Regular:
            case TextStyle::SmallCaps: return regular.get();
            case TextStyle::Bold: return bold ? bold.get() : regular.get();
            case TextStyle::Italic: return italic ? italic.get() : regular.get();
            case TextStyle::BoldItalic:
                if (bold_italic) return bold_italic.get();
                return bold ? bold.get() : regular.get();
            case TextStyle::Mono:
            case TextStyle::Sans: return nullptr;
        }
        return nullptr;
    }
};

// Load TeX Gyre Termes (regular, bold, italic, bold italic) from `override_dir` (if non-empty, searched exclusively)
// or from standard TeX Live / MiKTeX directories and `kpsewhich`. Returns nullptr if not found.
std::unique_ptr<TextFontFamily> load_termes_family(const std::string& override_dir = {});

// Process-wide cached TeX Gyre Termes family (loaded once on first Times document; nullptr if unavailable).
const TextFontFamily* cached_termes_family();

}  // namespace latex
