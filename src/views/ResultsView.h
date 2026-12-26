#pragma once

#include "../core/CoreHost.h"
#include "../ui/D2DContext.h"
#include "../ui/ThemeTokens.h"
#include "AppState.h"

namespace gsnative {

class ResultsView {
public:
    float draw_suggestion_bar(
        D2DContext& ctx,
        const ThemeTokens& theme,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        float table_w,
        float top);

    float draw_browse_bar(
        D2DContext& ctx,
        const ThemeTokens& theme,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        float table_w,
        float top);

    void draw_results_table(
        D2DContext& ctx,
        const ThemeTokens& theme,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        UINT dpi,
        float table_w,
        float top,
        float bottom);

    void draw_details_drawer(
        D2DContext& ctx,
        const ThemeTokens& theme,
        CoreHost* core,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        float w,
        float top,
        float bottom);
};

} // namespace gsnative
