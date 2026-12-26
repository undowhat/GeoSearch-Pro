#include "UiPrimitives.h"

#include "../app/Formatters.h"

#include <wrl/client.h>
#include <algorithm>
#include <cwchar>

namespace gsnative {

void ScrollbarState::update_bounds(float new_content_h, float new_viewport_h) noexcept {
    content_h = std::max(0.0f, new_content_h);
    viewport_h = std::max(1.0f, new_viewport_h);
    max_scroll_y = std::max(0.0f, content_h - viewport_h);
    clamp();
}

void ScrollbarState::clamp() noexcept {
    scroll_y = std::clamp(scroll_y, 0.0f, max_scroll_y);
}

void ScrollbarState::scroll_by(float delta_y) noexcept {
    scroll_y += delta_y;
    clamp();
}

void ScrollbarState::ensure_visible(float item_top, float item_bottom) noexcept {
    if (item_top < scroll_y) {
        scroll_y = item_top;
    } else if (item_bottom > scroll_y + viewport_h) {
        scroll_y = item_bottom - viewport_h;
    }
    clamp();
}

bool ScrollbarState::hit_test_thumb(float x, float y) const noexcept {
    return max_scroll_y > 0.0f && point_in_rect(thumb_rect, x, y);
}

bool ScrollbarState::hit_test_track(float x, float y) const noexcept {
    return max_scroll_y > 0.0f && point_in_rect(track_rect, x, y);
}

bool ScrollbarState::on_mouse_down(float x, float y) noexcept {
    if (max_scroll_y <= 0.0f) return false;
    if (hit_test_thumb(x, y)) {
        dragging = true;
        drag_offset_y = y - thumb_rect.top;
        return true;
    }
    if (hit_test_track(x, y)) {
        float thumb_h = thumb_rect.bottom - thumb_rect.top;
        float track_h = std::max(1.0f, (track_rect.bottom - track_rect.top) - thumb_h);
        float target = std::clamp(y - track_rect.top - thumb_h * 0.5f, 0.0f, track_h);
        scroll_y = (target / track_h) * max_scroll_y;
        clamp();
        dragging = true;
        drag_offset_y = thumb_h * 0.5f;
        return true;
    }
    return false;
}

bool ScrollbarState::on_mouse_move(float x, float y) noexcept {
    if (max_scroll_y <= 0.0f) {
        bool changed = hovered || dragging;
        hovered = false;
        dragging = false;
        return changed;
    }
    if (dragging) {
        float thumb_h = thumb_rect.bottom - thumb_rect.top;
        float track_h = std::max(1.0f, (track_rect.bottom - track_rect.top) - thumb_h);
        float pos = std::clamp(y - drag_offset_y - track_rect.top, 0.0f, track_h);
        float next_scroll = (pos / track_h) * max_scroll_y;
        bool changed = (next_scroll != scroll_y);
        scroll_y = next_scroll;
        clamp();
        return changed;
    }
    bool now_hov = hit_test_track(x, y);
    if (now_hov != hovered) {
        hovered = now_hov;
        return true;
    }
    return false;
}

bool ScrollbarState::on_mouse_up() noexcept {
    if (!dragging) return false;
    dragging = false;
    return true;
}

void ScrollbarState::draw(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    float right_x,
    float top,
    float bottom) noexcept
{
    if (max_scroll_y <= 0.0f || content_h <= 0.0f) {
        track_rect = D2D1::RectF(0, 0, 0, 0);
        thumb_rect = D2D1::RectF(0, 0, 0, 0);
        return;
    }
    const float track_pad = 3.0f;
    const float track_top = top + track_pad;
    const float track_bottom = std::max(track_top + 28.0f, bottom - track_pad);
    const float track_h = track_bottom - track_top;
    const float thumb_h = std::clamp(track_h * (viewport_h / content_h), 28.0f, track_h);
    const float travel = std::max(0.0f, track_h - thumb_h);
    const float thumb_y = track_top + (max_scroll_y > 0.0f ? travel * (scroll_y / max_scroll_y) : 0.0f);

    // Wide invisible hit area for comfortable mouse grabbing
    track_rect = D2D1::RectF(right_x - 14.0f, track_top, right_x, track_bottom);
    thumb_rect = D2D1::RectF(right_x - 14.0f, thumb_y, right_x, thumb_y + thumb_h);

    const bool expanded = hovered || dragging;
    const float vis_w = expanded ? 7.0f : 4.0f;
    const float vis_r = vis_w * 0.5f;
    const float vis_right = right_x - 3.0f;
    const float vis_left = vis_right - vis_w;

    if (expanded) {
        brush->SetColor(theme.hover);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vis_left - 1.0f, track_top, vis_right + 1.0f, track_bottom), vis_r + 1.0f, vis_r + 1.0f), brush);
    }

    brush->SetColor(expanded ? theme.scrollbar_thumb_hover : theme.scrollbar_thumb);
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(vis_left, thumb_y, vis_right, thumb_y + thumb_h), vis_r, vis_r), brush);
}

