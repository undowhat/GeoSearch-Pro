#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>

#include "ThemeTokens.h"

namespace gsnative {

// Non-activating Fluent 2 Direct2D search history popover anchored below the search pill.
// Never steals keyboard focus from the search EDIT control so typing immediately dismisses it.
class SearchHistoryPopup {
public:
    SearchHistoryPopup() = default;
    ~SearchHistoryPopup();

    void show(
        HINSTANCE hinstance,
        HWND owner_hwnd,
        const ThemeTokens& theme,
        ID2D1Factory* d2d_factory,
        IDWriteFactory* dwrite_factory,
        const std::wstring& font_family,
        RECT anchor_screen_rect,
        const std::vector<std::wstring>& items,
        std::function<void(const std::wstring&)> on_select,
        std::function<void(size_t)> on_delete,
        std::function<void()> on_clear);

    void update_items(const std::vector<std::wstring>& items);
    void hide();
    bool is_open() const noexcept { return hwnd_ != nullptr; }
    void set_theme(const ThemeTokens& theme);

    // Keyboard navigation forwarded from the search EDIT control.
    void move_selection(int delta) noexcept;
    bool activate_selected();
    bool delete_selected();

private:
    enum class HitZone : int {
        None   = 0,
        Clear  = 1,
        Row    = 2,
        Delete = 3
    };

    struct HitResult {
        HitZone zone{HitZone::None};
        int index{-1};
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(UINT msg, WPARAM wparam, LPARAM lparam);
    void reposition_and_size();
    void ensure_visible(int idx) noexcept;
    HitResult hit_test(float x_dip, float y_dip) const noexcept;
    D2D1_RECT_F clear_button_rect() const noexcept;
    D2D1_RECT_F row_delete_rect(size_t vis_idx) const noexcept;
    void render();

    HWND hwnd_{nullptr};
    HWND owner_hwnd_{nullptr};
    ThemeTokens theme_{};
    ID2D1Factory* d2d_factory_{nullptr};
    IDWriteFactory* dwrite_factory_{nullptr};
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_right_;

    RECT anchor_rect_{};
    std::vector<std::wstring> items_;
    std::function<void(const std::wstring&)> on_select_;
    std::function<void(size_t)> on_delete_;
    std::function<void()> on_clear_;

    int selected_index_{-1};
    int hovered_index_{-1};
    HitZone hovered_zone_{HitZone::None};
    int scroll_offset_{0};
    bool tracking_leave_{false};

    UINT dpi_{96};
    float dpi_scale_{1.0f};
    float width_dip_{360.0f};
    float height_dip_{120.0f};
};

} // namespace gsnative
