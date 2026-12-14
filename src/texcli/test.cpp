#define TEXCLI_TEST
#include "../latex/text_draw.h"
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

    // ----- 0.8.0: alignat and \let in calligrus-tex -----
    {
        Numbering num;
        num.mode = "ams";
        auto at = num.process("\\begin{alignat}{2}a&=b&c&=d\\\\e&=f&g&=h\\notag\\end{alignat}", true);
        check(at.tags.size() == 2 && at.tags[0] && *at.tags[0] == "(1)" && !at.tags[1], "alignat row numbering");
        check(!num.process("\\begin{alignat*}{2}a&=b\\end{alignat*}", true).tags.front(), "alignat* unnumbered");
        auto at_svg = invoke({"calligrus-tex", "\\begin{alignat}{2}a&=b&c&=d\\end{alignat}"});
        check(at_svg.first == 0 && at_svg.second.find("<svg") != std::string::npos, "CLI alignat renders");
        auto let_svg = invoke({"calligrus-tex", "\\let\\oldfrac\\frac\\renewcommand{\\frac}[2]{#1+#2}\\oldfrac{a}{b}"});
        auto ref_svg = invoke({"calligrus-tex", "\\frac{a}{b}"});
        check(let_svg.first == 0 && let_svg.second == ref_svg.second, "CLI \\let preserves builtin \\frac");
    }

    // ----- 0.8.0: LaTeX text-mode reader -----
    {
        latex::PreambleState pre;
        latex::parse_preamble("\\newcommand{\\hi}[1]{Hello #1}\n\\let\\oldhi\\hi", pre);
        latex::TextReadOptions opts;
        opts.preamble = &pre;
        auto spans = latex::read_text("\\textbf{Bold} \\textit{It} {\\bfseries\\itshape BI} \\texttt{mono} "
                                      "\\textsc{Sc} \\underline{ul} -- --- ``q'' `s' a~b \\%\\&\\$\\#\\_\\{\\}\\textbackslash "
                                      "\\'e \\\"o \\ldots \\LaTeX \\TeX \\hi{World} \\foo[o]{a}{b} \\bar % comment\n",
                                      opts);
        std::u32string flat;
        bool has_bold = false, has_italic = false, has_bi = false, has_mono = false, has_sc = false, has_ul = false,
             has_nbsp = false;
        for (const auto& sp : spans) {
            if (sp.kind == latex::TextSpan::Kind::Text) flat += sp.text;
            if (sp.style == latex::TextStyle::Bold) has_bold = true;
            if (sp.style == latex::TextStyle::Italic) has_italic = true;
            if (sp.style == latex::TextStyle::BoldItalic) has_bi = true;
            if (sp.style == latex::TextStyle::Mono) has_mono = true;
            if (sp.style == latex::TextStyle::SmallCaps) has_sc = true;
            if (sp.underline) has_ul = true;
            if (sp.kind == latex::TextSpan::Kind::Space && sp.nbsp) has_nbsp = true;
        }
        check(has_bold && has_italic && has_bi && has_mono && has_sc && has_ul && has_nbsp, "text reader styles and nbsp");
        check(flat.find(U"\u2013") != std::u32string::npos && flat.find(U"\u2014") != std::u32string::npos, "en/em dashes");
        check(flat.find(U"\u201C") != std::u32string::npos && flat.find(U"\u201D") != std::u32string::npos, "double quotes");
        check(flat.find(U"\u2018") != std::u32string::npos && flat.find(U"\u2019") != std::u32string::npos, "single quotes");
        check(flat.find(U"%&$#_{}\\") != std::u32string::npos, "escaped specials");
        check(flat.find(U"\u00E9") != std::u32string::npos && flat.find(U"\u00F6") != std::u32string::npos, "accents");
        check(flat.find(U"\u2026") != std::u32string::npos && flat.find(U"LaTeX") != std::u32string::npos, "ldots and LaTeX");
        check(flat.find(U"Hello World") != std::u32string::npos, "macro expansion in text");
        check(flat.find(U"a b") != std::u32string::npos && flat.find(U"foo") == std::u32string::npos &&
                  flat.find(U"bar") == std::u32string::npos && flat.find(U"comment") == std::u32string::npos,
              "unknown commands keep args and drop names, comments stripped");

        // Spec principle 2: unknown environments keep content and never print their names or arguments.
        auto env_spans = latex::read_text("\\begin{myenv}[opt] kept content \\end{myenv} "
                                          "\\begin{tabular}{cc} cell1 & cell2 \\end{tabular} "
                                          "\\begin{comment} secret \\end{comment}",
                                          opts);
        std::u32string env_flat;
        for (const auto& sp : env_spans) {
            if (sp.kind == latex::TextSpan::Kind::Text) env_flat += sp.text;
        }
        check(env_flat.find(U"kept content") != std::u32string::npos &&
                  env_flat.find(U"myenv") == std::u32string::npos &&
                  env_flat.find(U"opt") == std::u32string::npos &&
                  env_flat.find(U"tabular") == std::u32string::npos &&
                  env_flat.find(U"cc") == std::u32string::npos &&
                  env_flat.find(U"secret") == std::u32string::npos,
              "unknown environments and comment environment never leak names/args/hidden text");

        // Nested tabular, \makecell, \shortstack inside table cells.
        {
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &pre, 45.5244f, &tc, &ac, &lbls};
            auto b_nested = latex::render_environment(
                "\\begin{tabular}{lcc}"
                "a & \\begin{tabular}{c} inner \\\\ cell \\end{tabular} & "
                "\\begin{tabular}[c]{@{}c@{}}line1\\\\line2\\end{tabular} \\\\"
                "\\makecell[l]{mc1\\\\mc2} & \\shortstack[r]{ss1\\\\ss2} & ok \\\\"
                "\\end{tabular}",
                rctx);
            check(b_nested.w > 2.0f && b_nested.h > 3.0f, "nested tabular, makecell, and shortstack render");
        }

        // Bold colon synthetic emboldening produces more glyph items than plain colon.
        {
            auto plain_c = latex::layout_inline(lay, latex::read_text(":"), nullptr);
            auto bold_c = latex::layout_inline(lay, latex::read_text("\\textbf{:}"), nullptr);
            check(bold_c.items.size() > plain_c.items.size() && bold_c.w > plain_c.w,
                  "bold colon is synthetically emboldened");
        }

        // Table caption wraps at text_width_em (1-line centred, multi-line wider than narrow table).
        {
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &pre, 30.0f, &tc, &ac, &lbls};
            auto b_short = latex::render_environment(
                "\\begin{table}\\caption{Short}\\begin{tabular}{cc}a&b\\end{tabular}\\end{table}", rctx);
            auto b_long = latex::render_environment(
                "\\begin{table}\\caption{This is a much longer table caption that wraps at the configured text width rather than the narrow tabular width.}"
                "\\begin{tabular}{cc}a&b\\end{tabular}\\end{table}",
                rctx);
            check(b_long.w > b_short.w && b_long.w <= 30.5f && b_long.h > b_short.h,
                  "table caption wraps at text width");
        }

        // ----- 0.8.0 round 2: Preamble width resolution (classes, twocolumn, geometry, setlength, floats) -----
        {
            auto approx = [](float a, float b, float eps = 1.0f) { return std::abs(a - b) <= eps; };
            auto parse_pre = [](const std::string& src) {
                latex::PreambleState p;
                latex::parse_preamble(src, p);
                return p;
            };

            auto p_art10 = parse_pre("\\documentclass{article}");
            check(p_art10.layout.known && approx(p_art10.layout.textwidth_pt, 345.0f) &&
                      approx(p_art10.layout.columnwidth_pt, 345.0f),
                  "article 10pt letterpaper = 345pt");
            auto p_art11 = parse_pre("\\documentclass[11pt,a4paper]{article}");
            check(approx(p_art11.layout.textwidth_pt, 360.0f), "article 11pt a4paper = 360pt");
            auto p_art12 = parse_pre("\\documentclass[12pt]{report}");
            check(approx(p_art12.layout.textwidth_pt, 390.0f), "report 12pt = 390pt");
            auto p_art2c = parse_pre("\\documentclass[twocolumn]{article}");
            check(p_art2c.layout.twocolumn && approx(p_art2c.layout.textwidth_pt, 469.755f) &&
                      approx(p_art2c.layout.columnwidth_pt, 229.88f),
                  "article twocolumn letterpaper");
            auto p_art2c_a4 = parse_pre("\\documentclass[twocolumn,a4paper]{book}");
            check(approx(p_art2c_a4.layout.textwidth_pt, 452.968f) && approx(p_art2c_a4.layout.columnwidth_pt, 221.48f),
                  "book twocolumn a4paper");

            auto p_ieee = parse_pre("\\documentclass[conference]{IEEEtran}");
            check(p_ieee.layout.twocolumn && approx(p_ieee.layout.textwidth_pt, 516.0f) &&
                      approx(p_ieee.layout.columnwidth_pt, 252.0f),
                  "IEEEtran conference 43pc / 21pc");
            auto p_ieee_1c = parse_pre("\\documentclass[journal,onecolumn]{IEEEtran}");
            check(!p_ieee_1c.layout.twocolumn && approx(p_ieee_1c.layout.columnwidth_pt, 516.0f),
                  "IEEEtran onecolumn");
            auto p_acm = parse_pre("\\documentclass[sigconf]{acmart}");
            check(p_acm.layout.twocolumn && approx(p_acm.layout.textwidth_pt, 506.3f) &&
                      approx(p_acm.layout.columnwidth_pt, 241.15f),
                  "acmart sigconf");
            auto p_acms = parse_pre("\\documentclass[acmsmall]{acmart}");
            check(!p_acms.layout.twocolumn && approx(p_acms.layout.textwidth_pt, 395.82f), "acmart acmsmall");
            auto p_llncs = parse_pre("\\documentclass{llncs}");
            check(approx(p_llncs.layout.textwidth_pt, 347.12f), "llncs 12.2cm");
            auto p_els5 = parse_pre("\\documentclass[5p]{elsarticle}");
            check(p_els5.layout.twocolumn && approx(p_els5.layout.textwidth_pt, 522.0f) &&
                      approx(p_els5.layout.columnwidth_pt, 252.0f),
                  "elsarticle 5p");
            auto p_rev = parse_pre("\\documentclass[reprint]{revtex4-2}");
            check(p_rev.layout.twocolumn && approx(p_rev.layout.textwidth_pt, 510.0f) &&
                      approx(p_rev.layout.columnwidth_pt, 246.0f),
                  "revtex4-2 reprint");
            auto p_ams = parse_pre("\\documentclass{amsart}");
            check(approx(p_ams.layout.textwidth_pt, 360.0f), "amsart 30pc");

            auto p_geo1 = parse_pre("\\documentclass{article}\n\\usepackage[a4paper,margin=2cm]{geometry}");
            check(approx(p_geo1.layout.textwidth_pt, 597.508f - 4.0f * 28.45275f), "geometry a4paper margin=2cm");
            auto p_geo2 = parse_pre("\\documentclass{article}\n\\usepackage{geometry}\n\\geometry{left=1in,right=1.5in}");
            check(approx(p_geo2.layout.textwidth_pt, 614.295f - 2.5f * 72.27f), "geometry left/right");
            auto p_geo3 = parse_pre("\\documentclass{article}\n\\usepackage[textwidth=14cm]{geometry}");
            check(approx(p_geo3.layout.textwidth_pt, 14.0f * 28.45275f), "geometry textwidth=14cm");
            auto p_geo4 = parse_pre("\\documentclass{article}\n\\usepackage[hscale=0.8]{geometry}");
            check(approx(p_geo4.layout.textwidth_pt, 614.295f * 0.8f), "geometry hscale=0.8");
            auto p_len = parse_pre("\\documentclass{article}\n\\setlength{\\textwidth}{400pt}\n\\addtolength{\\textwidth}{20pt}");
            check(approx(p_len.layout.textwidth_pt, 420.0f), "setlength + addtolength textwidth");

            // Starred float (table*) uses \textwidth, normal float (table) uses \columnwidth in twocolumn docs.
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &p_ieee, 45.5244f, &tc, &ac, &lbls, false};
            std::string long_cap =
                "A caption long enough to exceed a single IEEEtran column width of twenty-one picas comfortably in Times.";
            auto b_col = latex::render_environment(
                "\\begin{table}\\caption{" + long_cap + "}\\begin{tabular}{cc}a&b\\end{tabular}\\end{table}", rctx);
            auto b_star = latex::render_environment(
                "\\begin{table*}\\caption{" + long_cap + "}\\begin{tabular}{cc}a&b\\end{tabular}\\end{table*}", rctx);
            check(b_star.w > b_col.w + 5.0f && b_col.w <= p_ieee.layout.columnwidth_em() + 0.5f,
                  "table uses columnwidth while table* uses textwidth");
        }

        // ----- 0.8.0 round 2: Outer vertical rules and \multicolumn border overrides -----
        {
            auto count_vrules = [](const texmath::MBox& b) {
                int n = 0;
                for (const auto& it : b.items) {
                    if (const auto* r = std::get_if<texmath::RuleItem>(&it)) {
                        if (r->h > r->w * 2.0f) ++n;
                    }
                }
                return n;
            };
            auto has_outer_vrules = [](const texmath::MBox& b) {
                bool has_left = false, has_right = false;
                for (const auto& it : b.items) {
                    if (const auto* r = std::get_if<texmath::RuleItem>(&it)) {
                        if (r->h > r->w * 2.0f) {
                            if (r->x >= -1e-4f && r->x <= 0.1f) has_left = true;
                            if (r->x + r->w >= b.w - 0.1f && r->x + r->w <= b.w + 1e-4f) has_right = true;
                        }
                    }
                }
                return has_left && has_right;
            };
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &pre, 45.5244f, &tc, &ac, &lbls};

            auto b_gt = latex::render_environment(
                "\\begin{tabular}{|>{\\centering\\arraybackslash}p{2.5cm}|>{$}c<{$}|r|} \\hline a & b & c \\\\ \\hline \\end{tabular}",
                rctx);
            check(count_vrules(b_gt) == 4 && has_outer_vrules(b_gt), "outer vrules with >{}, p{}, <{}");

            auto b_at = latex::render_environment(
                "\\begin{tabular}{|@{}l@{}|@{}r@{}|} \\hline a & b \\\\ \\hline \\end{tabular}", rctx);
            check(count_vrules(b_at) == 3 && has_outer_vrules(b_at), "outer vrules with @{}");

            auto b_dbl = latex::render_environment(
                "\\begin{tabular}{||l||r||} \\hline a & b \\\\ \\hline \\end{tabular}", rctx);
            check(count_vrules(b_dbl) == 6 && has_outer_vrules(b_dbl), "double outer vrules ||");

            auto b_rep = latex::render_environment(
                "\\begin{tabular}{|*{3}{c|}} \\hline a & b & c \\\\ \\hline \\end{tabular}", rctx);
            check(count_vrules(b_rep) == 4 && has_outer_vrules(b_rep), "outer vrules with |*{3}{c|}");

            // Full-grid table whose header removes outer borders via \multicolumn{1}{c|} and \multicolumn{1}{c}.
            auto b_mc = latex::render_environment(
                "\\begin{tabular}{|l|c|r|} \\hline "
                "\\multicolumn{1}{c|}{H1} & \\multicolumn{1}{c|}{H2} & \\multicolumn{1}{c}{H3} \\\\ \\hline "
                "a & b & c \\\\ \\hline \\end{tabular}",
                rctx);
            // Row 0 has 2 inner vrules (outer left/right removed); row 1 has 4 vrules -> 6 total.
            check(count_vrules(b_mc) == 6, "multicolumn border override removes omitted outer borders");

            // Adding borders with \multicolumn{1}{|c|}{x} on a borderless table.
            auto b_mc_add = latex::render_environment(
                "\\begin{tabular}{ccc} \\multicolumn{1}{|c|}{x} & y & z \\\\ \\end{tabular}", rctx);
            check(count_vrules(b_mc_add) == 2, "multicolumn {|c|} adds left and right borders");
        }

        // ----- 0.8.0 round 3: algorithm2e \SetKwInOut monotonic \inoutsize vs \SetKwInput -----
        {
            // Preamble declares Input, Output, Parameters -> algo using only Input & Output still uses Parameters' width.
            latex::PreambleState p_io;
            latex::parse_preamble("\\SetKwInOut{Input}{Input}\n\\SetKwInOut{Output}{Output}\n"
                                  "\\SetKwInOut{Params}{Parameters}\n\\SetKwInput{MyIn}{VeryVeryLongInputLabel}",
                                  p_io);
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &p_io, 45.5244f, &tc, &ac, &lbls};

            // Measure x of 'x' glyph in \Input{x} vs \Output{x} (must match, and reflect Parameters:, not MyIn).
            auto b_io = latex::render_environment(
                "\\begin{algorithm}\\Input{$x$}\\Output{$y$}\\end{algorithm}", rctx);
            auto b_no_params = [&]() {
                latex::PreambleState p2;
                latex::parse_preamble("\\SetKwInOut{Input}{Input}\n\\SetKwInOut{Output}{Output}", p2);
                int t2 = 0, a2 = 0;
                std::map<std::string, std::string> l2;
                latex::RenderContext r2{lay, &p2, 45.5244f, &t2, &a2, &l2};
                return latex::render_environment("\\begin{algorithm}\\Input{$x$}\\Output{$y$}\\end{algorithm}", r2);
            }();
            // With Parameters declared in preamble, the rightmost glyph x of \Input{$x$} is pushed further right.
            auto max_glyph_x = [](const texmath::MBox& b) {
                float mx = 0.0f;
                for (const auto& it : b.items) {
                    if (const auto* g = std::get_if<texmath::GlyphItem>(&it)) mx = std::max(mx, g->x);
                }
                return mx;
            };
            check(max_glyph_x(b_io) > max_glyph_x(b_no_params) + 1.0f,
                  "preamble SetKwInOut widest label sizes inout column in earlier algorithms");

            // Body \SetKwInOut grows \inoutsize and persists in session PreambleState for subsequent algorithms.
            latex::PreambleState p_sess;
            latex::parse_preamble("\\SetKwInOut{Input}{Input}", p_sess);
            latex::RenderContext rsess{lay, &p_sess, 45.5244f, &tc, &ac, &lbls};
            auto b_before = latex::render_environment("\\begin{algorithm}\\Input{$x$}\\end{algorithm}", rsess);
            (void)latex::render_environment(
                "\\begin{algorithm}\\SetKwInOut{Wide}{SuperWideConfiguration}\\Input{$x$}\\end{algorithm}", rsess);
            auto b_after = latex::render_environment("\\begin{algorithm}\\Input{$x$}\\end{algorithm}", rsess);
            check(max_glyph_x(b_after) > max_glyph_x(b_before) + 5.0f,
                  "body SetKwInOut grows inoutsize and persists across session algorithms");

            // \SetKwInput (\KwIn / \KwOut / custom) does not grow \inoutsize and is not aligned to it.
            latex::PreambleState p_in;
            latex::parse_preamble("\\SetKwInOut{Input}{Input}\n\\SetKwInput{BigIn}{EnormousUnalignedInputLabel}", p_in);
            latex::RenderContext rin{lay, &p_in, 45.5244f, &tc, &ac, &lbls};
            auto b_kwin = latex::render_environment("\\begin{algorithm}\\Input{$x$}\\end{algorithm}", rin);
            check(std::abs(max_glyph_x(b_kwin) - max_glyph_x(b_before)) < 0.05f,
                  "SetKwInput does not affect SetKwInOut inoutsize");

            // A wrapped KwInOut entry followed by another entry: TeX applies \baselineskip between every pair of
            // consecutive lines (each wrapped line is its own hbox), so all baseline gaps equal the class baselineskip.
            latex::PreambleState p_wrap;
            latex::parse_preamble("\\SetKwInOut{Input}{Input}\n\\SetKwInOut{Output}{Output}", p_wrap);
            latex::RenderContext rwrap{lay, &p_wrap, 14.0f, &tc, &ac, &lbls};
            auto b_wrap = latex::render_environment(
                "\\begin{algorithm}\\Input{alpha beta gamma delta epsilon zeta eta theta iota kappa}"
                "\\Output{result}\\end{algorithm}",
                rwrap);
            std::vector<float> bases;
            for (const auto& it : b_wrap.items) {
                if (const auto* g = std::get_if<texmath::GlyphItem>(&it)) {
                    bool seen = false;
                    for (float v : bases) seen = seen || std::abs(v - g->y) < 0.05f;  // fake-bold copies sit 0.022em off
                    if (!seen) bases.push_back(g->y);
                }
            }
            std::sort(bases.begin(), bases.end(), std::greater<float>());
            bool wrap_ok = bases.size() >= 3;  // wrapped Input lines + Output
            for (size_t i = 1; wrap_ok && i < bases.size(); ++i) {
                wrap_ok = std::abs((bases[i - 1] - bases[i]) - 1.2f) < 0.02f;
            }
            check(wrap_ok, "wrapped KwInOut entry: baseline gap to next entry equals baselineskip");
        }

        // ----- 0.8.0 Emacs-pass fixes: adjustbox/resizebox/scalebox, tabcolsep/arraystretch, nllabel, .aux -----
        {
            latex::PreambleState p;
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &p, 20.0f, &tc, &ac, &lbls, true};

            // adjustbox max width=\linewidth scales a wide table down to <= 20em.
            auto b_wide = latex::render_environment(
                "\\begin{table}\\caption{Wide}\\begin{tabular}{@{}lcccccc@{}}"
                "Model & MetricA & MetricB & MetricC & MetricD & MetricE & MetricF\\\\"
                "LongModelName & 0.839 & 0.854 & 0.847 & 0.831 & 11.2 & 28.5\\\\\\end{tabular}\\end{table}",
                rctx);
            auto b_adj = latex::render_environment(
                "\\begin{table}\\caption{Wide}\\centering\\footnotesize\\setlength{\\tabcolsep}{3pt}"
                "\\begin{adjustbox}{max width=\\linewidth}\\begin{tabular}{@{}lcccccc@{}}"
                "Model & MetricA & MetricB & MetricC & MetricD & MetricE & MetricF\\\\"
                "LongModelName & 0.839 & 0.854 & 0.847 & 0.831 & 11.2 & 28.5\\\\\\end{tabular}\\end{adjustbox}\\end{table}",
                rctx);
            check(b_adj.h > 2.5f && b_adj.w <= 20.5f && b_adj.w < b_wide.w,
                  "adjustbox max width scales table down instead of dropping it");

            // \resizebox{10em}{!}{...} and \scalebox{0.5}{...} scale genuinely.
            auto b_nat = latex::render_environment("\\begin{tabular}{cc}Alpha & Beta\\\\\\end{tabular}", rctx);
            auto b_res = latex::render_environment(
                "\\resizebox{10em}{!}{\\begin{tabular}{cc}Alpha & Beta\\\\\\end{tabular}}", rctx);
            auto b_sc = latex::render_environment(
                "\\scalebox{0.5}{\\begin{tabular}{cc}Alpha & Beta\\\\\\end{tabular}}", rctx);
            check(std::abs(b_res.w - 10.0f) < 0.2f, "resizebox scales to exact width");
            check(std::abs(b_sc.w - b_nat.w * 0.5f) < 0.2f, "scalebox 0.5 halves width");

            // \renewcommand{\arraystretch}{1.6} increases table height.
            auto b_str = latex::render_environment(
                "\\begin{table}\\renewcommand{\\arraystretch}{1.6}\\begin{tabular}{cc}a&b\\\\c&d\\\\\\end{tabular}\\end{table}",
                rctx);
            auto b_nostr = latex::render_environment(
                "\\begin{table}\\begin{tabular}{cc}a&b\\\\c&d\\\\\\end{tabular}\\end{table}", rctx);
            check(b_str.h > b_nostr.h + 0.5f, "arraystretch increases row height");

            // algorithm2e: \SetAlgoLined \SetAlgoNoEnd \caption \label \footnotesize before \KwIn + \nllabel + \begingroup
            auto b_alg = latex::render_environment(
                "\\begingroup\\begin{algorithm}[H]\\SetAlgoLined\\SetAlgoNoEnd\\caption{Filter}\\label{alg:f}"
                "\\footnotesize\\KwIn{$I$}$G\\leftarrow I$\\;\\nllabel{al:g}$E\\leftarrow G$\\;\\nllabel{al:e}"
                "\\end{algorithm}\\endgroup",
                rctx);
            check(b_alg.w > 1.0f && b_alg.h > 2.0f, "begingroup + footnotesize + nllabel algorithm renders");
            check(lbls["al:g"] == "1" && lbls["al:e"] == "2",
                  "footnotesize does not create empty line 1 and nllabel records exact line numbers");

            // .aux \newlabel parsing (plain, hyperref 5-field, cleveref @cref) + \ref/\eqref/\autoref/\cref/\Cref.
            latex::PreambleState paux;
            latex::parse_preamble(
                "\\newlabel{sec:intro}{{IV-B}{3}{Intro}{section.4.2}{}}\n"
                "\\newlabel{tab:res}{{2}{5}}\n"
                "\\newlabel{eq:loss}{{3}{4}{Loss}{equation.3}{}}\n"
                "\\newlabel{alg:f@cref}{{[algorithm][7][0]7}{9}}\n",
                paux);
            check(paux.aux_labels["sec:intro"].num == "IV-B" && paux.aux_labels["sec:intro"].type == "section",
                  "hyperref 5-field newlabel parsed");
            check(paux.aux_labels["tab:res"].num == "2", "plain 2-field newlabel parsed");
            check(paux.aux_labels["alg:f"].num == "7" && paux.aux_labels["alg:f"].type == "algorithm",
                  "cleveref @cref newlabel parsed");

            latex::TextReadOptions topts;
            topts.preamble = &paux;
            topts.labels = &lbls;  // session has alg:f = 1, but .aux has alg:f = 7 -> .aux must win!
            auto rsp = latex::read_text("\\ref{sec:intro} \\eqref{eq:loss} \\autoref{sec:intro} \\cref{alg:f} \\Cref{tab:res} \\ref{al:e}",
                                        topts);
            std::u32string rflat;
            for (const auto& sp : rsp) {
                if (sp.kind == latex::TextSpan::Kind::Text) rflat += sp.text;
            }
            check(rflat.find(U"IV-B") != std::u32string::npos &&
                      rflat.find(U"(3)") != std::u32string::npos &&
                      rflat.find(U"Section IV-B") != std::u32string::npos &&
                      rflat.find(U"algorithm 7") != std::u32string::npos &&
                      rflat.find(U"Table 2") != std::u32string::npos &&
                      rflat.find(U"2") != std::u32string::npos,
                  "aux labels win over session and resolve ref/eqref/autoref/cref/Cref");
        }
    }

    // ----- 0.8.0: Routing, tables, algorithms, preamble, counters, labels -----
    {
        check(latex::is_text_environment("tabular") && latex::is_text_environment("tabular*") &&
                  latex::is_text_environment("tabularx") && latex::is_text_environment("table") &&
                  latex::is_text_environment("table*") && latex::is_text_environment("algorithm") &&
                  latex::is_text_environment("algorithm*") && latex::is_text_environment("algorithm2e") &&
                  latex::is_text_environment("procedure") && latex::is_text_environment("function") &&
                  latex::is_text_environment("algorithmic"),
              "all text environments routed");
        check(!latex::is_text_environment("align") && !latex::is_text_environment("alignat") &&
                  !latex::is_text_environment("equation") && !latex::is_text_environment("array"),
              "math environments stay on math engine");

        const std::string paper = std::string(TEXCLI_TEST_SOURCE_DIR) + "/spec/tests/latex/paper.tex";
        auto tab_cli = invoke({"calligrus-tex", "--preamble", paper, "--text-width", "14cm",
                               "\\begin{tabular}{@{}l|cr@{}}\\toprule A & \\multicolumn{2}{c}{B}\\\\"
                               "\\cmidrule(lr){2-3} $x$ & 1 & 2\\\\[2pt]\\bottomrule\\end{tabular}"});
        check(tab_cli.first == 0 && tab_cli.second.find("<svg") != std::string::npos &&
                  tab_cli.second.find("<rect") != std::string::npos && tab_cli.second.find("<path") != std::string::npos,
              "CLI tabular with booktabs, multicolumn, cmidrule, preamble");

        auto tabx_cli = invoke({"calligrus-tex", "--text-width", "12cm",
                                "\\begin{tabularx}{\\linewidth}{lX}\\hline Key & A longer wrapping cell text in an X column.\\\\\\hline\\end{tabularx}"});
        check(tabx_cli.first == 0 && tabx_cli.second.find("<svg") != std::string::npos, "CLI tabularx wraps X column");

        auto algo2e_cli = invoke({"calligrus-tex", "--preamble", paper,
                                  "\\begin{algorithm}[H]\\caption{Test}\\Input{$x$}\\Output{$y$}"
                                  "\\eIf{$x>0$}{$y\\leftarrow \\ExtractMin{x}$\\;}{\\KwRet{$0$}\\;}\\end{algorithm}"});
        check(algo2e_cli.first == 0 && algo2e_cli.second.find("<svg") != std::string::npos &&
                  algo2e_cli.second.find("<rect") != std::string::npos,
              "CLI algorithm2e with preamble options and SetKw");

        // Plain algorithm2e (without ruled/vlined) gets "end if" keywords
        {
            latex::PreambleState plain_pre;
            latex::parse_preamble("\\usepackage{algorithm2e}", plain_pre);
            check(!plain_pre.algo2e.ruled && !plain_pre.algo2e.vlined && !plain_pre.algo2e.linesnumbered,
                  "plain algorithm2e options parsed");
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &plain_pre, 45.5244f, &tc, &ac, &lbls};
            auto box_plain = latex::render_environment(
                "\\begin{algorithm}\\caption{Plain}\\If{$x>0$}{$y\\leftarrow 1$\\;}\\end{algorithm}", rctx);
            check(box_plain.w > 1.0f && box_plain.h > 2.0f && ac == 1, "plain algorithm2e renders and increments counter");
        }

        // algpseudocode (with and without noend) and old algorithmic
        {
            latex::PreambleState ps_pre;
            latex::parse_preamble("\\usepackage{algpseudocode}\n\\renewcommand{\\algorithmicrequire}{\\textbf{In:}}", ps_pre);
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &ps_pre, 45.5244f, &tc, &ac, &lbls};
            auto b1 = latex::render_environment(
                "\\begin{algorithm}\\caption{Pseudo}\\begin{algorithmic}[1]\\Require $n$\\If{$n>0$}\\State \\Call{Foo}{$n$}\\Comment{ok}\\EndIf\\end{algorithmic}\\end{algorithm}",
                rctx);
            check(b1.w > 1.0f && b1.h > 3.0f && ac == 1, "algpseudocode renders");

            ps_pre.algpseudo.noend = true;
            auto b2 = latex::render_environment(
                "\\begin{algorithm}\\caption{NoEnd}\\begin{algorithmic}[2]\\If{$n>0$}\\State $x\\gets 1$\\EndIf\\end{algorithmic}\\end{algorithm}",
                rctx);
            check(b2.h < b1.h, "algpseudocode noend omits end line");

            auto b3 = latex::render_environment(
                "\\begin{algorithm}\\caption{Old}\\begin{algorithmic}[1]\\REQUIRE $a$\\IF{$a>0$}\\STATE $a\\gets 0$\\COMMENT{done}\\ENDIF\\RETURN $a$\\end{algorithmic}\\end{algorithm}",
                rctx);
            check(b3.w > 1.0f && b3.h > 3.0f && ac == 3, "old algorithmic renders");
        }

        // --math-preview: preamble request, table + algorithm counters, labels, reset_numbering
        {
            const auto req_fn = [](int id, const std::string& p, const std::string& extra = "") {
                return "{\"version\":5,\"id\":" + std::to_string(id) +
                    ",\"em\":16,\"ex\":8,\"scale\":1,\"inline\":false,\"containerWidth\":100,"
                    "\"lineWidth\":100,\"payload\":" + quote(p) + ",\"from\":\"tex\",\"to\":\"svg\"" + extra + "}";
            };
            std::string pre_req = "\\documentclass{article}\n\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
                                  "\\newcommand{\\myx}{x^2}\n\\SetKwFunction{Foo}{Foo}";
            check(latex::is_preamble_only(pre_req), "is_preamble_only detects preamble");
            std::istringstream in(
                req_fn(1, pre_req) + "\n" +
                req_fn(2, "\\begin{table}\\caption{First}\\label{t:1}\\begin{tabular}{cc}a&\\myx\\\\\\end{tabular}\\end{table}") + "\n" +
                req_fn(3, "\\begin{algorithm}\\caption{Algo}\\label{a:1}\\Foo{$x$}\\;\\end{algorithm}") + "\n" +
                req_fn(4, "\\begin{table}\\caption{See Table \\ref{t:1} and Alg \\ref{a:1}}\\begin{tabular}{c}ok\\end{tabular}\\end{table}") + "\n" +
                req_fn(5, "\\begin{table}\\caption{Reset}\\begin{tabular}{c}r\\end{tabular}\\end{table}", ",\"reset_numbering\":true") + "\n" +
                req_fn(6, "\\begin{table}\\caption{A long caption that wraps at an explicit narrow request width}\\begin{tabular}{c}w\\end{tabular}\\end{table}",
                       ",\"textWidth\":\"8cm\"") + "\n");
            std::ostringstream out;
            auto* saved_in = std::cin.rdbuf(in.rdbuf());
            auto* saved_out = std::cout.rdbuf(out.rdbuf());
            char* pargs[] = {program, option};
            preview(lay, 2, pargs);
            std::cin.rdbuf(saved_in);
            std::cout.rdbuf(saved_out);
            std::cin.clear();
            std::istringstream replies(out.str());
            std::string rline;
            int cnt = 0;
            while (std::getline(replies, rline)) {
                Json resp;
                check(JsonReader(rline).parse(resp) && resp.get("type").string == "svg" &&
                          resp.get("id").number == ++cnt,
                      "preview preamble/table/algo/reset response");
                if (cnt == 1) {
                    check(resp.get("payload").string.find("<path") == std::string::npos,
                          "preamble-only request renders nothing");
                } else {
                    check(resp.get("payload").string.find("<path") != std::string::npos &&
                              resp.get("payload").string.find("stroke-linejoin=\"round\"") != std::string::npos,
                          "table/algo preview draws darkened glyphs");
                }
            }
            check(cnt == 6, "preview preamble/table/algo response count");
        }

        // --latex-file routing for a table environment
        {
            auto frag = latex_fragment("\\documentclass{article}\\begin{document}\n"
                                       "\\begin{table}\\caption{F}\\begin{tabular}{ll}a&b\\\\\\end{tabular}\\end{table}\n"
                                       "\\end{document}");
            check(latex::first_environment(frag.formula) == "table", "--latex-file extracts table environment");
        }

        // Fix round 2 (Emacs live-paper):
        // (a) Multi-line IEEEtran preamble with \author, \IEEEauthorblockN/A, \newif, \pdfminorversion,
        //     \hypersetup, \pgfplotsset, \makeatletter, and appended .aux \newlabel with \mbox markup.
        {
            const std::string ieee_pre =
                "\\documentclass[conference]{IEEEtran}\n"
                "\\IEEEoverridecommandlockouts\n"
                "\\pdfminorversion=4\n"
                "\\usepackage{amsmath,booktabs,adjustbox}\n"
                "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
                "\\newif\\ifdraft\\drafttrue\n"
                "\\hypersetup{hidelinks}\n"
                "\\pgfplotsset{compat=1.18}\n"
                "\\makeatletter\\def\\@testfoo{1}\\makeatother\n"
                "\\title{Generic Title}\n"
                "\\author{\\IEEEauthorblockN{A. Author$^{1}$, B. Author$^{1,*}$}\\\\\n"
                "\\IEEEauthorblockA{$^{1}$Dept., University\\\\\n"
                "City, Country}}\n"
                "\\newlabel{sec:sub}{{\\mbox  {II-D}}{4}{Sub}{subsection.2.4}{}}\n"
                "\\newlabel{sec:subsub}{{\\mbox  {II-B}1}{2}{SubSub}{subsubsection.2.2.1}{}}\n"
                "\\newlabel{sec:up}{{\\relax \\ignorespaces \\textup{IV-C}}{8}{Up}{subsection.4.3}{}}\n";
            check(latex::is_preamble_only(ieee_pre), "IEEEtran multi-line preamble with author block recognised");
            check(!latex::is_preamble_only("\\def\\x{1} \\x + 2"), "inline math with \\def is not preamble-only");

            // Send through --math-preview without explicit preamble flag: must succeed and resolve .aux labels.
            std::string reqs =
                "{\"version\":5,\"id\":1,\"em\":16,\"ex\":8,\"scale\":1,\"inline\":false,\"containerWidth\":1000,\"lineWidth\":1000,"
                "\"payload\":" + quote(ieee_pre) + ",\"from\":\"tex\",\"to\":\"svg\"}\n"
                "{\"version\":5,\"id\":2,\"em\":16,\"ex\":8,\"scale\":1,\"inline\":false,\"containerWidth\":1000,\"lineWidth\":1000,"
                "\"payload\":\"\\\\begin{table}\\\\caption{See Sec.~\\\\ref{sec:sub}.}\\\\begin{tabular}{ll}a&b\\\\\\\\\\\\end{tabular}\\\\end{table}\","
                "\"from\":\"tex\",\"to\":\"svg\"}\n";
            std::istringstream in(reqs);
            std::ostringstream out;
            auto* saved_in = std::cin.rdbuf(in.rdbuf());
            auto* saved_out = std::cout.rdbuf(out.rdbuf());
            char* pargs[] = {program, option};
            preview(lay, 2, pargs);
            std::cin.rdbuf(saved_in);
            std::cout.rdbuf(saved_out);
            std::cin.clear();
            std::istringstream replies(out.str());
            std::string r1, r2;
            Json j1, j2;
            check(std::getline(replies, r1) && JsonReader(r1).parse(j1) && j1.get("type").string == "svg",
                  "IEEEtran preamble request succeeds in --math-preview");
            check(std::getline(replies, r2) && JsonReader(r2).parse(j2) && j2.get("type").string == "svg" &&
                      j2.get("payload").string.find("<path") != std::string::npos,
                  "table referencing .aux \\mbox label renders in --math-preview");
        }

        // (b) .aux numbers with markup (\mbox, \relax, \ignorespaces, \textup, braces)
        {
            check(latex::clean_aux_number("{\\mbox  {II-D}}") == "II-D", "clean_aux_number strips \\mbox and braces");
            check(latex::clean_aux_number("{\\mbox  {II-B}1}") == "II-B1", "clean_aux_number handles \\mbox + suffix");
            check(latex::clean_aux_number("\\relax \\ignorespaces \\textup{IV-C}") == "IV-C",
                  "clean_aux_number handles \\relax \\ignorespaces \\textup");

            latex::PreambleState pre;
            latex::parse_preamble("\\newlabel{sec:d}{{\\mbox  {II-D}}{4}{D}{subsection.2.4}{}}\n", pre);
            latex::TextReadOptions topts;
            topts.preamble = &pre;
            auto spans = latex::read_text("Sec. \\ref{sec:d} and \\autoref{sec:d}", topts);
            std::u32string joined;
            for (const auto& sp : spans) {
                if (sp.kind == latex::TextSpan::Kind::Text) joined += sp.text;
            }
            std::string txt = texmath::to_utf8(joined);
            check(txt == "Sec. II-D and Section II-D", ".aux \\mbox label renders cleanly via text reader");
        }

        // (c) Caption word-breaking: \textbackslash footnotesize stays one unbreakable word;
        //     breaks happen only at spaces or after explicit hyphens/dashes.
        {
            auto sp_bs = latex::read_text("\\texttt{\\textbackslash footnotesize}");
            std::u32string joined;
            for (const auto& sp : sp_bs) {
                if (sp.kind == latex::TextSpan::Kind::Text) joined += sp.text;
            }
            check(texmath::to_utf8(joined) == "\\footnotesize",
                  "\\textbackslash footnotesize swallows control-word space");

            // At a width narrower than "\\footnotesize" (~7em), a single unbreakable word stays on 1 line.
            auto box_one = latex::layout_wrapped(lay, sp_bs, 3.0f, 0.0f, 'l', nullptr);
            auto box_wide = latex::layout_wrapped(lay, sp_bs, 40.0f, 0.0f, 'l', nullptr);
            check(std::abs((box_one.h + box_one.d) - (box_wide.h + box_wide.d)) < 0.05f,
                  "\\textbackslash footnotesize never splits across lines");

            // Explicit hyphen allows a line break when narrower than the whole compound word.
            auto sp_hyph = latex::read_text("alpha-beta-gamma");
            auto box_h_narrow = latex::layout_wrapped(lay, sp_hyph, 4.5f, 0.0f, 'l', nullptr);
            auto box_h_wide = latex::layout_wrapped(lay, sp_hyph, 40.0f, 0.0f, 'l', nullptr);
            check(box_h_narrow.h + box_h_narrow.d > (box_h_wide.h + box_h_wide.d) * 1.5f,
                  "explicit hyphen allows line break");
        }

        // Fix round 3 (safe-cut SVG data attribute + \bibcite / \cite resolution):
        {
            // (a) Safe-cut positions on a 45-line algorithm and a multi-row table
            latex::PreambleState pre;
            latex::parse_preamble("\\documentclass{article}\n\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n", pre);
            int tc = 0, ac = 0;
            std::map<std::string, std::string> lbls;
            latex::RenderContext rctx{lay, &pre, 45.5244f, &tc, &ac, &lbls};
            std::string tall_alg = "\\begin{algorithm}[H]\\caption{Long Algorithm}\\KwIn{$x$}\n";
            for (int i = 1; i <= 45; ++i) {
                tall_alg += "$v_{" + std::to_string(i) + "} \\leftarrow " + std::to_string(i) + "$\\;\n";
            }
            tall_alg += "\\end{algorithm}";
            MBox b_alg = latex::render_environment(tall_alg, rctx);
            std::string s_alg = svg(lay, b_alg, 1.0f, "currentColor", kPreviewDarken, {}, true);
            size_t cpos = s_alg.find("data-calligrus-cuts=\"");
            check(cpos != std::string::npos, "45-line algorithm SVG emits data-calligrus-cuts");
            if (cpos != std::string::npos) {
                cpos += 21;
                size_t cend = s_alg.find('"', cpos);
                std::string cuts_str = s_alg.substr(cpos, cend - cpos);
                int n_cuts = 0;
                double prev_c = 0.0;
                bool ascending = true;
                size_t p = 0;
                while (p < cuts_str.size()) {
                    size_t cm = cuts_str.find(',', p);
                    std::string tok = (cm == std::string::npos) ? cuts_str.substr(p) : cuts_str.substr(p, cm - p);
                    double v = std::strtod(tok.c_str(), nullptr);
                    if (v <= prev_c) ascending = false;
                    prev_c = v;
                    ++n_cuts;
                    if (cm == std::string::npos) break;
                    p = cm + 1;
                }
                check(n_cuts >= 40 && ascending, "45-line algorithm emits >=40 ascending safe cuts");
            }

            // (b) \bibcite parsing and \cite / \citep / \citet / optional note / unknown key
            latex::PreambleState bpre;
            latex::parse_preamble(
                "\\bibcite{smith2024}{1}\n"
                "\\bibcite{jones2025}{2}\n"
                "\\bibcite{nat2023}{{3}{2023}{{Author}}{{}}}\n",
                bpre);
            check(bpre.bib_cites["smith2024"] == "1" && bpre.bib_cites["jones2025"] == "2" &&
                      bpre.bib_cites["nat2023"] == "3",
                  "parse_preamble loads \\bibcite entries (plain and natbib)");
            latex::TextReadOptions topts;
            topts.preamble = &bpre;
            auto join_text = [&](std::string_view src) {
                std::u32string j;
                for (const auto& sp : latex::read_text(src, topts)) {
                    if (sp.kind == latex::TextSpan::Kind::Text) j += sp.text;
                    else if (sp.kind == latex::TextSpan::Kind::Space) j.push_back(U' ');
                }
                return texmath::to_utf8(j);
            };
            check(join_text("\\cite{smith2024}") == "[1]", "\\cite single key -> [1]");
            check(join_text("\\cite{smith2024, jones2025}") == "[1, 2]", "\\cite multiple keys -> [1, 2]");
            check(join_text("\\citep[p.~12]{smith2024}") == "[1, p. 12]", "\\citep with postnote");
            check(join_text("\\citet[see][Ch.~2]{jones2025,nat2023}") == "[see 2, 3, Ch. 2]",
                  "\\citet with prenote and postnote");
            check(join_text("\\cite{missing2099}") == "[?]", "unknown citation key -> [?]");
            check(join_text("\\citenum{jones2025}") == "2", "\\citenum omits brackets");
        }

        // Fix round 4 (caption numbers from .aux + per-class caption styles + caption package options):
        {
            // (a) Counter formatting (Arabic & UpperRoman)
            check(latex::format_counter(1, latex::CaptionStyle::CounterFmt::UpperRoman) == "I", "Roman 1 -> I");
            check(latex::format_counter(4, latex::CaptionStyle::CounterFmt::UpperRoman) == "IV", "Roman 4 -> IV");
            check(latex::format_counter(5, latex::CaptionStyle::CounterFmt::UpperRoman) == "V", "Roman 5 -> V");
            check(latex::format_counter(14, latex::CaptionStyle::CounterFmt::UpperRoman) == "XIV", "Roman 14 -> XIV");
            check(latex::format_counter(5, latex::CaptionStyle::CounterFmt::Arabic) == "5", "Arabic 5 -> 5");

            // (b) Class caption styles parsed from preamble
            latex::PreambleState p_ieee, p_acm_conf, p_acm_jrn, p_llncs, p_els, p_rev, p_ams, p_cap;
            latex::parse_preamble("\\documentclass[conference]{IEEEtran}\n", p_ieee);
            check(p_ieee.layout.caption.table_name == "TABLE" &&
                      p_ieee.layout.caption.table_counter == latex::CaptionStyle::CounterFmt::UpperRoman &&
                      p_ieee.layout.caption.sep_newline && p_ieee.layout.caption.text_sc &&
                      p_ieee.layout.caption.align == latex::CaptionStyle::Align::Center &&
                      std::abs(p_ieee.layout.caption.scale - 0.8f) < 0.01f,
                  "IEEEtran conference caption style");

            latex::parse_preamble("\\documentclass[sigconf]{acmart}\n", p_acm_conf);
            check(p_acm_conf.layout.caption.label_bold && p_acm_conf.layout.caption.text_bold &&
                      p_acm_conf.layout.caption.sep == ": ",
                  "acmart sigconf caption style");

            latex::parse_preamble("\\documentclass[acmsmall]{acmart}\n", p_acm_jrn);
            check(p_acm_jrn.layout.caption.label_sans && p_acm_jrn.layout.caption.text_sans &&
                      std::abs(p_acm_jrn.layout.caption.scale - 0.9f) < 0.01f,
                  "acmart journal caption style");

            latex::parse_preamble("\\documentclass{llncs}\n", p_llncs);
            check(p_llncs.layout.caption.label_bold && p_llncs.layout.caption.sep == ". " &&
                      p_llncs.layout.caption.sep_in_label_font,
                  "llncs caption style");

            latex::parse_preamble("\\documentclass{elsarticle}\n", p_els);
            check(std::abs(p_els.layout.caption.scale - 0.8f) < 0.01f && p_els.layout.caption.sep == ": ",
                  "elsarticle caption style");

            latex::parse_preamble("\\documentclass[reprint]{revtex4-2}\n", p_rev);
            check(p_rev.layout.caption.table_name == "TABLE" &&
                      p_rev.layout.caption.table_counter == latex::CaptionStyle::CounterFmt::UpperRoman &&
                      p_rev.layout.caption.sep == ". ",
                  "revtex4-2 caption style");

            latex::parse_preamble("\\documentclass{amsart}\n", p_ams);
            check(p_ams.layout.caption.label_sc && p_ams.layout.caption.sep == ". ", "amsart caption style");

            latex::parse_preamble("\\documentclass{article}\n"
                                  "\\usepackage[font=small,labelfont=bf,labelsep=period,justification=raggedright]{caption}\n",
                                  p_cap);
            check(std::abs(p_cap.layout.caption.scale - 0.9f) < 0.01f && p_cap.layout.caption.label_bold &&
                      p_cap.layout.caption.sep == ". " &&
                      p_cap.layout.caption.align == latex::CaptionStyle::Align::Left,
                  "caption package options override class defaults");

            // (c) .aux-numbered table caption overrides session counter ("V" vs "I")
            latex::PreambleState p_aux;
            latex::parse_preamble("\\documentclass[conference]{IEEEtran}\n"
                                  "\\newlabel{tab:five}{{V}{6}{Demo}{table.5}{}}\n",
                                  p_aux);
            int tc1 = 0, ac1 = 0;
            std::map<std::string, std::string> lbls1;
            latex::RenderContext rctx_aux{lay, &p_aux, p_aux.layout.columnwidth_em(), &tc1, &ac1, &lbls1};
            auto b_five = latex::render_environment(
                "\\begin{table}\\caption{Demo}\\label{tab:five}\\begin{tabular}{ll}a&b\\\\\\end{tabular}\\end{table}",
                rctx_aux);
            check(b_five.w > 0.0f && lbls1["tab:five"] == "V", "table caption uses .aux number V");

            // (d) .aux-numbered algorithm caption overrides session counter ("4" vs "1")
            latex::PreambleState p_alg_aux;
            latex::parse_preamble("\\documentclass{article}\n\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
                                  "\\newlabel{alg:four}{{4}{5}{Four}{algocf.4}{}}\n",
                                  p_alg_aux);
            int tc2 = 0, ac2 = 0;
            std::map<std::string, std::string> lbls2;
            latex::RenderContext rctx_alg{lay, &p_alg_aux, 45.5244f, &tc2, &ac2, &lbls2};
            auto b_alg4 = latex::render_environment(
                "\\begin{algorithm}\\caption{Four}\\label{alg:four}$x \\leftarrow 1$\\;\\end{algorithm}",
                rctx_alg);
            check(b_alg4.w > 0.0f && lbls2["alg:four"] == "4", "algorithm caption uses .aux number 4");
        }

        // Fix round 5 (Times text font detection, runtime Termes loading, and missing-font fallback):
        {
            auto check_times = [&](const char* pre_src, bool expect, const char* msg) {
                latex::PreambleState ps;
                latex::parse_preamble(pre_src, ps);
                check(ps.layout.use_times_text == expect, msg);
            };
            check_times("\\documentclass[conference]{IEEEtran}\n", true, "IEEEtran conference selects Times");
            check_times("\\documentclass[journal]{IEEEtran}\n", true, "IEEEtran journal selects Times");
            check_times("\\documentclass[compsoc]{IEEEtran}\n", false, "IEEEtran compsoc non-conf uses Palatino, not Times");
            check_times("\\documentclass[compsoc,conference]{IEEEtran}\n", true, "IEEEtran compsoc conference selects Times");
            check_times("\\documentclass[times]{elsarticle}\n", true, "elsarticle [times] selects Times");
            check_times("\\documentclass{elsarticle}\n", false, "elsarticle default does not select Times");
            check_times("\\documentclass{article}\n\\usepackage{times}\n", true, "\\usepackage{times} selects Times");
            check_times("\\documentclass{article}\n\\usepackage{mathptmx}\n", true, "\\usepackage{mathptmx} selects Times");
            check_times("\\documentclass{article}\n\\usepackage{newtxtext}\n", true, "\\usepackage{newtxtext} selects Times");
            check_times("\\documentclass{article}\n\\usepackage{tgtermes}\n", true, "\\usepackage{tgtermes} selects Times");
            check_times("\\documentclass{article}\n\\usepackage{txfonts}\n", true, "\\usepackage{txfonts} selects Times");
            check_times("\\documentclass{article}\n\\renewcommand{\\rmdefault}{ptm}\n", true, "\\rmdefault=ptm selects Times");
            check_times("\\documentclass{article}\n\\usepackage{fontspec}\n\\setmainfont{TeX Gyre Termes}\n", true,
                        "fontspec TeX Gyre Termes selects Times");
            check_times("\\documentclass{article}\n\\setmainfont{Times New Roman}\n", true,
                        "fontspec Times New Roman selects Times");
            check_times("\\documentclass{article}\n", false, "plain article does not select Times");

            // Missing-font fallback: pointing lookup at an empty directory returns nullptr cleanly.
            fs::path empty_dir = fs::temp_directory_path() / "calligrus-empty-fonts-test";
            std::error_code ec;
            fs::create_directories(empty_dir, ec);
            auto missing = latex::load_termes_family(empty_dir.string());
            fs::remove_all(empty_dir, ec);
            check(missing == nullptr, "load_termes_family on empty dir returns nullptr cleanly");

            // Rendering an IEEEtran table with auto text fonts disabled falls back cleanly to Latin Modern.
            latex::PreambleState p_ieee;
            latex::parse_preamble("\\documentclass[conference]{IEEEtran}\n", p_ieee);
            int tc_fb = 0, ac_fb = 0;
            std::map<std::string, std::string> lbls_fb;
            latex::RenderContext rctx_fb{lay, &p_ieee, p_ieee.layout.columnwidth_em(), &tc_fb, &ac_fb, &lbls_fb};
            rctx_fb.disable_auto_text_fonts = true;
            auto b_fb = latex::render_environment(
                "\\begin{table}\\caption{Fallback}\\begin{tabular}{ll}Alpha & Beta\\\\\\end{tabular}\\end{table}",
                rctx_fb);
            bool all_default_font = !b_fb.items.empty();
            for (const auto& it : b_fb.items) {
                if (auto* g = std::get_if<texmath::GlyphItem>(&it)) {
                    if (g->font != nullptr) all_default_font = false;
                }
            }
            check(b_fb.w > 0.0f && all_default_font, "missing-font fallback renders cleanly with Latin Modern");

            // When Termes is installed on this host, verify IEEEtran actually uses Termes glyphs.
            if (const latex::TextFontFamily* termes = latex::cached_termes_family(); termes && termes->loaded()) {
                latex::RenderContext rctx_tm{lay, &p_ieee, p_ieee.layout.columnwidth_em(), &tc_fb, &ac_fb, &lbls_fb};
                auto b_tm = latex::render_environment(
                    "\\begin{table}\\caption{Termes}\\begin{tabular}{ll}Alpha & Beta\\\\\\end{tabular}\\end{table}",
                    rctx_tm);
                bool used_termes = false;
                for (const auto& it : b_tm.items) {
                    if (auto* g = std::get_if<texmath::GlyphItem>(&it)) {
                        if (g->font != nullptr) { used_termes = true; break; }
                    }
                }
                check(b_tm.w > 0.0f && used_termes, "installed TeX Gyre Termes is used for IEEEtran text");
            }
        }

        // Fix round 6 (algorithm2e/algpseudocode/algorithmic keywords, baselineskip, indents, full \hsize width):
        {
            latex::PreambleState pa;
            latex::parse_preamble("\\documentclass[conference]{IEEEtran}\n"
                                  "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n",
                                  pa);
            latex::TextReadOptions topts;
            topts.preamble = &pa;
            topts.allow_algo_keywords = true;
            auto join_text = [&](std::string_view s) {
                std::u32string j;
                for (const auto& sp : latex::read_text(s, topts)) {
                    if (sp.kind == latex::TextSpan::Kind::Text) j += sp.text;
                    else if (sp.kind == latex::TextSpan::Kind::Space) j.push_back(U' ');
                }
                return texmath::to_utf8(j);
            };
            check(join_text("1 \\KwTo n") == "1 to n", "\\KwTo renders as 'to '");
            check(join_text("n \\KwFrom 1") == "n from 1", "\\KwFrom renders as 'from '");
            check(join_text("n \\KwDownTo 1") == "n downto 1", "\\KwDownTo renders as 'downto '");
            check(join_text("1 \\To n") == "1 to n", "algpseudocode \\To renders as 'to '");
            check(join_text("1 \\TO n") == "1 to n", "algorithmic \\TO renders as 'to '");
            check(join_text("a \\AND b \\OR \\NOT c") == "a and b or not c", "algorithmic \\AND/\\OR/\\NOT");
            check(join_text("\\PRINT x") == "print x", "algorithmic \\PRINT");
            check(join_text("\\KwSty{kw} \\FuncSty{fn} \\ArgSty{ag} \\DataSty{dt}") == "kw fn ag dt",
                  "algorithm2e \\KwSty/\\FuncSty/\\ArgSty/\\DataSty");

            // Full \hsize width: algorithm spans \columnwidth, algorithm* spans \textwidth.
            int tc_a = 0, ac_a = 0;
            std::map<std::string, std::string> lbls_a;
            latex::RenderContext rctx_a{lay, &pa, 45.5244f, &tc_a, &ac_a, &lbls_a, false};
            auto b_col = latex::render_environment(
                "\\begin{algorithm}\\caption{Short}\\For{$i \\leftarrow 1$ \\KwTo $n$}{$x \\leftarrow 1$\\;}\\end{algorithm}",
                rctx_a);
            auto b_star = latex::render_environment(
                "\\begin{algorithm*}\\caption{Short}\\For{$i \\leftarrow 1$ \\KwTo $n$}{$x \\leftarrow 1$\\;}\\end{algorithm*}",
                rctx_a);
            check(std::abs(b_col.w - pa.layout.columnwidth_em()) < 0.2f,
                  "algorithm float spans full \\columnwidth");
            check(std::abs(b_star.w - pa.layout.textwidth_em()) < 0.2f,
                  "algorithm* float spans full \\textwidth");
        }

        // Fix round 7 (nested vlined tick stagger, Repeat/Until bar, \tcc right margin, caption indent, \ldots/\cdots):
        {
            // (a) Math \ldots / \dots / \cdots emit 3 separate dot glyphs with \thinmuskip spacing
            auto count_glyphs = [](const texmath::MBox& b) {
                int n = 0;
                for (const auto& it : b.items) {
                    if (std::holds_alternative<texmath::GlyphItem>(it)) ++n;
                }
                return n;
            };
            auto p_ld = texmath::parse(U"\\ldots");
            auto p_cd = texmath::parse(U"\\cdots");
            auto p_dt = texmath::parse(U"\\dots");
            auto b_ld = lay.layout(p_ld.nodes, false);
            auto b_cd = lay.layout(p_cd.nodes, false);
            auto b_dt = lay.layout(p_dt.nodes, false);
            check(count_glyphs(b_ld) == 3 && b_ld.w > 1.0f, "\\ldots lays out as 3 spaced dots");
            check(count_glyphs(b_cd) == 3 && b_cd.w > 1.0f, "\\cdots lays out as 3 spaced centred dots");
            check(count_glyphs(b_dt) == 3 && std::abs(b_dt.w - b_ld.w) < 0.01f, "\\dots matches \\ldots");

            // (b) Nested vlined blocks closing together stagger their horizontal ticks
            latex::PreambleState pa7;
            latex::parse_preamble("\\documentclass{article}\n\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n",
                                  pa7);
            int tc7 = 0, ac7 = 0;
            std::map<std::string, std::string> lbls7;
            latex::RenderContext rctx7{lay, &pa7, pa7.layout.columnwidth_em(), &tc7, &ac7, &lbls7, false};
            auto b_nested = latex::render_environment(
                "\\begin{algorithm}\\caption{Stagger}"
                "\\For{$i\\leftarrow 1$ \\KwTo $n$}{\\If{$i>0$}{$x\\leftarrow 1$\\;}}"
                "$y\\leftarrow 2$\\;\\end{algorithm}",
                rctx7);
            // Collect short horizontal tick rules (width < 1.0em, height < 0.1em)
            std::vector<float> tick_ys;
            for (const auto& it : b_nested.items) {
                if (auto* r = std::get_if<texmath::RuleItem>(&it)) {
                    if (r->w > 0.2f && r->w < 1.0f && r->h < 0.1f) tick_ys.push_back(r->y);
                }
            }
            check(tick_ys.size() == 2 && std::abs(tick_ys[0] - tick_ys[1]) > 0.2f,
                  "nested vlined blocks emit staggered closing ticks at distinct y positions");

            // (c) \tcc closing */ stays inside the right margin (not flush at box right edge)
            auto b_tcc = latex::render_environment(
                "\\begin{algorithm}\\caption{Comment}\\tcc{Block comment}$x\\leftarrow 1$\\;\\end{algorithm}",
                rctx7);
            float max_glyph_x = 0.0f;
            for (const auto& it : b_tcc.items) {
                if (auto* g = std::get_if<texmath::GlyphItem>(&it)) {
                    max_glyph_x = std::max(max_glyph_x, g->x);
                }
            }
            check(max_glyph_x < b_tcc.w - 0.8f, "\\tcc closing */ sits inside the right margin");
        }

        // Fix round 11 (IEEEtran \footnotesize baselineskip height and \tcp*[r] vs \tcp*[f] after \Else):
        {
            latex::PreambleState pa11;
            latex::parse_preamble("\\documentclass[conference]{IEEEtran}\n"
                                  "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n",
                                  pa11);
            int tc11 = 0, ac11 = 0;
            std::map<std::string, std::string> lbls11;
            latex::RenderContext rctx11{lay, &pa11, pa11.layout.columnwidth_em(), &tc11, &ac11, &lbls11, false};
            auto b_norm = latex::render_environment(
                "\\begin{algorithm}\\caption{Demo}"
                "\\KwIn{$x_1, \\dots, x_n$}\\KwOut{$y_1, \\dots, y_n$}"
                "$y_1 \\leftarrow x_1$\\;\\For{$i \\leftarrow 2$ \\KwTo $n$}{$y_i \\leftarrow x_i$\\;}"
                "\\end{algorithm}",
                rctx11);
            auto b_foot = latex::render_environment(
                "\\begin{algorithm}\\caption{Demo}\\footnotesize "
                "\\KwIn{$x_1, \\dots, x_n$}\\KwOut{$y_1, \\dots, y_n$}"
                "$y_1 \\leftarrow x_1$\\;\\For{$i \\leftarrow 2$ \\KwTo $n$}{$y_i \\leftarrow x_i$\\;}"
                "\\end{algorithm}",
                rctx11);
            check(b_foot.h < b_norm.h * 0.88f, "IEEEtran \\footnotesize algorithm uses 9pt baselineskip without false \\lineskip");

            auto b_plain = latex::render_environment(
                "\\begin{algorithm}\\eIf{$x>0$}{$a\\leftarrow 1$\\;}{$b\\leftarrow 2$\\;}\\end{algorithm}",
                rctx11);
            auto b_tcpr = latex::render_environment(
                "\\begin{algorithm}\\eIf{$x>0$}{$a\\leftarrow 1$\\;}{\\tcp*[r]{note} $b\\leftarrow 2$\\;}\\end{algorithm}",
                rctx11);
            auto b_tcpf = latex::render_environment(
                "\\begin{algorithm}\\eIf{$x>0$}{$a\\leftarrow 1$\\;}{\\tcp*[f]{note} $b\\leftarrow 2$\\;}\\end{algorithm}",
                rctx11);
            check(b_tcpr.h > b_plain.h + 0.5f, "\\tcp*[r] at start of \\Else body sets its own comment line");
            check(std::abs(b_tcpf.h - b_plain.h) < 0.1f, "\\tcp*[f] attaches to header line without adding a line");
        }
    }

    // ----- 0.8.0: Robustness (unbalanced braces, missing \end, unknown commands, 1 MB random input) -----
    {
        latex::PreambleState pre;
        int tc = 0, ac = 0;
        std::map<std::string, std::string> lbls;
        latex::RenderContext rctx{lay, &pre, 45.5244f, &tc, &ac, &lbls};
        auto b_unbal = latex::render_environment("\\begin{tabular}{ll} \\textbf{unclosed & \\unknown{ok}", rctx);
        check(b_unbal.w >= 0.0f, "unbalanced tabular does not crash");
        auto b_alg = latex::render_environment("\\begin{algorithm}\\If{$x>0$}{\\While{$y>0$}{no end", rctx);
        check(b_alg.w >= 0.0f, "unclosed algorithm does not crash");

        // 1 MB pseudo-random LaTeX-like stress input
        std::string fuzz(1024 * 1024, ' ');
        uint32_t rng = 0x12345678u;
        const char alphabet[] = "\\{}[]()$&%#_^~;abcdef012345 \n";
        for (size_t i = 0; i < fuzz.size(); ++i) {
            rng = rng * 1664525u + 1013904223u;
            fuzz[i] = alphabet[(rng >> 16) % (sizeof(alphabet) - 1)];
        }
        auto sp_fuzz = latex::read_text(fuzz);
        check(sp_fuzz.size() < 600000, "1 MB random input terminates cleanly in text reader");
        latex::parse_preamble(fuzz, pre);
        (void)latex::render_environment("\\begin{tabular}{ll}" + fuzz.substr(0, 65536), rctx);
        (void)latex::render_environment("\\begin{algorithm}" + fuzz.substr(0, 65536), rctx);
        check(true, "1 MB random input neither hangs nor crashes");
    }

    std::cout << (failures ? "FAIL" : "PASS") << " calligrus-tex-test\n";
    return failures ? 1 : 0;
}
