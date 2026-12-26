#pragma once

#include "../app/AppSettings.h"
#include "../core/CoreHost.h"
#include "../ui/D2DContext.h"
#include "../ui/ThemeTokens.h"
#include "AppState.h"

namespace gsnative {

class SettingsView {
public:
    void render(
        D2DContext& ctx,
        const ThemeTokens& theme,
        const AppSettings& settings,
        CoreHost* core,
        UiState& state,
        std::vector<HitRect>& hit_rects,
        UINT dpi,
        float w,
        float content_top,
        float bottom);

private:
    void draw_sources(D2DContext& ctx, const ThemeTokens& theme, CoreHost* core, UiState& state, std::vector<HitRect>& hit_rects, float x, float top, float w, float bottom);
    void draw_maintenance(D2DContext& ctx, const ThemeTokens& theme, CoreHost* core, UiState& state, std::vector<HitRect>& hit_rects, float x, float top, float w, float bottom);
    void draw_search(D2DContext& ctx, const ThemeTokens& theme, const AppSettings& settings, UiState& state, std::vector<HitRect>& hit_rects, float x, float top, float w, float bottom);
    void draw_general(D2DContext& ctx, const ThemeTokens& theme, const AppSettings& settings, UiState& state, std::vector<HitRect>& hit_rects, float x, float top, float w, float bottom);
    void draw_diagnostics(D2DContext& ctx, const ThemeTokens& theme, CoreHost* core, UiState& state, std::vector<HitRect>& hit_rects, float x, float top, float w, float bottom);
    void draw_about(D2DContext& ctx, const ThemeTokens& theme, CoreHost* core, UiState& state, std::vector<HitRect>& hit_rects, UINT dpi, float x, float top, float w, float bottom);
};

} // namespace gsnative