float measure_text_width(
    IDWriteFactory* dwrite_factory,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float max_w)
{
    if (!dwrite_factory || !fmt || text.empty()) return 0.0f;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_factory->CreateTextLayout(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            fmt,
            max_w,
            100.0f,
            layout.GetAddressOf()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS tm{};
    if (FAILED(layout->GetMetrics(&tm))) return 0.0f;
    return tm.widthIncludingTrailingWhitespace;
}

float measure_text_height(
    IDWriteFactory* dwrite_factory,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float max_w)
{
    if (!dwrite_factory || !fmt || text.empty()) return 0.0f;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_factory->CreateTextLayout(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            fmt,
            std::max(1.0f, max_w),
            4000.0f,
            layout.GetAddressOf()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS tm{};
    if (FAILED(layout->GetMetrics(&tm))) return 0.0f;
    return tm.height;
}

void draw_rounded_button(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& r,
    const wchar_t* label,
    const ButtonVisualState& state,
    IDWriteTextFormat* fmt)
{
    D2D1_ROUNDED_RECT rr{r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};
    if (state.disabled) {
        brush->SetColor(theme.surface_subtle);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(theme.line);
        rt->DrawRoundedRectangle(rr, brush, 1.0f);
        brush->SetColor(theme.disabled_text);
    } else if (state.danger) {
        brush->SetColor(state.pressed ? theme.danger : theme.danger_soft);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(theme.danger);
        rt->DrawRoundedRectangle(rr, brush, 1.0f);
        brush->SetColor(state.pressed ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f) : theme.danger);
    } else if (state.active) {
        brush->SetColor(theme.accent_soft);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(theme.accent);
        rt->DrawRoundedRectangle(rr, brush, 1.0f);
        brush->SetColor(theme.accent);
    } else {
        brush->SetColor(state.pressed ? theme.card_pressed : (state.hovered ? theme.card_hover : theme.card));
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(state.hovered ? theme.muted : theme.card_border);
        rt->DrawRoundedRectangle(rr, brush, state.hovered ? 0.7f : 1.0f);
        brush->SetColor(theme.text);
    }
    rt->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmt, r, brush);
}

void draw_accent_button(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& r,
    const wchar_t* label,
    bool hovered,
    bool pressed,
    bool danger,
    IDWriteTextFormat* fmt)
{
    D2D1_ROUNDED_RECT rr{r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};
    if (danger) {
        brush->SetColor(pressed ? ThemeTokens::rgba(0x991B1B, 1.0f) : theme.danger);
    } else {
        brush->SetColor(pressed ? theme.accent_pressed : (hovered ? theme.accent_hover : theme.accent));
    }
    rt->FillRoundedRectangle(rr, brush);
    brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    rt->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmt, r, brush);
}

void draw_toggle_switch(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& track,
    bool on,
    bool disabled)
{
    float r = (track.bottom - track.top) * 0.5f;
    float alpha = disabled ? 0.42f : 1.0f;
    if (on) {
        D2D1_COLOR_F bg = theme.accent;
        bg.a *= alpha;
        brush->SetColor(bg);
        rt->FillRoundedRectangle(D2D1::RoundedRect(track, r, r), brush);
        D2D1_COLOR_F knob = D2D1::ColorF(1.0f, 1.0f, 1.0f, alpha);
        brush->SetColor(knob);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(track.right - r, (track.top + track.bottom) * 0.5f), r - 3.5f, r - 3.5f), brush);
    } else {
        D2D1_COLOR_F bg = theme.hover;
        bg.a *= alpha;
        brush->SetColor(bg);
        rt->FillRoundedRectangle(D2D1::RoundedRect(track, r, r), brush);
        D2D1_COLOR_F bd = disabled ? theme.disabled_text : theme.muted;
        bd.a *= alpha;
        brush->SetColor(bd);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(track, r, r), brush, 1.0f);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(track.left + r, (track.top + track.bottom) * 0.5f), r - 4.0f, r - 4.0f), brush);
    }
}

