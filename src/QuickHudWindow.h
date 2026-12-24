#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include "CoreHost.h"
#include "ThemeTokens.h"

namespace gsnative {

// Spotlight / Raycast style frameless Mica Quick Search HUD sharing the main CoreHost.
class QuickHudWindow {
public:
    QuickHudWindow() = default;
    ~QuickHudWindow();

    bool create(
        HINSTANCE hinstance,
        CoreHost* core,
        ID2D1Factory* d2d_factory,
        IDWriteFactory* dwrite_factory,
        const ThemeTokens& theme);

    void toggle();
    void show();
    void hide();
    void set_theme(const ThemeTokens& theme);
    HWND hwnd() const noexcept { return hwnd_; }

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR uid, DWORD_PTR ref);
    LRESULT handle_message(UINT msg, WPARAM wparam, LPARAM lparam);

    void apply_theme();
    void resize_to_results(size_t count);
    void render();
    void open_selected(bool locate_only);

    HWND hwnd_{nullptr};
    HWND edit_{nullptr};
    HFONT edit_font_{nullptr};
    HBRUSH edit_bg_{nullptr};

    CoreHost* core_{nullptr};
    ID2D1Factory* d2d_factory_{nullptr};
    IDWriteFactory* dwrite_factory_{nullptr};
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_;

    ThemeTokens theme_{};
    UINT dpi_{96};
    float dpi_scale_{1.0f};
    std::wstring query_;
    int selected_row_{0};
    bool visible_{false};
};

} // namespace gsnative
