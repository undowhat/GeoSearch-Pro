#pragma once

#include <d2d1.h>
#include <dwrite.h>

#include <string>
#include <vector>

#include "../core/CoreHost.h"
#include "D2DContext.h"
#include "ThemeTokens.h"

namespace gsnative {

struct HitRect {
    D2D1_RECT_F rect{};
    int id{0};
    int payload{0};
    bool hand_cursor{true};
};

struct ButtonVisualState {
    bool active{false};
    bool hovered{false};
    bool pressed{false};
    bool disabled{false};
    bool danger{false};
};

// Interactive Fluent 2 overlay scrollbar with hover widening, thumb drag, track paging, and ensure_visible.
struct ScrollbarState {
    float scroll_y{0.0f};
    float max_scroll_y{0.0f};
    float viewport_h{1.0f};
    float content_h{0.0f};
    D2D1_RECT_F track_rect{};
    D2D1_RECT_F thumb_rect{};
    bool hovered{false};
    bool dragging{false};
    float drag_offset_y{0.0f};

    void update_bounds(float new_content_h, float new_viewport_h) noexcept;
    void clamp() noexcept;
    void scroll_by(float delta_y) noexcept;
    void ensure_visible(float item_top, float item_bottom) noexcept;
    bool hit_test_thumb(float x, float y) const noexcept;
    bool hit_test_track(float x, float y) const noexcept;
    bool on_mouse_down(float x, float y) noexcept;
    bool on_mouse_move(float x, float y) noexcept;
    bool on_mouse_up() noexcept;
    void draw(
        ID2D1RenderTarget* rt,
        ID2D1SolidColorBrush* brush,
        const ThemeTokens& theme,
        float right_x,
        float top,
        float bottom) noexcept;
};

inline bool point_in_rect(const D2D1_RECT_F& r, float x, float y) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

float measure_text_width(
    IDWriteFactory* dwrite_factory,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float max_w = 1200.0f);

float measure_text_height(
    IDWriteFactory* dwrite_factory,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float max_w);

void draw_rounded_button(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& r,
    const wchar_t* label,
    const ButtonVisualState& state,
    IDWriteTextFormat* fmt);

void draw_accent_button(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& r,
    const wchar_t* label,
    bool hovered,
    bool pressed,
    bool danger,
    IDWriteTextFormat* fmt);

void draw_toggle_switch(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& track,
    bool on,
    bool disabled = false);

void draw_asset_icon(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const UiAssetRow& row,
    float cx,
    float cy,
    float size);

D2D1_COLOR_F badge_accent_color(const ThemeTokens& theme, const UiAssetRow& row) noexcept;

void draw_pill_badge(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const D2D1_RECT_F& rect,
    const wchar_t* label,
    const D2D1_COLOR_F& accent,
    IDWriteTextFormat* fmt);

void draw_highlighted_text(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dwrite_factory,
    ID2D1SolidColorBrush* brush,
    const ThemeTokens& theme,
    const std::wstring& text,
    const std::vector<std::wstring>& lower_tokens,
    IDWriteTextFormat* fmt,
    const D2D1_RECT_F& rect,
    TextLayoutCache* cache = nullptr);

void draw_close_x(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brush,
    const D2D1_COLOR_F& color,
    const D2D1_RECT_F& r,
    float half_arm = 4.0f,
    float stroke = 1.3f);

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
    float viewport_h);

} // namespace gsnative