void draw_asset_icon(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const UiAssetRow& row,
    float cx,
    float cy,
    float size)
{
    float hs = size * 0.5f;
    D2D1_COLOR_F col = theme.icon_file;
    if (row.kind == GS_ASSET_GIS_DATASET || row.kind == GS_ASSET_GIS_CONTAINER) {
        if (row.container_type == GS_CONTAINER_FILEGDB) col = theme.icon_gdb;
        else if (row.container_type == GS_CONTAINER_PERSONALGDB) col = theme.icon_mdb;
        else col = theme.icon_shp;
    } else if (row.kind == GS_ASSET_DIRECTORY) {
        col = theme.icon_dir;
    }
    D2D1_COLOR_F bg = col;
    bg.a = theme.is_dark ? 0.19f : 0.12f;
    brush->SetColor(bg);
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - hs, cy - hs, cx + hs, cy + hs), 6.0f, 6.0f), brush);
    brush->SetColor(col);
    if (row.kind == GS_ASSET_DIRECTORY) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.5f, cy - 3.0f, cx + 5.5f, cy + 4.5f), 1.5f, 1.5f), brush, 1.4f);
    } else if (row.kind == GS_ASSET_GIS_DATASET) {
        if (row.dataset_geometry == GS_GEOM_POINT || row.dataset_geometry == GS_GEOM_MULTIPOINT) {
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.4f, 3.4f), brush);
        } else if (row.dataset_geometry == GS_GEOM_POLYLINE) {
            rt->DrawLine(D2D1::Point2F(cx - 5.0f, cy + 3.0f), D2D1::Point2F(cx - 1.0f, cy - 3.0f), brush, 1.6f);
            rt->DrawLine(D2D1::Point2F(cx - 1.0f, cy - 3.0f), D2D1::Point2F(cx + 5.0f, cy + 2.0f), brush, 1.6f);
        } else {
            rt->DrawRectangle(D2D1::RectF(cx - 4.8f, cy - 4.2f, cx + 4.8f, cy + 4.2f), brush, 1.5f);
        }
    } else if (row.kind == GS_ASSET_GIS_CONTAINER) {
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 3.0f), 5.0f, 2.2f), brush, 1.3f);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 3.0f), 5.0f, 2.2f), brush, 1.3f);
    } else {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 4.0f, cy - 5.0f, cx + 4.0f, cy + 5.0f), 1.0f, 1.0f), brush, 1.3f);
    }
}

D2D1_COLOR_F badge_accent_color(const ThemeTokens& theme, const UiAssetRow& row) noexcept {
    if (row.kind == GS_ASSET_GIS_DATASET) {
        switch (row.dataset_geometry) {
            case GS_GEOM_POINT:
            case GS_GEOM_MULTIPOINT: return theme.badge_point;
            case GS_GEOM_POLYLINE:   return theme.badge_polyline;
            case GS_GEOM_POLYGON:    return theme.badge_polygon;
            case GS_GEOM_TABLE:      return theme.badge_table;
            default:                 return theme.icon_shp;
        }
    }
    if (row.kind == GS_ASSET_GIS_CONTAINER) {
        if (row.container_type == GS_CONTAINER_FILEGDB) return theme.icon_gdb;
        if (row.container_type == GS_CONTAINER_PERSONALGDB) return theme.icon_mdb;
        return theme.icon_shp;
    }
    if (row.kind == GS_ASSET_DIRECTORY) return theme.icon_dir;
    return theme.badge_doc;
}

void draw_pill_badge(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& rect,
    const wchar_t* label,
    const D2D1_COLOR_F& accent,
    IDWriteTextFormat* fmt)
{
    D2D1_COLOR_F bg = accent;
    bg.a = theme.is_dark ? 0.19f : 0.11f;
    float radius = (rect.bottom - rect.top) * 0.5f;
    brush->SetColor(bg);
    rt->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), brush);
    brush->SetColor(accent);
    rt->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmt, rect, brush);
}

