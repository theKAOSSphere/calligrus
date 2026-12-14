// Preamble parser and session state for LaTeX text-mode, tables, and algorithms.
// No GL or app dependencies so both calligrus-tex and the viewer can share it.
#pragma once

#include "../texmath/parse.h"
#include <map>
#include <string>
#include <string_view>

namespace latex {

// Options parsed from \usepackage[...]{algorithm2e} or overridden in the algorithm body.
struct Algo2eOptions {
    bool linesnumbered = true;
    bool ruled = true;
    bool vlined = true;
    bool lined = false;
    bool noline = false;
    bool noend = false;
    bool dont_print_semicolon = false;
    bool lines_hidden = false;
    bool from_package = false;  // true once \usepackage{algorithm2e} has been seen
};

struct AlgPseudoOptions {
    bool noend = false;
};

struct KwProg {
    std::string name;
    std::string before;
    std::string after;
};

struct KwBlock {
    std::string begin;
    std::string end;
};

struct KwComment {
    std::string start;
    std::string end;
};

struct CaptionStyle {
    enum class CounterFmt : uint8_t { Arabic, UpperRoman };
    enum class Align : uint8_t { Standard, Center, Left, Right };

    std::string table_name = "Table";
    CounterFmt table_counter = CounterFmt::Arabic;
    float scale = 1.0f;
    bool label_bold = false;
    bool label_italic = false;
    bool label_sc = false;
    bool label_sans = false;
    bool text_bold = false;
    bool text_italic = false;
    bool text_sc = false;
    bool text_sans = false;
    std::string sep = ": ";
    bool sep_newline = false;
    bool sep_in_label_font = false;  // e.g. llncs {\bfseries Table 1.}
    Align align = Align::Standard;   // Standard: 1-line centered, multi-line left
    bool singlelinecheck = true;
};

struct PageLayout {
    bool known = false;            // true if preamble gave a class, geometry, or explicit width
    bool twocolumn = false;
    float base_font_pt = 10.0f;    // 10pt, 11pt (10.95pt), 12pt
    float paperwidth_pt = 614.295f;   // letterpaper 8.5in
    float paperheight_pt = 794.97f;   // letterpaper 11in
    float textwidth_pt = 455.244f;    // default fallback: 16 cm
    float columnsep_pt = 10.0f;
    float columnwidth_pt = 455.244f;
    bool explicit_columnwidth = false;
    float tabcolsep_pt = 6.0f;        // LaTeX default 6pt
    float arraystretch = 1.0f;        // LaTeX default 1.0
    float caption_scale = 1.0f;       // class caption font scale (kept in sync with caption.scale)
    bool use_times_text = false;      // true for Times-based classes/packages (drawn with TeX Gyre Termes if installed)
    CaptionStyle caption;

    float textwidth_em() const { return textwidth_pt / base_font_pt; }
    float columnwidth_em() const { return columnwidth_pt / base_font_pt; }
    float tabcolsep_em() const { return tabcolsep_pt / base_font_pt; }
};

// Format a positive integer counter (e.g. 5 -> "5" or "V").
std::string format_counter(int n, CaptionStyle::CounterFmt fmt);

struct AuxLabel {
    std::string num;
    std::string type;  // optional: "section", "table", "figure", "algorithm", "equation", "line"
};

// Session state accumulated from a document preamble or preamble-only preview requests.
struct PreambleState {
    texmath::MacroTable macros;
    Algo2eOptions algo2e;
    AlgPseudoOptions algpseudo;
    PageLayout layout;

    // Labels and citations loaded from the document's .aux file (take precedence over session counters).
    std::map<std::string, AuxLabel> aux_labels;
    std::map<std::string, std::string> bib_cites;

    // algorithm2e \SetKw... definitions (keyed by command name without leading backslash).
    std::map<std::string, std::string> kw_data;
    std::map<std::string, std::string> kw_func;
    std::map<std::string, std::string> kw_input;
    std::map<std::string, std::string> kw_inout;
    // All labels ever passed to \SetKwInOut (monotonic max for \inoutsize, matching algorithm2e.sty).
    std::vector<std::string> inout_labels;
    std::map<std::string, std::string> kw_simple;
    std::map<std::string, KwProg> kw_prog;
    std::map<std::string, KwBlock> kw_block;
    std::map<std::string, KwComment> kw_comment;

    // algpseudocode / algorithmic keyword renames (\renewcommand{\algorithmicrequire}{...}, \algrenewcommand, ...).
    std::map<std::string, std::string> alg_renames;
};

// Parse preamble declarations up to \begin{document} (or the whole string if there is none).
// Never throws on malformed input.
void parse_preamble(std::string_view src, PreambleState& state);

// True if `src` contains only preamble commands, macro definitions, comments, or whitespace (no renderable body).
bool is_preamble_only(std::string_view src);

// Return the name of the first \begin{...} environment in `src`, or empty if none.
std::string first_environment(std::string_view src);

// True if `env` should be routed to the LaTeX text/table/algorithm renderer rather than the maths engine.
bool is_text_environment(std::string_view env);

}  // namespace latex
