// Dispatch LaTeX text environments to the table or algorithm layout engine.
#include "render.h"
#include "algorithm.h"
#include "table.h"

namespace latex {

texmath::MBox render_environment(std::string_view src, const RenderContext& ctx) {
    std::string env = first_environment(src);
    float width_em = ctx.text_width_em;
    if (!ctx.override_text_width && ctx.preamble && ctx.preamble->layout.known) {
        const bool starred = (!env.empty() && env.back() == '*');
        width_em = starred ? ctx.preamble->layout.textwidth_em() : ctx.preamble->layout.columnwidth_em();
    }
    const TextFontFamily* tfonts = ctx.active_text_fonts();
    if (env == "tabular" || env == "tabular*" || env == "tabularx" || env == "table" || env == "table*") {
        TableContext tctx{ctx.lay, ctx.preamble, width_em, ctx.table_counter, ctx.labels, tfonts};
        return render_table(src, tctx);
    }
    AlgoContext actx{ctx.lay, ctx.preamble, width_em, ctx.algo_counter, ctx.labels, tfonts};
    return render_algorithm(src, actx);
}

}  // namespace latex
