#include "../texmath/parse.h"
#include "../texmath/raster.h"
#include "../texmath/utf.h"
#include "json.h"
#include "latex_file.h"
#include "numbering.h"
#include "svg.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
namespace fs = std::filesystem;
using namespace texmath;
using namespace texcli;
// Embedded by cmake/embed.cmake; the trailing zero is excluded from the size.
extern const unsigned char texcli_math_font[];
extern const size_t texcli_math_font_size;

static std::vector<uint8_t> embedded_font() { return {texcli_math_font, texcli_math_font + texcli_math_font_size}; }

// Parse and lay out the formula, placing an optional tag alongside it.
static MBox layout(const Layouter& lay, const std::string& source, bool display, MacroTable* macros = nullptr) {
    std::u32string chars;
    if (!decode_utf8(source, chars))
        throw std::runtime_error("formula is not valid UTF-8");
    Parsed p = macros ? parse(chars, *macros) : parse(chars);
    MBox b = lay.layout(p.nodes, display);
    if (p.tag) {
        MBox tag = lay.layout(*p.tag, false);
        float x = b.w + 1.0f;
        b.place(tag, x, 0);
        b.w = x + tag.w;
    }
    return b;
}

static bool numeric(const char* s, float& out) {
    char* end = nullptr;
    double n = std::strtod(s, &end);
    if (!end || *end || end == s || !std::isfinite(n) || n <= 0 || n > 1000)
        return false;
    out = static_cast<float>(n);
    return true;
}

// Process independent line-delimited requests until EOF.
static int preview(const Layouter& lay, int argc, char** argv) {
    // svg.scale is honoured. svg.exFactor is not: MathJax uses it only to guess the surrounding text's ex, never
    // for the SVG's own size (that is the font's x-height, see svg.cpp).
    float scale = 1;
    MacroTable macros;
    Numbering numbering;
    for (int i = 2; i < argc; i++) {
        Json arg;
        if (!JsonReader(argv[i]).parse(arg))
            continue;
        const auto& definitions = arg.get("tex/macros");
        if (definitions.kind == Json::Object) {
            for (const auto& [name, value] : definitions.object) {
                Macro macro;
                std::u32string key;
                if (!decode_utf8(name, key) || key.empty()) continue;
                const Json* body = &value;
                if (value.kind == Json::Array) {
                    if (value.array.size() < 2 || value.array[1].kind != Json::Number ||
                        value.array[1].number < 0 || value.array[1].number > 9 ||
                        std::floor(value.array[1].number) != value.array[1].number) continue;
                    body = &value.array[0];
                    macro.arguments = unsigned(value.array[1].number);
                    if (value.array.size() > 2 && value.array[2].kind == Json::String) {
                        std::u32string def;
                        if (!macro.arguments || !decode_utf8(value.array[2].string, def)) continue;
                        macro.default_argument = std::move(def);
                    }
                }
                if (body->kind != Json::String || !decode_utf8(body->string, macro.body)) continue;
                macros[std::move(key)] = std::move(macro);
            }
        }
        const auto& tex = arg.get("tex");
        if (tex.get("tags").kind == Json::String &&
            (tex.get("tags").string == "none" || tex.get("tags").string == "ams" || tex.get("tags").string == "all"))
            numbering.mode = tex.get("tags").string;
        if (tex.get("tagSide").kind == Json::String) numbering.left = tex.get("tagSide").string == "left";
        if (tex.get("tagIndent").kind == Json::String) {
            const auto& indent = tex.get("tagIndent").string;
            if (indent.size() > 2 && indent.substr(indent.size() - 2) == "em") {
                char* end = nullptr;
                float value = std::strtof(indent.c_str(), &end);
                if (end == indent.c_str() + indent.size() - 2 && std::isfinite(value) && value >= 0 && value <= 100)
                    numbering.gap = value;
            }
        }
        const auto& s = arg.get("svg");
        if (s.get("scale").kind == Json::Number && s.get("scale").number > 0 && s.get("scale").number <= 1000)
            scale = static_cast<float>(s.get("scale").number);
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        Json j;
        std::string id = "-1", type = "error", payload;
        if (!JsonReader(line).parse(j))
            payload = "JSON parse error";
        else {
            auto number = [&](const char* k) { return j.get(k).kind == Json::Number; };
            auto string = [&](const char* k) { return j.get(k).kind == Json::String; };
            bool valid = j.kind == Json::Object && number("version") && j.get("version").number == 5 && number("id") &&
                         number("em") && number("ex") && number("scale") && number("containerWidth") &&
                         number("lineWidth") && j.get("inline").kind == Json::Bool && string("payload") &&
                         string("from") && string("to") && j.get("to").string == "svg";
            if (!valid)
                payload = "JSON schema mismatch. Check version compatibility";
            else {
                std::ostringstream n;
                n.imbue(std::locale::classic());
                n.precision(17);
                n << j.get("id").number;
                id = n.str();
                if (j.get("from").string != "tex")
                    payload = "only tex is supported";
                else
                    try {
                        double request_scale = j.get("scale").number;
                        if (request_scale <= 0 || request_scale > 1000)
                            throw std::runtime_error("invalid scale");
                        if (j.get("reset_numbering").kind == Json::Bool && j.get("reset_numbering").boolean) {
                            numbering.count = 0;
                            if (j.get("reset_from").kind == Json::Number && j.get("reset_from").number >= 0 &&
                                j.get("reset_from").number < 1000000000)
                                numbering.count = int(j.get("reset_from").number);
                            numbering.labels.clear();
                        }
                        std::u32string chars;
                        if (!decode_utf8(j.get("payload").string, chars)) throw ParseError("formula is not valid UTF-8");
                        auto expanded = expand_macros(chars, macros);
                        auto trial_numbering = numbering;
                        auto numbered = trial_numbering.process(to_utf8(expanded), !j.get("inline").boolean);
                        if (!decode_utf8(numbered.text, chars)) throw ParseError("formula is not valid UTF-8");
                        Parsed parsed = parse(chars);
                        auto make_tag = [](const std::string& tag) {
                            std::u32string text;
                            if (!decode_utf8(tag, text)) throw ParseError("tag is not valid UTF-8");
                            return parse(text).nodes;
                        };
                        bool attached = false;
                        if (numbered.tags.size() > 1 && parsed.nodes.size() == 1) {
                            if (auto* matrix = std::get_if<node::Matrix>(&parsed.nodes[0].v)) {
                                for (const auto& tag : numbered.tags)
                                    matrix->row_tags.push_back(tag ? std::optional<Nodes>(make_tag(*tag)) : std::nullopt);
                                matrix->tags_left = numbered.left;
                                matrix->tag_gap = numbered.gap;
                                attached = true;
                            }
                        }
                        MBox b = lay.layout(parsed.nodes, !j.get("inline").boolean);
                        if (!attached && !numbered.tags.empty() && numbered.tags.front()) {
                            MBox tag = lay.layout(make_tag(*numbered.tags.front()), false);
                            if (numbered.left) {
                                MBox shifted;
                                shifted.place(tag, 0, 0);
                                shifted.place(b, tag.w + numbered.gap, 0);
                                shifted.w = tag.w + numbered.gap + b.w;
                                b = std::move(shifted);
                            } else {
                                const float x = b.w + numbered.gap;
                                b.place(tag, x, 0);
                                b.w = x + tag.w;
                            }
                        }
                        payload = svg(lay, b, scale * static_cast<float>(request_scale), "currentColor", kPreviewDarken);
                        numbering = std::move(trial_numbering);
                        type = "svg";
                    } catch (const std::exception& e) {
                        payload = e.what();
                    }
            }
        }

        std::cout << "{\"id\":" << id << ",\"type\":" << quote(type) << ",\"payload\":" << quote(payload) << "}\n"
                  << std::flush;
    }
    return 0;
}