void draw_highlighted_text(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dwrite_factory,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const std::wstring& text,
    const std::vector<std::wstring>& lower_tokens,
    IDWriteTextFormat* fmt,
    const D2D1_RECT_F& rect,
    TextLayoutCache* cache)
{
    if (text.empty()) return;
    const float max_w = std::max(1.0f, rect.right - rect.left);
    const float max_h = std::max(1.0f, rect.bottom - rect.top);

    IDWriteTextLayout* layout = nullptr;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> owned;
    if (cache) {
        layout = cache->get_or_create(dwrite_factory, fmt, text, max_w, max_h);
    } else if (dwrite_factory && fmt) {
        if (SUCCEEDED(dwrite_factory->CreateTextLayout(
                text.c_str(), static_cast<UINT32>(text.size()), fmt, max_w, max_h, owned.GetAddressOf()))) {
            layout = owned.Get();
        }
    }
    if (!layout) {
        brush->SetColor(theme.text);
        rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, brush);
        return;
    }

    if (!lower_tokens.empty()) {
        auto ranges = find_highlight_ranges(text, lower_tokens);
        if (!ranges.empty()) {
            brush->SetColor(theme.accent_soft);
            for (const auto& rg : ranges) {
                DWRITE_HIT_TEST_METRICS htm{};
                UINT32 actual = 0;
                if (SUCCEEDED(layout->HitTestTextRange(rg.start, rg.length, rect.left, rect.top, &htm, 1, &actual)) && actual > 0) {
                    D2D1_RECT_F hr = D2D1::RectF(
                        std::max(rect.left, htm.left - 1.5f),
                        htm.top + 1.0f,
                        std::min(rect.right, htm.left + htm.width + 1.5f),
                        htm.top + htm.height - 1.0f);
                    if (hr.right > hr.left) {
                        rt->FillRoundedRectangle(D2D1::RoundedRect(hr, 3.0f, 3.0f), brush);
                    }
                }
            }
        }
    }
    brush->SetColor(theme.text);
    rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout, brush);
}

void draw_close_x(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const D2D1_COLOR_F& color,
    const D2D1_RECT_F& r,
    float half_arm,
    float stroke)
{
    brush->SetColor(color);
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    rt->DrawLine(D2D1::Point2F(cx - half_arm, cy - half_arm), D2D1::Point2F(cx + half_arm, cy + half_arm), brush, stroke);
    rt->DrawLine(D2D1::Point2F(cx + half_arm, cy - half_arm), D2D1::Point2F(cx - half_arm, cy + half_arm), brush, stroke);
}

void draw_tooltip(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dwrite_factory,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float anchor_x,
    float anchor_y,
    float viewport_w,
    float viewport_h)
{
    if (text.empty()) return;
    const float max_box_w = std::min(560.0f, std::max(160.0f, viewport_w - 24.0f));
    const float pad_x = 10.0f;
    const float pad_y = 6.0f;
    float tw = measure_text_width(dwrite_factory, fmt, text, max_box_w - pad_x * 2.0f);
    float box_w = std::min(max_box_w, std::max(80.0f, tw + pad_x * 2.0f + 4.0f));
    float th = measure_text_height(dwrite_factory, fmt, text, box_w - pad_x * 2.0f);
    float box_h = std::max(26.0f, th + pad_y * 2.0f);

    float x = std::clamp(anchor_x, 8.0f, std::max(8.0f, viewport_w - box_w - 8.0f));
    float y = anchor_y + 16.0f;
    if (y + box_h > viewport_h - 8.0f) {
        y = std::max(8.0f, anchor_y - box_h - 8.0f);
    }

    D2D1_RECT_F tr = D2D1::RectF(x, y, x + box_w, y + box_h);
    D2D1_ROUNDED_RECT rr{tr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};

    // Subtle elevation shadow
    brush->SetColor(ThemeTokens::rgba(0x000000, theme.is_dark ? 0.36f : 0.12f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, tr.top + 2.0f, tr.right, tr.bottom + 2.0f), ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);

    D2D1_COLOR_F bg = theme.card;
    bg.a = 0.98f;
    brush->SetColor(bg);
    rt->FillRoundedRectangle(rr, brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(rr, brush, 1.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt,
        D2D1::RectF(tr.left + pad_x, tr.top + pad_y, tr.right - pad_x, tr.bottom - pad_y), brush);
}

} // namespace gsnative
