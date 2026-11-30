// `data:` URIs (RFC 2397) for pictures: `![alt](data:image/png;base64,....)` and `<img src="data:...">`.
//
// Pure string functions (no GL, no image decoder): parse the URI, decode its payload, and make the short key
// the picture cache and the zoom view use instead of the (possibly megabytes long) URI itself.
#pragma once

#include <cstdint>
#include <optional>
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

}  // namespace datauri
