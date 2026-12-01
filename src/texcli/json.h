#pragma once
#include "../texmath/utf.h"
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>
namespace texcli {
struct Json {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    const Json& get(const std::string& key) const {
        static const Json empty;
        auto it = object.find(key);
        return it == object.end() ? empty : it->second;
    }
};
// A bounded recursive reader for the JSON request and configuration objects.
class JsonReader {
    std::string_view s;
    size_t p = 0;
    void ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t'))
            ++p;
    }

    bool eat(char c) {
        ws();
        if (p < s.size() && s[p] == c) {
            ++p;
            return true;
        }
        return false;
    }

    int hex() {
        if (p + 4 > s.size())
            return -1;
        int v = 0;
        for (int i = 0; i < 4; i++) {
            char c = s[p++];
            int n = c >= '0' && c <= '9'   ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;
            if (n < 0)
                return -1;
            v = v * 16 + n;
        }
        return v;
    }

    bool str(std::string& out) {
        if (!eat('"'))
            return false;
        while (p < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[p++]);
            if (c == '"')
                return true;
            if (c < 32)
                return false;
            if (c != '\\') {
                out += static_cast<char>(c);
                continue;
            }
            if (p == s.size())
                return false;
            c = static_cast<unsigned char>(s[p++]);
            switch (c) {
            case '"':
            case '\\':
            case '/':
                out += static_cast<char>(c);
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                int h = hex();
                if (h < 0)
                    return false;
                char32_t cp = static_cast<char32_t>(h);
                if (h >= 0xd800 && h <= 0xdbff) {
                    if (p + 2 > s.size() || s[p] != '\\' || s[p + 1] != 'u')
                        return false;
                    p += 2;
                    int l = hex();
                    if (l < 0xdc00 || l > 0xdfff)
                        return false;
                    cp = 0x10000 + ((h - 0xd800) << 10) + (l - 0xdc00);
                } else if (h >= 0xdc00 && h <= 0xdfff)
                    return false;
                texmath::append_utf8(out, cp);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool value(Json& v, unsigned depth) {
        if (depth > 64)
            return false;
        ws();
        if (p == s.size())
            return false;
        if (s[p] == '"') {
            v.kind = Json::String;
            return str(v.string);
        }
        if (s[p] == '{') {
            ++p;
            v.kind = Json::Object;
            if (eat('}'))
                return true;
            do {
                std::string k;
                if (!str(k) || !eat(':'))
                    return false;
                Json x;
                if (!value(x, depth + 1))
                    return false;
                v.object[k] = std::move(x);
                if (eat('}'))
                    return true;
            } while (eat(','));
            return false;
        }
        if (s[p] == '[') {
            ++p;
            v.kind = Json::Array;
            if (eat(']'))
                return true;
            do {
                Json x;
                if (!value(x, depth + 1))
                    return false;
                v.array.push_back(std::move(x));
                if (eat(']'))
                    return true;
            } while (eat(','));
            return false;
        }
        for (auto lit : {std::string_view("true"), std::string_view("false"), std::string_view("null")})
            if (s.substr(p, lit.size()) == lit) {
                p += lit.size();
                v.kind = lit == "null" ? Json::Null : Json::Bool;
                v.boolean = lit == "true";
                return true;
            }
        size_t start = p;
        if (s[p] == '-')
            ++p;
        if (p == s.size())
            return false;
        if (s[p] == '0')
            ++p;
        else {
            if (s[p] < '1' || s[p] > '9')
                return false;
            while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p])))
                ++p;
        }
        if (p < s.size() && s[p] == '.') {
            ++p;
            size_t n = p;
            while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p])))
                ++p;
            if (n == p)
                return false;
        }
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            ++p;
            if (p < s.size() && (s[p] == '+' || s[p] == '-'))
                ++p;
            size_t n = p;
            while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p])))
                ++p;
            if (n == p)
                return false;
        }
        v.kind = Json::Number;
        v.number = std::strtod(std::string(s.substr(start, p - start)).c_str(), nullptr);
        return std::isfinite(v.number);
    }

  public:
    explicit JsonReader(std::string_view input) : s(input) {}
    bool parse(Json& v) {
        if (!value(v, 0))
            return false;
        ws();
        return p == s.size();
    }
};
inline std::string quote(std::string_view s) {
    std::string o = "\"";
    const char* h = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += static_cast<char>(c);
        } else if (c < 32) {
            o += "\\u00";
            o += h[c >> 4];
            o += h[c & 15];
        } else
            o += static_cast<char>(c);
    }
    return o + '"';
}
}  // namespace texcli
