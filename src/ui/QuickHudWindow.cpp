#include "QuickHudWindow.h"

#include "../app/Formatters.h"
#include "D2DContext.h"
#include "UiPrimitives.h"

#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>

namespace gsnative {

namespace {

constexpr wchar_t kHudClass[] = L"GeoSearchQuickHudWindow";
constexpr float kHudWidth = 680.0f;
constexpr float kBarHeight = 62.0f;
constexpr float kRowH = 48.0f;
constexpr float kEmptyH = 54.0f;
constexpr float kFooterH = 26.0f;
constexpr size_t kMaxVisibleRows = 8;
constexpr size_t kHudResultLimit = 20;
constexpr UINT_PTR kTimerHudCopyFlash = 5001;

UINT query_monitor_dpi_from_point(POINT pt) {
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static auto fn = reinterpret_cast<GetDpiForMonitorFn>(
        GetProcAddress(GetModuleHandleW(L"shcore.dll"), "GetDpiForMonitor"));
    if (fn) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx > 0) return dx;
    }
    return GetDpiForSystem();
}

} // namespace

QuickHudWindow::~QuickHudWindow() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerHudCopyFlash);
        DestroyWindow(hwnd_);
    }
    if (edit_font_) DeleteObject(edit_font_);
    if (edit_bg_) DeleteObject(edit_bg_);
}

bool QuickHudWindow::create(
    HINSTANCE hinstance,
    CoreHost* core,
    const AppSettings* settings,
    ID2D1Factory* d2d_factory,
    IDWriteFactory* dwrite_factory,
    const std::wstring& font_family,
    const ThemeTokens& theme,
    std::function<void(const std::wstring&)> on_open_in_main)
{
    core_ = core;
    settings_ = settings;
    d2d_factory_ = d2d_factory;
    dwrite_factory_ = dwrite_factory;
    font_family_ = font_family.empty() ? L"Segoe UI" : font_family;
    theme_ = theme;
    on_open_in_main_ = std::move(on_open_in_main);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &QuickHudWindow::wnd_proc;
    wc.hInstance = hinstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHudClass;
    RegisterClassExW(&wc);

    const wchar_t* fam = font_family_.c_str();
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.5f, L"zh-CN", fmt_title_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_small_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.5f, L"zh-CN", fmt_badge_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.5f, L"zh-CN", fmt_center_.ReleaseAndGetAddressOf());

    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (fmt_title_) {
        fmt_title_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt_title_->SetTrimming(&trim, nullptr);
    }
    if (fmt_small_) {
        fmt_small_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt_small_->SetTrimming(&trim, nullptr);
        fmt_small_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (fmt_badge_) {
        fmt_badge_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_badge_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (fmt_center_) {
        fmt_center_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_center_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    dpi_ = query_monitor_dpi_from_point(pt);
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
        0, 0, 100, 26,
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(2001)),
        hinstance,
        nullptr);

    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"快速搜索地理资产、拼音或文件... (Esc 隐藏)"));
    SetWindowSubclass(edit_, &QuickHudWindow::edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));

    apply_theme();
    layout_edit();
    return true;
}

void QuickHudWindow::set_theme(const ThemeTokens& theme) {
    theme_ = theme;
    if (hwnd_) apply_theme();
}

void QuickHudWindow::update_dpi(UINT new_dpi) {
    if (new_dpi == 0 || new_dpi == dpi_) return;
    dpi_ = new_dpi;
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;
    if (rt_) rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    layout_edit();
}

