#include "QuickHudWindow.h"

#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace gsnative {

namespace {
constexpr wchar_t kHudClass[] = L"GeoSearchQuickHudWindow";
constexpr float kHudWidth = 680.0f;
constexpr float kBarHeight = 62.0f;
constexpr float kRowH = 44.0f;
constexpr size_t kMaxVisibleRows = 8;
} // namespace

QuickHudWindow::~QuickHudWindow() {
    if (hwnd_) DestroyWindow(hwnd_);
    if (edit_font_) DeleteObject(edit_font_);
    if (edit_bg_) DeleteObject(edit_bg_);
}

bool QuickHudWindow::create(
    HINSTANCE hinstance,
    CoreHost* core,
    ID2D1Factory* d2d_factory,
    IDWriteFactory* dwrite_factory,
    const ThemeTokens& theme)
{
    core_ = core;
    d2d_factory_ = d2d_factory;
    dwrite_factory_ = dwrite_factory;
    theme_ = theme;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &QuickHudWindow::wnd_proc;
    wc.hInstance = hinstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHudClass;
    RegisterClassExW(&wc);

    dwrite_factory_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.5f, L"zh-CN", fmt_title_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_small_.ReleaseAndGetAddressOf());
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (fmt_title_) { fmt_title_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); fmt_title_->SetTrimming(&trim, nullptr); }
    if (fmt_small_) { fmt_small_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); fmt_small_->SetTrimming(&trim, nullptr); }

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    UINT dpi = GetDpiForSystem();
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static auto fn = reinterpret_cast<GetDpiForMonitorFn>(
        GetProcAddress(GetModuleHandleW(L"shcore.dll"), "GetDpiForMonitor"));
    if (fn) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx > 0) dpi = dx;
    }
    dpi_ = dpi;
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    int pw = static_cast<int>(kHudWidth * dpi_scale_);
    int ph = static_cast<int>(kBarHeight * dpi_scale_);
    int x = (mi.rcWork.left + mi.rcWork.right - pw) / 2;
    int y = mi.rcWork.top + static_cast<int>((mi.rcWork.bottom - mi.rcWork.top) * 0.20f);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kHudClass,
        L"Geo Search Quick",
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, pw, ph,
        nullptr,
        nullptr,
        hinstance,
        this);
    if (!hwnd_) return false;

    dpi_ = GetDpiForWindow(hwnd_);
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    edit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        static_cast<int>(48 * dpi_scale_),
        static_cast<int>(19 * dpi_scale_),
        static_cast<int>((kHudWidth - 72) * dpi_scale_),
        static_cast<int>(26 * dpi_scale_),
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(2001)),
        hinstance,
        nullptr);

    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"快速搜索地理资产、拼音或文件... (Esc 隐藏)"));
    SetWindowSubclass(edit_, &QuickHudWindow::edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));

    apply_theme();
    return true;
}

void QuickHudWindow::set_theme(const ThemeTokens& theme) {
    theme_ = theme;
    if (hwnd_) apply_theme();
}