int texcli_main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    bool display = true;
    float scale = 1, size = 16;
    std::string format = "svg", output, color, formula, latex_path, background;
    MacroTable file_macros;
    bool has_formula = false, protocol = false, check_only = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--version") {
            std::cout << "calligrus-tex " CALLIGRUS_VERSION "\n";
            return 0;
        }
        if (a == "--help") {
            std::cout << "Usage: calligrus-tex [--inline|--display] [--format svg|png] [-o "
                         "FILE] [--scale N] [--size PX] [--color #rrggbb] [FORMULA|-]\n    "
                         "   calligrus-tex --math-preview [JSON options...]\n"
                         "       calligrus-tex --latex-file FILE [--check] [-o FILE]\n";
            return 0;
        }
        if (a == "--math-preview") {
            protocol = true;
            break;
        }
        if (a == "--check")
            check_only = true;
        else if (a == "--inline")
            display = false;
        else if (a == "--display")
            display = true;
        else if (a == "-o" || a == "--format" || a == "--scale" || a == "--size" || a == "--color" || a == "--latex-file") {
            if (++i == argc) {
                std::cerr << "missing option value\n";
                return 1;
            }

            std::string v = argv[i];
            if (a == "-o")
                output = v;
            else if (a == "--format")
                format = v;
            else if (a == "--color")
                color = v;
            else if (a == "--latex-file")
                latex_path = v;
            else if (!numeric(v.c_str(), a == "--scale" ? scale : size)) {
                std::cerr << "invalid numeric option\n";
                return 1;
            }
        } else if ((a.size() > 1 && a[0] == '-') || has_formula) {
            std::cerr << "unknown option or extra formula: " << a << "\n";
            return 1;
        } else {
            formula = a;
            has_formula = true;
        }
    }
    if (!protocol) {
        if (check_only && latex_path.empty()) {
            std::cerr << "--check requires --latex-file\n";
            return 1;
        }
        if (output.size() >= 4) {
            auto ext = output.substr(output.size() - 4);
            if (ext == ".png")
                format = "png";
            else if (ext == ".svg")
                format = "svg";
        }
        if (format != "svg" && format != "png") {
            std::cerr << "invalid format\n";
            return 1;
        }
        if (!color.empty() &&
            (color.size() != 7 || color[0] != '#' ||
             !std::all_of(color.begin() + 1, color.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))) {
            std::cerr << "invalid color\n";
            return 1;
        }
    }
    try {
        std::vector<uint8_t> bytes = embedded_font();
        Font font;
        std::string error;
        if (!font.load(std::move(bytes), &error))
            throw std::runtime_error(error);
        Layouter lay(std::move(font));
        if (protocol)
            return preview(lay, argc, argv);
        if (!latex_path.empty()) {
            if (has_formula) throw std::runtime_error("--latex-file cannot be combined with a formula");
            std::ifstream input(fs::path(std::u8string(latex_path.begin(), latex_path.end())), std::ios::binary);
            if (!input) throw std::runtime_error("cannot open LaTeX file");
            std::string content((std::istreambuf_iterator<char>(input)), {});
            auto fragment = latex_fragment(content);
            formula = std::move(fragment.formula);
            display = fragment.display;
            file_macros = std::move(fragment.macros);
            if (color.empty()) color = fragment.foreground;
            background = fragment.background;
        } else if (!has_formula || formula == "-") {
            formula.assign(std::istreambuf_iterator<char>(std::cin), {});
        }
        MBox b = layout(lay, formula, display, &file_macros);
        if (check_only) return 0;
        std::ofstream file;
        std::ostream* out = &std::cout;
        if (!output.empty()) {
            file.open(fs::path(std::u8string(output.begin(), output.end())), std::ios::binary);
            if (!file)
                throw std::runtime_error("cannot open output file");
            out = &file;
        }
        if (format == "svg")
            *out << svg(lay, b, scale, color.empty() ? "currentColor" : color, 0, background);
        else {
            auto raster = rasterize(lay, b, size * scale);
            if (!raster)
                throw std::runtime_error("formula is too large to draw");
            unsigned rgb = 0;
            if (!color.empty())
                rgb = static_cast<unsigned>(std::stoul(color.substr(1), nullptr, 16));
            unsigned bg = background.empty() ? 0 : static_cast<unsigned>(std::stoul(background.substr(1), nullptr, 16));
            for (size_t i = 0; i < raster->rgba.size(); i += 4) {
                const unsigned alpha = raster->rgba[i + 3];
                for (unsigned channel = 0; channel < 3; ++channel) {
                    unsigned shift = 16 - channel * 8;
                    unsigned ink = (rgb >> shift) & 255;
                    unsigned paper = (bg >> shift) & 255;
                    raster->rgba[i + channel] = static_cast<uint8_t>(background.empty() ? ink :
                        (ink * alpha + paper * (255 - alpha) + 127) / 255);
                }
                if (!background.empty()) raster->rgba[i + 3] = 255;
            }
            if (!stbi_write_png_to_func(
                    [](void* ctx, void* data, int n) {
                        static_cast<std::ostream*>(ctx)->write(static_cast<const char*>(data), n);
                    },
                    out, static_cast<int>(raster->width), static_cast<int>(raster->height), 4, raster->rgba.data(),
                    static_cast<int>(raster->width * 4)))
                throw std::runtime_error("PNG encoding failed");
        }
        if (!*out)
            throw std::runtime_error("output write failed");
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}

#ifndef TEXCLI_TEST
#ifdef _WIN32
int wmain(int argc, wchar_t** wide_argv) {
    std::vector<std::string> utf8;
    std::vector<char*> argv;
    utf8.reserve(static_cast<size_t>(argc));
    argv.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        int len = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, nullptr, 0, nullptr, nullptr);
        if (len <= 0) {
            std::cerr << "invalid Unicode argument\n";
            return 1;
        }

        std::string value(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, value.data(), len, nullptr, nullptr);
        value.pop_back();
        utf8.push_back(std::move(value));
    }
    for (auto& value : utf8)
        argv.push_back(value.data());
    return texcli_main(argc, argv.data());
}
#else
int main(int argc, char** argv) { return texcli_main(argc, argv); }
#endif
#endif
