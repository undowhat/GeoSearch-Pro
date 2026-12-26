#pragma once

#include "../core/CoreHost.h"
#include "../ui/D2DContext.h"
#include "../ui/ThemeTokens.h"
#include "AppState.h"

namespace gsnative {

class DashboardView {
public:
    void render(
        D2DContext& ctx,
        const ThemeTokens& theme,
        const AppSettings& settings,
        CoreHost* core,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        float w,
        float top,
        float bottom);
};

} // namespace gsnative
