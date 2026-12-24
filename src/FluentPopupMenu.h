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

struct PopupMenuItem {
    int id{0};
    std::wstring label;
    std::wstring shortcut;
    bool is_separator{false};
};

// Frameless Fluent 2 Direct2D popup menu (used for both result context menu and system tray menu).
// Zero legacy unthemed Win32 menus!
class FluentPopupMenu {
public:
    FluentPopupMenu() = default;
    ~FluentPopupMenu();

    void show(
        HINSTANCE hinstance,
        HWND owner_hwnd,
        const ThemeTokens& theme,
        ID2D1Factory* d2d_factory,
        IDWriteFactory* dwrite_factory,
        POINT screen_pt,
        std::vector<PopupMenuItem> items,
        std::function<void(int)> on_select);

    void hide();

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(UINT msg, WPARAM wparam, LPARAM lparam);
    void render();
    int hit_test(float y_dip) const noexcept;

    HWND hwnd_{nullptr};
    HWND owner_hwnd_{nullptr};
    ThemeTokens theme_{};
    ID2D1Factory* d2d_factory_{nullptr};
    IDWriteFactory* dwrite_factory_{nullptr};
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_shortcut_;

    std::vector<PopupMenuItem> items_;
    std::function<void(int)> on_select_;
    int hovered_index_{-1};
    UINT dpi_{96};
    float dpi_scale_{1.0f};
    float width_dip_{212.0f};
    float height_dip_{100.0f};
};

} // namespace gsnative
