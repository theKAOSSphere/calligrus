#include "datauri.h"

#include <cctype>
#include <cstring>

namespace datauri {

namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int base64_value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// `s` with %XX sequences decoded; nullopt for a % without two hex digits after it.
std::optional<std::string> percent_decode(std::string_view s) {
    if (s.find('%') == std::string_view::npos) return std::string(s);
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        if (i + 2 >= s.size()) return std::nullopt;
        const int hi = hex_value(s[i + 1]), lo = hex_value(s[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}

// A fast 64-bit hash of `s` (8 bytes per step), seeded.
uint64_t hash64(std::string_view s, uint64_t seed) {
    uint64_t h = seed ^ (uint64_t(s.size()) * 0x9e3779b97f4a7c15ULL);
    size_t i = 0;
    for (; i + 8 <= s.size(); i += 8) {
        uint64_t w;
        std::memcpy(&w, s.data() + i, 8);
        h = (h ^ w) * 0xff51afd7ed558ccdULL;
        h ^= h >> 32;
    }
    uint64_t tail = 0;
    std::memcpy(&tail, s.data() + i, s.size() - i);
    h = (h ^ tail) * 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 29;
    h *= 0x9e3779b97f4a7c15ULL;
    return h ^ (h >> 32);
}

constexpr std::string_view kKeyPrefix = "data-image:";

}  // namespace

bool is_data_uri(std::string_view s) {
    if (s.size() < 5) return false;
    for (size_t i = 0; i < 5; i++)
        if (std::tolower(static_cast<unsigned char>(s[i])) != "data:"[i]) return false;
    return true;
}

std::optional<std::string> base64_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size() / 4 * 3 + 3);
    uint32_t acc = 0;
    int bits = 0, count = 0;  // count: data characters seen (padding excluded)
    bool padding = false;
    for (const char c : s) {
        if (is_space(c)) continue;
        if (c == '=') {
            padding = true;
            continue;
        }
        const int v = base64_value(c);
        if (v < 0 || padding) return std::nullopt;  // (a data character after the padding is an error too)
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        count++;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    if (count % 4 == 1) return std::nullopt;
    return out;
}

std::optional<Data> parse(std::string_view uri) {
    if (!is_data_uri(uri)) return std::nullopt;
    uri.remove_prefix(5);
    const size_t comma = uri.find(',');
    if (comma == std::string_view::npos) return std::nullopt;
    std::string_view head = uri.substr(0, comma);
    const std::string_view payload = uri.substr(comma + 1);

    Data out;
    bool is_base64 = false;
    bool first = true;
    while (true) {
        const size_t semi = head.find(';');
        std::string_view part = head.substr(0, semi);
        while (!part.empty() && is_space(part.front())) part.remove_prefix(1);
        while (!part.empty() && is_space(part.back())) part.remove_suffix(1);
        if (first) out.mime = lower(part);
        else if (lower(part) == "base64") is_base64 = true;
        first = false;
        if (semi == std::string_view::npos) break;
        head.remove_prefix(semi + 1);
    }
    if (out.mime.empty() || out.mime.find('/') == std::string::npos) out.mime = "text/plain";

    const auto raw = percent_decode(payload);
    if (!raw) return std::nullopt;
    if (!is_base64) {
        out.bytes = std::move(*raw);
        return out;
    }
    auto bytes = base64_decode(*raw);
    if (!bytes) return std::nullopt;
    out.bytes = std::move(*bytes);
    return out;
}

std::string key(std::string_view uri) {
    static const char* hex = "0123456789abcdef";
    std::string out(kKeyPrefix);
    for (const uint64_t h : {hash64(uri, 0x243f6a8885a308d3ULL), hash64(uri, 0x13198a2e03707344ULL)})
        for (int shift = 60; shift >= 0; shift -= 4) out += hex[(h >> shift) & 0xF];
    return out;
}

bool is_key(std::string_view s) { return s.size() == kKeyPrefix.size() + 32 && s.substr(0, kKeyPrefix.size()) == kKeyPrefix; }

}  // namespace datauri
