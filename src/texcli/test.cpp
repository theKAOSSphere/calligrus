#define TEXCLI_TEST
#include "main.cpp"

#include <cstdio>
static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << "\n";
        ++failures;
    }
}

int main() {
    std::vector<uint8_t> bytes = embedded_font();
    Font font;
    std::string error;
    if (!font.load(std::move(bytes), &error)) {
        std::cerr << error << "\n";
        return 1;
    }
    Layouter lay(std::move(font));
    auto box = layout(lay, "\\frac{x}{y}", true);
    auto image = svg(lay, box, 1, "currentColor");
    check(image.find("<svg xmlns=\"http://www.w3.org/2000/svg\"") != std::string::npos, "svg root");
    check(image.find("ex\"") != std::string::npos && image.find("vertical-align: -") != std::string::npos,
          "svg baseline");
    check(image.find("currentColor") != std::string::npos && image.find("<path") != std::string::npos &&
              image.find("<rect") != std::string::npos && image.find("<text") == std::string::npos,
          "svg outlines and rules");

    // 1 ex is the font's x-height (Latin Modern's is about 0.43 em), so a lone "x" is about 1 ex tall.
    const float xh = x_height(lay);
    check(xh > 0.40f && xh < 0.47f, "x-height of the maths font");
    std::string lone_x = svg(lay, layout(lay, "x", false), 1, "currentColor");
    const size_t h_at = lone_x.find("height=\"");
    const float x_ex = h_at == std::string::npos ? 0 : std::strtof(lone_x.c_str() + h_at + 8, nullptr);
    check(x_ex > 0.95f && x_ex < 1.1f, "a lone x is about 1 ex tall");

    auto png = rasterize(lay, box, 16);
    auto png2 = rasterize(lay, box, 32);
    check(png && png2 && png->width > 4 && png2->width > png->width && png2->height > png->height, "raster size");
    const std::string req =
        R"({"version":5,"id":42,"em":16,"ex":8,"scale":1,"inline":true,"containerWidth":100,"lineWidth":100,"payload":"x_1","from":"tex","to":"svg"})";
    std::string display = req;
    display.replace(display.find("true"), 4, "false");
    std::string badversion = req;
    badversion.replace(badversion.find(":5"), 2, ":4");
    std::string mathml = req;
    mathml.replace(mathml.find("tex\",\"to"), 3, "mathml");
    std::string badtex = req;
    badtex.replace(badtex.find("x_1"), 3, "{");
    std::istringstream input(req + "\n" + display + "\n" + badtex + "\nnot json\n" + badversion + "\n" + mathml + "\n");
    std::ostringstream output;
    auto* oldin = std::cin.rdbuf(input.rdbuf());
    auto* oldout = std::cout.rdbuf(output.rdbuf());
    char program[] = "test", option[] = "--math-preview";
    char* args[] = {program, option};
    preview(lay, 2, args);
    std::cin.rdbuf(oldin);
    std::cout.rdbuf(oldout);
    std::cin.clear();
    std::istringstream lines(output.str());
    std::string line;
    int n = 0;
    while (std::getline(lines, line)) {
        Json j;
        check(JsonReader(line).parse(j), "response JSON");
        if (n < 2) {
            check(j.get("id").number == 42 && j.get("type").string == "svg", "successful response");
            check(j.get("payload").string.find("stroke-linejoin=\"round\"") != std::string::npos,
                  "math-preview output is stem-darkened");
        }
        else
            check(j.get("type").string == "error", "error response");
        if (n == 3)
            check(j.get("payload").string == "JSON parse error", "bad JSON");
        if (n == 4)
            check(j.get("id").number == -1, "wrong version");
        if (n == 5)
            check(j.get("payload").string == "only tex is supported", "unsupported input");
        ++n;
    }
    check(n == 6, "one response per request");
    // Preconfigured optional arguments and definitions persist across protocol requests.
    {
        const auto request = [](int id, const std::string& formula) {
            return "{\"version\":5,\"id\":" + std::to_string(id) +
                ",\"em\":16,\"ex\":8,\"scale\":1,\"inline\":true,\"containerWidth\":100,"
                "\"lineWidth\":100,\"payload\":" + quote(formula) + ",\"from\":\"tex\",\"to\":\"svg\"}";
        };
        std::istringstream in(request(1, "\\ddx{x}") + "\n" + request(2, "\\newcommand{\\square}[1]{#1^2}") +
                              "\n" + request(3, "\\square{x}") + "\n" + request(4, "\\DeclareMathOperator{\\tr}{tr}") +
                              "\n" + request(5, "\\tr A") + "\n" + request(6, "\\operatorname{tr} A") + "\n");
        std::ostringstream out;
        auto* saved_in = std::cin.rdbuf(in.rdbuf());
        auto* saved_out = std::cout.rdbuf(out.rdbuf());
        char option_json[] = R"({"tex/macros":{"ddx":["\\frac{d#2}{d#1}",2,"t"]}})";
        char* preview_args[] = {program, option, option_json};
        preview(lay, 3, preview_args);
        std::cin.rdbuf(saved_in); std::cout.rdbuf(saved_out); std::cin.clear();
        std::istringstream replies(out.str());
        std::string reply;
        int id = 0;
        std::string declared_svg;
        while (std::getline(replies, reply)) {
            Json response;
            check(JsonReader(reply).parse(response) && response.get("type").string == "svg" &&
                  response.get("id").number == ++id, "preview macros and persistence");
            if (id == 5) declared_svg = response.get("payload").string;
            if (id == 6) check(!declared_svg.empty() && declared_svg == response.get("payload").string,
                               "preview declared operator matches operatorname");
        }
        check(id == 6, "preview macro response count");
    }
    // Numbering is kept per preview session, including references and resets.
    {
        Numbering numbering;
        auto unnumbered = numbering.process("x", true);
        check(!unnumbered.tags.front(), "none mode suppresses automatic tags");
        numbering.mode = "all";
        auto first = numbering.process("x\\label{first}", true);
        check(first.tags.front() && *first.tags.front() == "(1)", "all mode numbers displays");
        auto ref = numbering.process("\\eqref{first}+\\ref{first}", false);
        check(ref.text.find("(1)") != std::string::npos && ref.text.find("{1}") != std::string::npos,
              "references use earlier labels");
        auto suppressed = numbering.process("x\\notag", true);
        check(!suppressed.tags.front(), "notag suppresses automatic tag");
        auto tagged = numbering.process("x\\tag*{custom}", true);
        check(tagged.tags.front() && *tagged.tags.front() == "custom", "tag star omits parentheses");
        numbering.count = 5;
        numbering.labels.clear();
        check(*numbering.process("x", true).tags.front() == "(6)", "reset numbering offset");
        numbering.mode = "ams";
        check(!numbering.process("x", true).tags.front(), "ams does not number ordinary display");
        auto align = numbering.process("\\begin{align}a&=b\\\\c&=d\\nonumber\\\\e&=f\\end{align}", true);
        check(align.tags.size() == 3 && align.tags[0] && !align.tags[1] && align.tags[2], "ams numbers align rows");
        check(!numbering.process("\\begin{equation*}x\\end{equation*}", true).tags.front(), "starred environment");
    }
    // Exercise numbered display requests through the JSON stream, including reset and references.
    {
        const auto request = [](int id, const std::string& formula, const std::string& extra = "") {
            return "{\"version\":5,\"id\":" + std::to_string(id) +
                ",\"em\":16,\"ex\":8,\"scale\":1,\"inline\":false,\"containerWidth\":100,"
                "\"lineWidth\":100,\"payload\":" + quote(formula) + ",\"from\":\"tex\",\"to\":\"svg\"" + extra + "}";
        };
        auto run = [&](const std::string& mode) {
            std::string config = "{\"tex\":{\"tags\":" + quote(mode) + "}}";
            std::istringstream in(request(1, "x\\label{a}") + "\n" + request(2, "\\eqref{a}") + "\n" +
                                  request(3, "\\begin{align}a&=b\\\\c&=d\\notag\\end{align}") + "\n" +
                                  request(4, "x", ",\"reset_numbering\":true,\"reset_from\":4") + "\n");
            std::ostringstream out;
            auto* saved_in = std::cin.rdbuf(in.rdbuf()); auto* saved_out = std::cout.rdbuf(out.rdbuf());
            char* preview_args[] = {program, option, config.data()};
            preview(lay, 3, preview_args);
            std::cin.rdbuf(saved_in); std::cout.rdbuf(saved_out); std::cin.clear();
            std::istringstream replies(out.str()); std::string line; int n = 0;
            while (std::getline(replies, line)) {
                Json response;
                check(JsonReader(line).parse(response) && response.get("type").string == "svg" &&
                      response.get("id").number == ++n, "numbered protocol response");
            }
            check(n == 4, "numbered protocol response count");
        };
        run("none"); run("ams"); run("all");
    }
    // Org emits a preamble, foreground/background definitions and a wrapped fragment.
    {
        auto fragment = latex_fragment("\\documentclass{article}\n\\newcommand{\\sq}[1]{#1^2}\n\\DeclareMathOperator{\\tr}{tr}\n"
            "\\begin{document}\\definecolor{fg}{rgb}{1,0,0}\\definecolor{bg}{rgb}{1,1,1}"
            "\\pagecolor{bg}{\\color{fg} $\\sq{x}$}\\end{document}");
        check(!fragment.display && fragment.foreground == "#ff0000" && fragment.background == "#ffffff",
              "Org fragment and colors");
        check(texmath::expand_macros(U"\\sq{x}", fragment.macros) == U"x^2", "Org preamble macro");
        check(texmath::expand_macros(U"\\tr A", fragment.macros) == U"\\operatorname{tr} A", "Org preamble operator");
        auto display_fragment = latex_fragment("\\begin{document}\\[x+1\\]\\end{document}");
        check(display_fragment.display && display_fragment.formula == "x+1", "Org display delimiter");
        try {
            (void)latex_fragment("\\begin{document}$x\\end{document}");
            check(false, "unclosed Org fragment accepted");
        } catch (const texmath::ParseError&) {}
    }
    // Exercise argument parsing and the PNG encoder through the same entry point.
    auto invoke = [](std::vector<std::string> args) {
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        std::ostringstream out, err;
        auto* previous_out = std::cout.rdbuf(out.rdbuf());
        auto* previous_err = std::cerr.rdbuf(err.rdbuf());
        int status = texcli_main(static_cast<int>(argv.size()), argv.data());
        std::cout.rdbuf(previous_out);
        std::cerr.rdbuf(previous_err);
        return std::pair<int, std::string>(status, out.str());
    };
    auto help = invoke({"calligrus-tex", "--help"});
    check(help.first == 0 && help.second.find("--format") != std::string::npos, "CLI help");
    auto invalid = invoke({"calligrus-tex", "--format", "bad", "x"});
    check(invalid.first != 0, "CLI invalid format");
    auto picture = invoke({"calligrus-tex", "--format", "png", "--size", "32", "x"});
    check(picture.first == 0 && picture.second.size() > 24 &&
              picture.second.substr(0, 8) == std::string("\x89PNG\r\n\x1a\n", 8),
          "PNG output");
    const std::string fixture = std::string(TEXCLI_TEST_SOURCE_DIR) + "/src/texcli/test-operator.tex";
    auto file_check = invoke({"calligrus-tex", "--latex-file", fixture, "--check"});
    check(file_check.first == 0 && file_check.second.empty(), "Org operator check writes nothing");
    auto file_operator = invoke({"calligrus-tex", "--latex-file", fixture});
    auto direct_operator = invoke({"calligrus-tex", "--inline", "\\operatorname{tr} A"});
    check(file_operator.first == 0 && file_operator.second == direct_operator.second,
          "Org preamble operator matches direct operatorname");
    auto vector = invoke({"calligrus-tex", "x"});
    check(vector.first == 0 && vector.second.find("<svg") != std::string::npos, "CLI SVG output");
    check(vector.second.find("stroke-linejoin") == std::string::npos, "CLI SVG draws the font undarkened");
    float value = 0;
    check(numeric("1.5", value) && !numeric("-1", value) && !numeric("abc", value), "numeric options");
    std::cout << (failures ? "FAIL" : "PASS") << " calligrus-tex-test\n";
    return failures ? 1 : 0;
}
