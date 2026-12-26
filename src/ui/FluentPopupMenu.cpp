#include "FluentPopupMenu.h"

#include "D2DContext.h"
#include "UiPrimitives.h"

#include <windowsx.h>
#include <algorithm>

namespace gsnative {

namespace {

constexpr wchar_t kMenuClass[] = L"GeoSearchFluentPopupMenu";
constexpr float kItemH = 34.0f;
constexpr float kSepH = 9.0f;
constexpr float kPadV = 6.0f;
constexpr float kMinMenuW = 200.0f;
constexpr float kMaxMenuW = 340.0f;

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
    hide(false);
}

void FluentPopupMenu::hide(bool invoke_close) {
    if (!hwnd_) return;
    HWND h = hwnd_;
    hwnd_ = nullptr;
    auto close_cb = std::move(on_close_);
    on_close_ = nullptr;
    on_select_ = nullptr;
    tracking_leave_ = false;
    brush_.Reset();
    rt_.Reset();
    DestroyWindow(h);
    if (invoke_close && close_cb) {
        close_cb();
    }
}

void FluentPopupMenu::show(
    HINSTANCE hinstance,
    HWND owner_hwnd,
    const ThemeTokens& theme,
    ID2D1Factory* d2d_factory,
    IDWriteFactory* dwrite_factory,
    const std::wstring& font_family,
    POINT screen_pt,
    std::vector<PopupMenuItem> items,
    std::function<void(int)> on_select,
    std::function<void()> on_close)
{
    hide(false);
    if (items.empty() || !d2d_factory || !dwrite_factory) return;

    ensure_menu_class(hinstance, &FluentPopupMenu::wnd_proc);

    owner_hwnd_ = owner_hwnd;
    theme_ = theme;
    d2d_factory_ = d2d_factory;
    dwrite_factory_ = dwrite_factory;
    items_ = std::move(items);
    on_select_ = std::move(on_select);
    on_close_ = std::move(on_close);
    hovered_index_ = -1;
    tracking_leave_ = false;

    dpi_ = owner_hwnd ? GetDpiForWindow(owner_hwnd) : GetDpiForSystem();
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    const wchar_t* fam = font_family.empty() ? L"Segoe UI" : font_family.c_str();
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"zh-CN", fmt_label_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_shortcut_.ReleaseAndGetAddressOf());
    if (fmt_label_) fmt_label_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_shortcut_) {
        fmt_shortcut_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt_shortcut_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    float max_label_w = 0.0f;
    float max_sc_w = 0.0f;
    height_dip_ = kPadV * 2.0f;
    for (const auto& it : items_) {
        height_dip_ += it.is_separator ? kSepH : kItemH;
        if (!it.is_separator) {
            max_label_w = std::max(max_label_w, measure_text_width(dwrite_factory_, fmt_label_.Get(), it.label, 300.0f));
            if (!it.shortcut.empty()) {
                max_sc_w = std::max(max_sc_w, measure_text_width(dwrite_factory_, fmt_shortcut_.Get(), it.shortcut, 120.0f));
            }
        }
    }
    float content_w = 28.0f + max_label_w + (max_sc_w > 0.0f ? (22.0f + max_sc_w) : 12.0f);
    width_dip_ = std::clamp(content_w, kMinMenuW, kMaxMenuW);

    int px_w = static_cast<int>(width_dip_ * dpi_scale_);
    int px_h = static_cast<int>(height_dip_ * dpi_scale_);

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

    D2DContext::apply_window_backdrop(hwnd_, theme_.is_dark, false, theme_.caption_colorref());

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

void FluentPopupMenu::move_highlight(int dir) noexcept {
    if (items_.empty()) return;
    int n = static_cast<int>(items_.size());
    int cur = hovered_index_;
    for (int step = 0; step < n; ++step) {
        if (cur < 0) cur = (dir > 0) ? 0 : (n - 1);
        else cur = (cur + dir + n) % n;
        if (!items_[static_cast<size_t>(cur)].is_separator) {
            hovered_index_ = cur;
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
}

void FluentPopupMenu::activate_item(int idx) {
    if (idx < 0 || idx >= static_cast<int>(items_.size()) || items_[static_cast<size_t>(idx)].is_separator) {
        hide(true);
        return;
    }
    int id = items_[static_cast<size_t>(idx)].id;
    auto sel_cb = std::move(on_select_);
    auto close_cb = std::move(on_close_);
    on_select_ = nullptr;
    on_close_ = nullptr;
    hide(false);
    if (close_cb) close_cb();
    if (sel_cb) sel_cb(id);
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
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT FluentPopupMenu::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_SETCURSOR: {
            if (LOWORD(lparam) == HTCLIENT && hovered_index_ >= 0) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_leave_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                if (TrackMouseEvent(&tme)) tracking_leave_ = true;
            }
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            int idx = hit_test(y);
            if (idx != hovered_index_) {
                hovered_index_ = idx;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            tracking_leave_ = false;
            if (hovered_index_ != -1) {
                hovered_index_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            activate_item(hit_test(y));
            return 0;
        }
        case WM_KEYDOWN: {
            if (wparam == VK_ESCAPE) {
                hide(true);
                return 0;
            }
            if (wparam == VK_DOWN) {
                move_highlight(1);
                return 0;
            }
            if (wparam == VK_UP) {
                move_highlight(-1);
                return 0;
            }
            if (wparam == VK_RETURN && hovered_index_ >= 0) {
                activate_item(hovered_index_);
                return 0;
            }
            break;
        }
        case WM_ACTIVATE: {
            if (LOWORD(wparam) == WA_INACTIVE) {
                hide(true);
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
        D2D1_SIZE_U sz = D2D1::SizeU(
            static_cast<UINT32>(std::max<LONG>(1, rc.right)),
            static_cast<UINT32>(std::max<LONG>(1, rc.bottom)));
        D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(d2d_factory_->CreateHwndRenderTarget(rtp, D2D1::HwndRenderTargetProperties(hwnd_, sz), rt_.GetAddressOf()))) {
            return;
        }
        rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        rt_->CreateSolidColorBrush(theme_.text, brush_.GetAddressOf());
    }

    rt_->BeginDraw();
    D2D1_COLOR_F bg = theme_.card;
    bg.a = 1.0f;
    rt_->Clear(bg);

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
        float label_right = it.shortcut.empty() ? (width_dip_ - 14.0f) : (width_dip_ - 82.0f);
        rt_->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), fmt_label_.Get(),
            D2D1::RectF(14.0f, y, label_right, y + kItemH), brush_.Get());
        if (!it.shortcut.empty()) {
            brush_->SetColor(theme_.muted);
            rt_->DrawTextW(it.shortcut.c_str(), static_cast<UINT32>(it.shortcut.size()), fmt_shortcut_.Get(),
                D2D1::RectF(width_dip_ - 96.0f, y, width_dip_ - 14.0f, y + kItemH), brush_.Get());
        }
        y += kItemH;
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        rt_.Reset();
    }
}

} // namespace gsnative