void QuickHudWindow::apply_theme() {
    BOOL dark = theme_.is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    int backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
    DwmSetWindowAttribute(hwnd_, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    MARGINS m{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_, &m);

    if (edit_bg_) DeleteObject(edit_bg_);
    edit_bg_ = CreateSolidBrush(theme_.is_dark ? RGB(0x22, 0x25, 0x2B) : RGB(0xFC, 0xFD, 0xFF));

    if (edit_font_) DeleteObject(edit_font_);
    edit_font_ = CreateFontW(-static_cast<int>(17.0f * dpi_scale_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text");
    if (edit_) {
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        InvalidateRect(edit_, nullptr, TRUE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickHudWindow::toggle() {
    if (visible_) hide();
    else show();
}

void QuickHudWindow::show() {
    if (!hwnd_) return;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    int pw = static_cast<int>(kHudWidth * dpi_scale_);
    int ph = static_cast<int>(kBarHeight * dpi_scale_);
    int x = (mi.rcWork.left + mi.rcWork.right - pw) / 2;
    int y = mi.rcWork.top + static_cast<int>((mi.rcWork.bottom - mi.rcWork.top) * 0.20f);
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, pw, ph, SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd_);
    SetFocus(edit_);
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    visible_ = true;
    if (!query_.empty() && core_) {
        core_->submit_search(query_, GS_ASSET_KIND_MASK_ALL, 20, 0, hwnd_);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickHudWindow::hide() {
    if (!hwnd_) return;
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
    // Free GPU render target while hidden to keep idle memory ultra-low
    brush_.Reset();
    rt_.Reset();
}

void QuickHudWindow::resize_to_results(size_t count) {
    if (!hwnd_ || !visible_) return;
    size_t shown = query_.empty() ? 0 : std::min(count, kMaxVisibleRows);
    float h_dip = kBarHeight + (shown > 0 ? (static_cast<float>(shown) * kRowH + 10.0f) : 0.0f);
    int pw = static_cast<int>(kHudWidth * dpi_scale_);
    int ph = static_cast<int>(h_dip * dpi_scale_);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, pw, ph, SWP_NOMOVE | SWP_NOACTIVATE);
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(pw), static_cast<UINT32>(ph)));
}

void QuickHudWindow::open_selected(bool locate_only) {
    if (!core_) return;
    auto snap = core_->get_results();
    if (!snap || snap->rows.empty()) return;
    size_t idx = static_cast<size_t>(std::clamp(selected_row_, 0, static_cast<int>(snap->rows.size()) - 1));
    const auto& row = snap->rows[idx];
    hide();
    if (row.full_path.empty()) return;
    if (locate_only || row.kind == GS_ASSET_GIS_DATASET) {
        std::wstring param = L"/select,\"" + row.full_path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(nullptr, L"open", row.full_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

LRESULT CALLBACK QuickHudWindow::edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<QuickHudWindow*>(ref);
    if (msg == WM_KEYDOWN && self) {
        if (wparam == VK_ESCAPE) {
            self->hide();
            return 0;
        }
        if (wparam == VK_RETURN) {
            self->open_selected((GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        if (wparam == VK_DOWN) {
            auto snap = self->core_ ? self->core_->get_results() : nullptr;
            int mx = snap ? static_cast<int>(std::min(snap->rows.size(), kMaxVisibleRows)) - 1 : 0;
            if (self->selected_row_ < mx) {
                self->selected_row_++;
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        if (wparam == VK_UP) {
            if (self->selected_row_ > 0) {
                self->selected_row_--;
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            }
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK QuickHudWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    QuickHudWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = reinterpret_cast<QuickHudWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<QuickHudWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT QuickHudWindow::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            SetTextColor(hdc, theme_.is_dark ? RGB(0xF3, 0xF4, 0xF6) : RGB(0x18, 0x1A, 0x1F));
            SetBkColor(hdc, theme_.is_dark ? RGB(0x22, 0x25, 0x2B) : RGB(0xFC, 0xFD, 0xFF));
            return reinterpret_cast<LRESULT>(edit_bg_);
        }
        case WM_COMMAND: {
            if (HIWORD(wparam) == EN_CHANGE && reinterpret_cast<HWND>(lparam) == edit_) {
                int len = GetWindowTextLengthW(edit_);
                query_.assign(static_cast<size_t>(std::max(0, len)), L'\0');
                if (len > 0) GetWindowTextW(edit_, query_.data(), len + 1);
                selected_row_ = 0;
                if (core_) core_->submit_search(query_, GS_ASSET_KIND_MASK_ALL, 20, 0, hwnd_);
                if (query_.empty()) resize_to_results(0);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_APP_RESULTS_READY: {
            auto snap = core_ ? core_->get_results() : nullptr;
            resize_to_results(snap ? snap->rows.size() : 0);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            if (y >= kBarHeight + 4.0f) {
                int idx = static_cast<int>((y - kBarHeight - 4.0f) / kRowH);
                selected_row_ = idx;
                open_selected(false);
            }
            return 0;
        }
        case WM_ACTIVATE: {
            if (LOWORD(wparam) == WA_INACTIVE && visible_) {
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

void QuickHudWindow::render() {
    if (!visible_ || !hwnd_ || !d2d_factory_) return;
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
    D2D1_SIZE_F sz = rt_->GetSize();
    D2D1_COLOR_F bg = theme_.is_dark ? ThemeTokens::rgba(0x22252B, 0.96f) : ThemeTokens::rgba(0xFCFDFF, 0.96f);
    rt_->Clear(bg);

    // Search glyph
    brush_->SetColor(theme_.accent);
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(26.0f, 30.0f), 7.0f, 7.0f), brush_.Get(), 2.0f);
    rt_->DrawLine(D2D1::Point2F(31.2f, 35.2f), D2D1::Point2F(36.0f, 40.0f), brush_.Get(), 2.0f);

    // Hairline border
    brush_->SetColor(theme_.card_border);
    rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, sz.width - 0.5f, sz.height - 0.5f), brush_.Get(), 1.0f);

    if (!query_.empty() && core_) {
        auto snap = core_->get_results();
        if (snap && !snap->rows.empty()) {
            brush_->SetColor(theme_.line);
            rt_->DrawLine(D2D1::Point2F(14.0f, kBarHeight), D2D1::Point2F(sz.width - 14.0f, kBarHeight), brush_.Get(), 1.0f);

            size_t shown = std::min(snap->rows.size(), kMaxVisibleRows);
            for (size_t i = 0; i < shown; ++i) {
                float y = kBarHeight + 4.0f + static_cast<float>(i) * kRowH;
                const auto& r = snap->rows[i];
                if (static_cast<int>(i) == selected_row_) {
                    brush_->SetColor(theme_.selection);
                    rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(8.0f, y + 1.0f, sz.width - 8.0f, y + kRowH - 1.0f), 7.0f, 7.0f), brush_.Get());
                }
                brush_->SetColor(theme_.text);
                rt_->DrawTextW(r.display_name.c_str(), static_cast<UINT32>(r.display_name.size()), fmt_title_.Get(),
                    D2D1::RectF(20.0f, y + 5.0f, sz.width - 20.0f, y + 24.0f), brush_.Get());
                brush_->SetColor(theme_.muted);
                rt_->DrawTextW(r.full_path.c_str(), static_cast<UINT32>(r.full_path.size()), fmt_small_.Get(),
                    D2D1::RectF(20.0f, y + 23.0f, sz.width - 20.0f, y + 40.0f), brush_.Get());
            }
        }
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        rt_.Reset();
    }
}

} // namespace gsnative
