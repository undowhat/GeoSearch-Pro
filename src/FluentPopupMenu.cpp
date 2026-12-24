#include "FluentPopupMenu.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <algorithm>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

namespace gsnative {

namespace {

constexpr wchar_t kMenuClass[] = L"GeoSearchFluentPopupMenu";
constexpr float kItemH = 34.0f;
constexpr float kSepH = 9.0f;
constexpr float kPadV = 6.0f;

void ensure_menu_class(HINSTANCE hi, WNDPROC proc) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMenuClass;
    RegisterClassExW(&wc);
    registered = true;
}

} // namespace

FluentPopupMenu::~FluentPopupMenu() {
    hide();
}

void FluentPopupMenu::hide() {
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        brush_.Reset();
        rt_.Reset();
        DestroyWindow(h);
    }
}

void FluentPopupMenu::show(
    HINSTANCE hinstance,
    HWND owner_hwnd,
    const ThemeTokens& theme,
    ID2D1Factory* d2d_factory,
    IDWriteFactory* dwrite_factory,
    POINT screen_pt,
    std::vector<PopupMenuItem> items,
    std::function<void(int)> on_select)
{
    hide();
    if (items.empty() || !d2d_factory || !dwrite_factory) return;

    ensure_menu_class(hinstance, &FluentPopupMenu::wnd_proc);

    owner_hwnd_ = owner_hwnd;
    theme_ = theme;
    d2d_factory_ = d2d_factory;
    dwrite_factory_ = dwrite_factory;
    items_ = std::move(items);
    on_select_ = std::move(on_select);
    hovered_index_ = -1;

    dpi_ = owner_hwnd ? GetDpiForWindow(owner_hwnd) : 96;
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    dwrite_factory_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"zh-CN", fmt_label_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_shortcut_.ReleaseAndGetAddressOf());
    if (fmt_label_) fmt_label_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_shortcut_) {
        fmt_shortcut_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt_shortcut_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    height_dip_ = kPadV * 2.0f;
    for (const auto& it : items_) {
        height_dip_ += it.is_separator ? kSepH : kItemH;
    }

    int px_w = static_cast<int>(width_dip_ * dpi_scale_);
    int px_h = static_cast<int>(height_dip_ * dpi_scale_);

    // Clamp to monitor work area
    HMONITOR mon = MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    int x = screen_pt.x;
    int y = screen_pt.y;
    if (x + px_w > mi.rcWork.right) x = mi.rcWork.right - px_w - 4;
    if (y + px_h > mi.rcWork.bottom) y = screen_pt.y - px_h;
    x = std::max<int>(mi.rcWork.left + 4, x);
    y = std::max<int>(mi.rcWork.top + 4, y);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kMenuClass,
        L"",
        WS_POPUP,
        x, y, px_w, px_h,
        owner_hwnd,
        nullptr,
        hinstance,
        this);
    if (!hwnd_) return;

    BOOL dark = theme_.is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int FluentPopupMenu::hit_test(float y_dip) const noexcept {
    float cur = kPadV;
    for (size_t i = 0; i < items_.size(); ++i) {
        float h = items_[i].is_separator ? kSepH : kItemH;
        if (!items_[i].is_separator && y_dip >= cur && y_dip < cur + h) {
            return static_cast<int>(i);
        }
        cur += h;
    }
    return -1;
}

LRESULT CALLBACK FluentPopupMenu::wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    FluentPopupMenu* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = reinterpret_cast<FluentPopupMenu*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<FluentPopupMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT FluentPopupMenu::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_MOUSEMOVE: {
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            int idx = hit_test(y);
            if (idx != hovered_index_) {
                hovered_index_ = idx;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            int idx = hit_test(y);
            if (idx >= 0 && idx < static_cast<int>(items_.size())) {
                int id = items_[static_cast<size_t>(idx)].id;
                auto cb = std::move(on_select_);
                hide();
                if (cb) cb(id);
            } else {
                hide();
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wparam == VK_ESCAPE) {
                hide();
                return 0;
            }
            break;
        }
        case WM_ACTIVATE: {
            if (LOWORD(wparam) == WA_INACTIVE) {
                hide();
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd_, msg, wparam, lparam);
}

void FluentPopupMenu::render() {
    if (!hwnd_ || !d2d_factory_) return;
    if (!rt_) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        D2D1_SIZE_U sz = D2D1::SizeU(std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom));
        D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(d2d_factory_->CreateHwndRenderTarget(rtp, D2D1::HwndRenderTargetProperties(hwnd_, sz), rt_.GetAddressOf()))) {
            return;
        }
        rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        rt_->CreateSolidColorBrush(theme_.text, brush_.GetAddressOf());
    }

    rt_->BeginDraw();
    D2D1_COLOR_F bg = theme_.card;
    bg.a = 1.0f;
    rt_->Clear(bg);

    // Subtle hairline border
    brush_->SetColor(theme_.card_border);
    rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width_dip_ - 0.5f, height_dip_ - 0.5f), brush_.Get(), 1.0f);

    float y = kPadV;
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        if (it.is_separator) {
            brush_->SetColor(theme_.line);
            rt_->DrawLine(D2D1::Point2F(10.0f, y + kSepH * 0.5f), D2D1::Point2F(width_dip_ - 10.0f, y + kSepH * 0.5f), brush_.Get(), 1.0f);
            y += kSepH;
            continue;
        }
        if (static_cast<int>(i) == hovered_index_) {
            brush_->SetColor(theme_.hover);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(5.0f, y + 1.0f, width_dip_ - 5.0f, y + kItemH - 1.0f), 6.0f, 6.0f), brush_.Get());
        }
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), fmt_label_.Get(),
            D2D1::RectF(14.0f, y, width_dip_ - 68.0f, y + kItemH), brush_.Get());
        if (!it.shortcut.empty()) {
            brush_->SetColor(theme_.muted);
            rt_->DrawTextW(it.shortcut.c_str(), static_cast<UINT32>(it.shortcut.size()), fmt_shortcut_.Get(),
                D2D1::RectF(width_dip_ - 76.0f, y, width_dip_ - 14.0f, y + kItemH), brush_.Get());
        }
        y += kItemH;
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        rt_.Reset();
    }
}

} // namespace gsnative