void QuickHudWindow::layout_edit() {
    if (!edit_) return;
    if (font_dpi_ != dpi_ || !edit_font_) {
        if (edit_font_) DeleteObject(edit_font_);
        edit_font_ = CreateFontW(
            -static_cast<int>(16.5f * dpi_scale_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, font_family_.c_str());
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        font_dpi_ = dpi_;
    }

    int edit_h = static_cast<int>(24.0f * dpi_scale_);
    HDC hdc = GetDC(edit_);
    if (hdc) {
        HGDIOBJ old = SelectObject(hdc, edit_font_);
        TEXTMETRICW tm{};
        if (GetTextMetricsW(hdc, &tm)) edit_h = tm.tmHeight + 2;
        SelectObject(hdc, old);
        ReleaseDC(edit_, hdc);
    }

    int ex = static_cast<int>(50.0f * dpi_scale_);
    int ew = static_cast<int>((kHudWidth - 76.0f) * dpi_scale_);
    int ey = (static_cast<int>(kBarHeight * dpi_scale_) - edit_h) / 2;
    MoveWindow(edit_, ex, ey, ew, edit_h, TRUE);
}

void QuickHudWindow::apply_theme() {
    // Keep want_mica=false: native Win32 GDI EDIT writes alpha=0 pixels, which DWM
    // treats as transparent over DwmExtendFrameIntoClientArea(-1) Mica glass.
    mica_active_ = D2DContext::apply_window_backdrop(hwnd_, theme_.is_dark, false, theme_.caption_colorref());

    if (edit_bg_) DeleteObject(edit_bg_);
    edit_bg_ = CreateSolidBrush(theme_.edit_bg_colorref());

    if (rt_) {
        rt_->SetTextAntialiasMode(mica_active_ ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    }
    if (edit_) InvalidateRect(edit_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickHudWindow::toggle() {
    if (visible_) hide();
    else show();
}

void QuickHudWindow::submit_hud_search() {
    if (!core_) return;
    uint32_t flags = settings_ ? settings_->build_search_flags() : 0u;
    core_->submit_search(query_, GS_ASSET_KIND_MASK_ALL, static_cast<uint32_t>(kHudResultLimit), flags, hwnd_, SearchChannel::Hud);
}

void QuickHudWindow::show() {
    if (!hwnd_) return;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);

    UINT target_dpi = query_monitor_dpi_from_point(pt);
    update_dpi(target_dpi);

    int pw = static_cast<int>(kHudWidth * dpi_scale_);
    int ph = static_cast<int>(kBarHeight * dpi_scale_);
    int x = (mi.rcWork.left + mi.rcWork.right - pw) / 2;
    int y = mi.rcWork.top + static_cast<int>((mi.rcWork.bottom - mi.rcWork.top) * 0.20f);
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, pw, ph, SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd_);
    SetFocus(edit_);
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    visible_ = true;
    hovered_row_ = -1;
    copied_flash_ = false;
    if (!query_.empty()) {
        submit_hud_search();
        if (snap_ && snap_->query == query_) {
            resize_to_results(snap_->rows.size());
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickHudWindow::hide() {
    if (!hwnd_) return;
    visible_ = false;
    tracking_leave_ = false;
    hovered_row_ = -1;
    copied_flash_ = false;
    KillTimer(hwnd_, kTimerHudCopyFlash);
    ShowWindow(hwnd_, SW_HIDE);
    brush_.Reset();
    rt_.Reset();
}

void QuickHudWindow::resize_to_results(size_t count) {
    if (!hwnd_ || !visible_) return;
    float h_dip = kBarHeight;
    if (!query_.empty()) {
        if (count == 0) {
            h_dip += kEmptyH;
        } else {
            size_t shown = std::min(count, kMaxVisibleRows);
            h_dip += static_cast<float>(shown) * kRowH + 8.0f + kFooterH;
        }
    }
    int pw = static_cast<int>(kHudWidth * dpi_scale_);
    int ph = static_cast<int>(h_dip * dpi_scale_);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, pw, ph, SWP_NOMOVE | SWP_NOACTIVATE);
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(pw), static_cast<UINT32>(ph)));
}

int QuickHudWindow::hit_test_row(float y_dip) const noexcept {
    if (!snap_ || snap_->rows.empty() || y_dip < kBarHeight + 4.0f) return -1;
    int total = static_cast<int>(snap_->rows.size());
    int max_vis = std::min(total, static_cast<int>(kMaxVisibleRows));
    float list_bottom = kBarHeight + 4.0f + static_cast<float>(max_vis) * kRowH;
    if (y_dip >= list_bottom) return -1;
    int idx = scroll_offset_ + static_cast<int>((y_dip - kBarHeight - 4.0f) / kRowH);
    return (idx >= 0 && idx < total) ? idx : -1;
}

void QuickHudWindow::ensure_row_visible(int idx) noexcept {
    if (!snap_ || snap_->rows.empty()) {
        scroll_offset_ = 0;
        return;
    }
    int total = static_cast<int>(snap_->rows.size());
    int max_offset = std::max(0, total - static_cast<int>(kMaxVisibleRows));
    if (idx < scroll_offset_) scroll_offset_ = idx;
    else if (idx >= scroll_offset_ + static_cast<int>(kMaxVisibleRows)) {
        scroll_offset_ = idx - static_cast<int>(kMaxVisibleRows) + 1;
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_offset);
}

void QuickHudWindow::copy_selected_path() {
    if (!snap_ || snap_->rows.empty()) return;
    size_t idx = static_cast<size_t>(std::clamp(selected_row_, 0, static_cast<int>(snap_->rows.size()) - 1));
    const std::wstring& path = snap_->rows[idx].full_path;
    if (path.empty() || !OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    size_t bytes = (path.size() + 1) * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, path.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
    copied_flash_ = true;
    SetTimer(hwnd_, kTimerHudCopyFlash, 1400, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickHudWindow::open_selected(bool locate_only) {
    if (!snap_ || snap_->rows.empty()) return;
    size_t idx = static_cast<size_t>(std::clamp(selected_row_, 0, static_cast<int>(snap_->rows.size()) - 1));
    const auto row = snap_->rows[idx];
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
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0 && self->on_open_in_main_) {
                std::wstring q = self->query_;
                self->hide();
                self->on_open_in_main_(q);
                return 0;
            }
            self->open_selected((GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        if (wparam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            DWORD s = 0, e = 0;
            SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
            if (s == e && self->snap_ && !self->snap_->rows.empty()) {
                self->copy_selected_path();
                return 0;
            }
        }
        if (wparam == VK_DOWN) {
            int total = self->snap_ ? static_cast<int>(self->snap_->rows.size()) : 0;
            if (total > 0 && self->selected_row_ < total - 1) {
                self->selected_row_++;
                self->ensure_row_visible(self->selected_row_);
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        if (wparam == VK_UP) {
            if (self->selected_row_ > 0) {
                self->selected_row_--;
                self->ensure_row_visible(self->selected_row_);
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
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT QuickHudWindow::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_DPICHANGED: {
            update_dpi(HIWORD(wparam));
            auto* prc = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(hwnd_, HWND_TOPMOST, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top, SWP_NOACTIVATE);
            return 0;
        }
        case WM_TIMER: {
            if (wparam == kTimerHudCopyFlash) {
                KillTimer(hwnd_, kTimerHudCopyFlash);
                copied_flash_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            SetTextColor(hdc, theme_.edit_text_colorref());
            SetBkColor(hdc, theme_.edit_bg_colorref());
            return reinterpret_cast<LRESULT>(edit_bg_);
        }
        case WM_COMMAND: {
            if (HIWORD(wparam) == EN_CHANGE && reinterpret_cast<HWND>(lparam) == edit_) {
                int len = GetWindowTextLengthW(edit_);
                query_.assign(static_cast<size_t>(std::max(0, len)), L'\0');
                if (len > 0) GetWindowTextW(edit_, query_.data(), len + 1);
                query_tokens_ = split_tokens(query_);
                selected_row_ = 0;
                scroll_offset_ = 0;
                if (query_.empty()) {
                    snap_.reset();
                    resize_to_results(0);
                }
                submit_hud_search();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_APP_RESULTS_READY: {
            if (static_cast<SearchChannel>(lparam) != SearchChannel::Hud) return 0;
            auto next = core_ ? core_->get_hud_results() : nullptr;
            if (!next || next->query != query_) return 0;
            snap_ = std::move(next);
            selected_row_ = 0;
            scroll_offset_ = 0;
            resize_to_results(snap_->rows.size());
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lparam) == HTCLIENT && hovered_row_ >= 0) {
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
            int idx = hit_test_row(y);
            if (idx != hovered_row_) {
                hovered_row_ = idx;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            tracking_leave_ = false;
            if (hovered_row_ != -1) {
                hovered_row_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (snap_ && snap_->rows.size() > kMaxVisibleRows) {
                int delta = GET_WHEEL_DELTA_WPARAM(wparam);
                int step = (delta > 0) ? -1 : 1;
                int max_off = static_cast<int>(snap_->rows.size() - kMaxVisibleRows);
                scroll_offset_ = std::clamp(scroll_offset_ + step, 0, max_off);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            int idx = hit_test_row(y);
            if (idx >= 0) {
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
        rt_->SetTextAntialiasMode(mica_active_ ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        rt_->CreateSolidColorBrush(theme_.text, brush_.GetAddressOf());
    }

    rt_->BeginDraw();
    D2D1_SIZE_F sz = rt_->GetSize();
    if (mica_active_) {
        rt_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        brush_->SetColor(theme_.surface_mica_tint);
        rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, sz.width, sz.height), brush_.Get());
    } else {
        rt_->Clear(theme_.surface);
    }

    // Opaque rounded search pill matching EDIT control brush 1:1 (eliminates rectangular seam)
    D2D1_RECT_F pill = D2D1::RectF(10.0f, 9.0f, sz.width - 10.0f, kBarHeight - 9.0f);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(pill, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(pill, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);

    // Search glyph
    brush_->SetColor(theme_.accent);
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(28.0f, kBarHeight * 0.5f - 1.0f), 6.5f, 6.5f), brush_.Get(), 1.8f);
    rt_->DrawLine(D2D1::Point2F(32.8f, kBarHeight * 0.5f + 3.8f), D2D1::Point2F(37.4f, kBarHeight * 0.5f + 8.4f), brush_.Get(), 1.8f);

    // Outer hairline border
    brush_->SetColor(theme_.card_border);
    rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, sz.width - 0.5f, sz.height - 0.5f), brush_.Get(), 1.0f);

    if (!query_.empty()) {
        if (!snap_ || snap_->rows.empty()) {
            brush_->SetColor(theme_.line);
            rt_->DrawLine(D2D1::Point2F(14.0f, kBarHeight), D2D1::Point2F(sz.width - 14.0f, kBarHeight), brush_.Get(), 1.0f);
            brush_->SetColor(theme_.muted);
            const wchar_t* msg = snap_ ? L"未找到匹配资产" : L"正在检索...";
            rt_->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)), fmt_center_.Get(),
                D2D1::RectF(0.0f, kBarHeight, sz.width, sz.height), brush_.Get());
        } else {
            brush_->SetColor(theme_.line);
            rt_->DrawLine(D2D1::Point2F(14.0f, kBarHeight), D2D1::Point2F(sz.width - 14.0f, kBarHeight), brush_.Get(), 1.0f);

            const size_t total = snap_->rows.size();
            const size_t vis = std::min(total - static_cast<size_t>(scroll_offset_), kMaxVisibleRows);
            for (size_t i = 0; i < vis; ++i) {
                const int row_idx = scroll_offset_ + static_cast<int>(i);
                const float y = kBarHeight + 4.0f + static_cast<float>(i) * kRowH;
                const auto& r = snap_->rows[static_cast<size_t>(row_idx)];

                D2D1_RECT_F row_r = D2D1::RectF(8.0f, y + 1.0f, sz.width - 8.0f, y + kRowH - 1.0f);
                if (row_idx == selected_row_) {
                    brush_->SetColor(theme_.selection);
                    rt_->FillRoundedRectangle(D2D1::RoundedRect(row_r, 7.0f, 7.0f), brush_.Get());
                } else if (row_idx == hovered_row_) {
                    brush_->SetColor(theme_.hover);
                    rt_->FillRoundedRectangle(D2D1::RoundedRect(row_r, 7.0f, 7.0f), brush_.Get());
                }

                draw_asset_icon(rt_.Get(), brush_.Get(), theme_, r, 28.0f, y + kRowH * 0.5f, 24.0f);

                const float badge_w = 66.0f;
                D2D1_RECT_F badge_r = D2D1::RectF(sz.width - 18.0f - badge_w, y + 14.0f, sz.width - 18.0f, y + 34.0f);
                draw_pill_badge(rt_.Get(), brush_.Get(), theme_, badge_r,
                    kind_badge_text(r.kind, r.container_type, r.dataset_geometry),
                    badge_accent_color(theme_, r), fmt_badge_.Get());

                draw_highlighted_text(rt_.Get(), dwrite_factory_, brush_.Get(), theme_,
                    r.display_name, query_tokens_, fmt_title_.Get(),
                    D2D1::RectF(48.0f, y + 6.0f, badge_r.left - 10.0f, y + 25.0f));

                brush_->SetColor(theme_.muted);
                rt_->DrawTextW(r.full_path.c_str(), static_cast<UINT32>(r.full_path.size()), fmt_small_.Get(),
                    D2D1::RectF(48.0f, y + 24.0f, badge_r.left - 10.0f, y + 42.0f), brush_.Get());
            }

            // Subtle keyboard hint footer
            const float fy = sz.height - kFooterH;
            brush_->SetColor(theme_.line);
            rt_->DrawLine(D2D1::Point2F(14.0f, fy), D2D1::Point2F(sz.width - 14.0f, fy), brush_.Get(), 1.0f);
            brush_->SetColor(copied_flash_ ? theme_.success : theme_.placeholder);
            const wchar_t* footer = copied_flash_
                ? L"✓ 已复制选中路径到剪贴板"
                : L"Enter 打开  ·  Ctrl+Enter 定位  ·  Ctrl+C 复制  ·  Shift+Enter 在主窗口查看";
            rt_->DrawTextW(footer, static_cast<UINT32>(std::wcslen(footer)), fmt_small_.Get(),
                D2D1::RectF(16.0f, fy, sz.width - 16.0f, sz.height), brush_.Get());
        }
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        rt_.Reset();
    }
}

} // namespace gsnative
