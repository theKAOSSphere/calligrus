// `data:` URIs (RFC 2397) for pictures: `![alt](data:image/png;base64,....)` and `<img src="data:...">`.
//
// Pure string functions (no GL, no image decoder): parse the URI, decode its payload, and make the short key
// the picture cache and the zoom view use instead of the (possibly megabytes long) URI itself.
#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace datauri {

// Does `s` start with "data:" (any case)?
bool is_data_uri(std::string_view s);

// Base64 (either alphabet: `+/` or `-_`) to bytes. Whitespace anywhere is skipped (line breaks in a long
// payload), `=` padding is optional, and anything else, or a length no byte count gives (1 more than a
// multiple of 4), is an error (nullopt).
std::optional<std::string> base64_decode(std::string_view s);

struct Data {
    std::string mime;   // lower case; "text/plain" when the URI gives none
    std::string bytes;  // the decoded payload
};

// "data:[<mime>][;param=value]*[;base64],<payload>". The payload is percent-decoded (`%20`...) and, with
// `;base64`, base64-decoded. nullopt when the URI is not well formed.
std::optional<Data> parse(std::string_view uri);

// A short name for `uri` (the same text always gives the same key, other texts, with overwhelming odds, other
// keys): "data-image:" and 32 hex digits (a 128-bit hash of the whole text).
std::string key(std::string_view uri);
bool is_key(std::string_view s);

// Per-document decoded pixel budget for embedded (`data:`) images.
// Android: 32 Mpixel (128 MB RGBA uncompressed). On a 2-4 GB tablet where Calligrus base RSS is ~100-150 MB,
// this keeps total memory well below Android's LMK threshold while fitting e.g. 16 phone screenshots
// (1080x1920) or 32 typical diagrams (1000x1000). Desktop: 0 (unlimited per document; the 64 Mpixel
// per-picture cap in images.cpp still guards against decompression bombs).
constexpr size_t kMaxDataBudgetPixelsAndroid = 32u * 1024 * 1024;
constexpr size_t max_budget_pixels(bool android) { return android ? kMaxDataBudgetPixelsAndroid : 0; }

struct ImageBudget {
    size_t limit_pixels = 0;  // 0 = unlimited
    size_t used_pixels = 0;
    std::set<std::string> charged;  // keys already charged in this document
    std::set<std::string> refused;  // keys refused by the budget in this document

    void reset(size_t limit) {
        limit_pixels = limit;
        used_pixels = 0;
        charged.clear();
        refused.clear();
    }
    bool is_refused(const std::string& k) const { return refused.count(k) != 0; }
    size_t remaining() const {
        if (limit_pixels == 0) return SIZE_MAX;
        return used_pixels < limit_pixels ? limit_pixels - used_pixels : 0;
    }
    bool try_charge(const std::string& k, size_t pixels) {
        if (charged.count(k)) return true;
        if (refused.count(k)) return false;
        if (limit_pixels > 0 && pixels > remaining()) {
            refused.insert(k);
            return false;
        }
        charged.insert(k);
        used_pixels += pixels;
        return true;
    }
};

}  // namespace datauri
