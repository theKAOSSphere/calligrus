// Unit tests for the data: URI helpers (base64, percent-decoding, the picture cache key).
#include "datauri.h"

#include <cstdio>
#include <string>

namespace {

int g_fails = 0;

void check(bool ok, const char* msg) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    g_fails++;
}

bool decodes_to(std::string_view in, std::string_view want) {
    const auto out = datauri::base64_decode(in);
    return out && *out == want;
}

}  // namespace

int main() {
    // --- base64 ---
    check(decodes_to("", ""), "empty");
    check(decodes_to("TQ==", "M"), "one byte, padded");
    check(decodes_to("TWE=", "Ma"), "two bytes, padded");
    check(decodes_to("TWFu", "Man"), "three bytes");
    check(decodes_to("TQ", "M"), "padding is optional (1 byte)");
    check(decodes_to("TWE", "Ma"), "padding is optional (2 bytes)");
    check(decodes_to("SGVsbG8s\nIHdvcmxk\r\nIQ==", "Hello, world!"), "line breaks are skipped");
    check(decodes_to("  SGVs bG8 =\t", "Hello"), "spaces and tabs are skipped");
    check(decodes_to("-_-_", "\xFB\xFF\xBF"), "URL-safe alphabet");
    check(decodes_to("+/+/", "\xFB\xFF\xBF"), "standard alphabet");
    check(decodes_to("AAH+/w==", std::string("\x00\x01\xFE\xFF", 4)), "binary bytes");
    check(!datauri::base64_decode("T"), "one data character is no byte count");
    check(!datauri::base64_decode("TWFuT"), "length 4k+1 is an error");
    check(!datauri::base64_decode("TW!u"), "bad character");
    check(!datauri::base64_decode("TQ==TQ"), "data after the padding");
    check(!datauri::base64_decode("TQ\x80=="), "non-ASCII byte");

    // --- parse ---
    check(datauri::is_data_uri("data:text/plain,hi") && datauri::is_data_uri("DATA:,x"), "is_data_uri");
    check(!datauri::is_data_uri("dat:") && !datauri::is_data_uri("http://x") && !datauri::is_data_uri(""), "is_data_uri: no");
    {
        const auto d = datauri::parse("data:image/png;base64,TWFu");
        check(d && d->mime == "image/png" && d->bytes == "Man", "base64 uri");
    }
    {
        const auto d = datauri::parse("data:IMAGE/PNG;charset=utf-8;BASE64,TWFu");
        check(d && d->mime == "image/png" && d->bytes == "Man", "case of the mime type and of base64; other parameters");
    }
    {
        const auto d = datauri::parse("data:image/png;base64,TW%46u");
        check(d && d->bytes == "Man", "percent escapes inside base64 are decoded first");
    }
    {
        const auto d = datauri::parse("data:text/plain;charset=US-ASCII,Hello%20World%21+!");
        check(d && d->mime == "text/plain" && d->bytes == "Hello World!+!", "percent-encoded, not base64 (+ stays a plus)");
    }
    {
        const auto d = datauri::parse("data:,A%0Ab");
        check(d && d->mime == "text/plain" && d->bytes == "A\nb", "no mime type: text/plain");
    }
    {
        const auto d = datauri::parse("data:image/svg+xml,%3Csvg%3E%3C/svg%3E");
        check(d && d->mime == "image/svg+xml" && d->bytes == "<svg></svg>", "svg, percent-encoded");
    }
    check(!datauri::parse("data:image/png;base64"), "no comma");
    check(!datauri::parse("data:image/png;base64,T"), "bad base64");
    check(!datauri::parse("data:text/plain,100%"), "dangling percent");
    check(!datauri::parse("data:text/plain,%zz"), "bad percent escape");
    check(!datauri::parse("http://example.com/a.png"), "not a data uri");

    // --- key ---
    {
        const std::string a = datauri::key("data:image/png;base64,AAAA"), b = datauri::key("data:image/png;base64,AAAB");
        check(a == datauri::key("data:image/png;base64,AAAA"), "key is stable");
        check(a != b, "key differs for another text");
        check(a.size() == 11 + 32 && datauri::is_key(a) && !datauri::is_key("data:image/png"), "key shape");
        std::string big(500000, 'A');
        const std::string k1 = datauri::key(big);
        big[250000] = 'B';
        check(k1 != datauri::key(big), "key sees a change in the middle of a long text");
        check(datauri::key("") != datauri::key(std::string_view("\0", 1)), "key sees the length");
    }

    // --- ImageBudget ---
    {
        check(datauri::max_budget_pixels(true) == 32u * 1024 * 1024, "budget: Android is 32 Mpixel");
        check(datauri::max_budget_pixels(false) == 0, "budget: desktop is unlimited");
        datauri::ImageBudget b;
        b.reset(1000);
        check(b.try_charge("k1", 600), "budget: first image fits");
        check(b.remaining() == 400, "budget: remaining updated");
        check(b.try_charge("k1", 600), "budget: re-charging same key is free");
        check(b.remaining() == 400, "budget: remaining unchanged on duplicate key");
        check(!b.try_charge("k2", 500), "budget: over-budget image refused");
        check(b.is_refused("k2"), "budget: refused key remembered");
        check(b.try_charge("k3", 400), "budget: exact remaining fits");
        check(b.remaining() == 0, "budget: exhausted");
        b.reset(0);
        check(b.try_charge("k4", 100000000), "budget: unlimited accepts large image");
    }

    std::printf(g_fails ? "datauri-test: %d FAILED\n" : "datauri-test: ok\n", g_fails);
    return g_fails ? 1 : 0;
}
