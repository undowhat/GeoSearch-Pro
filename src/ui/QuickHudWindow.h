#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../app/AppSettings.h"
#include "../core/CoreHost.h"
#include "ThemeTokens.h"

namespace gsnative {

// Spotlight / Raycast style frameless Mica Quick Search HUD on an isolated SearchChannel::Hud.
class QuickHudWindow {
public:
    QuickHudWindow() = default;
    ~QuickHudWindow();

    bool create(
        HINSTANCE hinstance,
        CoreHost* core,
        const AppSettings* settings,
        ID2D1Factory* d2d_factory,
        IDWriteFactory* dwrite_factory,
        const std::wstring& font_family,
        const ThemeTokens& theme,
        std::function<void(const std::wstring&)> on_open_in_main);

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
    void update_dpi(UINT new_dpi);
    void layout_edit();
    void resize_to_results(size_t count);
    void render();
    void open_selected(bool locate_only);
    void copy_selected_path();
    void submit_hud_search();
    int hit_test_row(float y_dip) const noexcept;
    void ensure_row_visible(int idx) noexcept;

    HWND hwnd_{nullptr};
    HWND edit_{nullptr};
    HFONT edit_font_{nullptr};
    UINT font_dpi_{0};
    HBRUSH edit_bg_{nullptr};

    CoreHost* core_{nullptr};
    const AppSettings* settings_{nullptr};
    ID2D1Factory* d2d_factory_{nullptr};
    IDWriteFactory* dwrite_factory_{nullptr};
    std::wstring font_family_{L"Segoe UI"};
    std::function<void(const std::wstring&)> on_open_in_main_;

    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_badge_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_center_;

    ThemeTokens theme_{};
    bool mica_active_{false};
    UINT dpi_{96};
    float dpi_scale_{1.0f};
    std::wstring query_;
    std::vector<std::wstring> query_tokens_;
    std::shared_ptr<const ResultSnapshot> snap_;
    int selected_row_{0};
    int hovered_row_{-1};
    int scroll_offset_{0};
    bool tracking_leave_{false};
    bool visible_{false};
    bool copied_flash_{false};
};

} // namespace gsnative
