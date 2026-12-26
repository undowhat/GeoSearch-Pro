#include "SearchHistoryPopup.h"

#include "D2DContext.h"
#include "UiPrimitives.h"

#include <windowsx.h>
#include <algorithm>
#include <cwchar>

namespace gsnative {

namespace {

constexpr wchar_t kHistoryClass[] = L"GeoSearchHistoryPopup";
constexpr float kHeaderH = 30.0f;
constexpr float kRowH = 34.0f;
constexpr float kFooterH = 24.0f;
constexpr float kPadV = 4.0f;
constexpr size_t kMaxVisibleRows = 8;

void ensure_history_class(HINSTANCE hi, WNDPROC proc) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHistoryClass;
    RegisterClassExW(&wc);
    registered = true;
}

} // namespace

SearchHistoryPopup::~SearchHistoryPopup() {
    hide();
}

void SearchHistoryPopup::hide() {
    if (!hwnd_) return;
    HWND h = hwnd_;
    hwnd_ = nullptr;
    on_select_ = nullptr;
    on_delete_ = nullptr;
    on_clear_ = nullptr;
    tracking_leave_ = false;
    hovered_index_ = -1;
    hovered_zone_ = HitZone::None;
    selected_index_ = -1;
    brush_.Reset();
    rt_.Reset();
    DestroyWindow(h);
}

void SearchHistoryPopup::set_theme(const ThemeTokens& theme) {
    theme_ = theme;
    if (hwnd_) {
        D2DContext::apply_window_backdrop(hwnd_, theme_.is_dark, false, theme_.caption_colorref());
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SearchHistoryPopup::show(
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
    std::function<void()> on_clear)
{
    hide();
    if (items.empty() || !d2d_factory || !dwrite_factory) return;

    ensure_history_class(hinstance, &SearchHistoryPopup::wnd_proc);

    owner_hwnd_ = owner_hwnd;
    theme_ = theme;
    d2d_factory_ = d2d_factory;
    dwrite_factory_ = dwrite_factory;
    anchor_rect_ = anchor_screen_rect;
    items_ = items;
    on_select_ = std::move(on_select);
    on_delete_ = std::move(on_delete);
    on_clear_ = std::move(on_clear);
    selected_index_ = -1;
    hovered_index_ = -1;
    hovered_zone_ = HitZone::None;
    scroll_offset_ = 0;
    tracking_leave_ = false;

    dpi_ = owner_hwnd ? GetDpiForWindow(owner_hwnd) : GetDpiForSystem();
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    const wchar_t* fam = font_family.empty() ? L"Segoe UI" : font_family.c_str();
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"zh-CN", fmt_body_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_small_.ReleaseAndGetAddressOf());
    dwrite_factory_->CreateTextFormat(fam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"zh-CN", fmt_small_right_.ReleaseAndGetAddressOf());

    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (fmt_body_) {
        fmt_body_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt_body_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt_body_->SetTrimming(&trim, nullptr);
    }
    if (fmt_small_) {
        fmt_small_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt_small_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (fmt_small_right_) {
        fmt_small_right_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt_small_right_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        fmt_small_right_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kHistoryClass,
        L"",
        WS_POPUP,
        0, 0, 100, 100,
        owner_hwnd,
        nullptr,
        hinstance,
        this);
    if (!hwnd_) return;

    D2DContext::apply_window_backdrop(hwnd_, theme_.is_dark, false, theme_.caption_colorref());
    reposition_and_size();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SearchHistoryPopup::update_items(const std::vector<std::wstring>& items) {
    if (!hwnd_) return;
    if (items.empty()) {
        hide();
        return;
    }
    items_ = items;
    const int n = static_cast<int>(items_.size());
    if (selected_index_ >= n) selected_index_ = n - 1;
    if (hovered_index_ >= n) hovered_index_ = -1;
    int max_off = std::max(0, n - static_cast<int>(kMaxVisibleRows));
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_off);
    reposition_and_size();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SearchHistoryPopup::reposition_and_size() {
    if (!hwnd_) return;
    const float raw_w = static_cast<float>(anchor_rect_.right - anchor_rect_.left) / dpi_scale_;
    width_dip_ = std::max(280.0f, raw_w);
    const size_t vis = std::min(items_.size(), kMaxVisibleRows);
    height_dip_ = kHeaderH + kPadV * 2.0f + static_cast<float>(vis) * kRowH + kFooterH;

    int px_w = static_cast<int>(width_dip_ * dpi_scale_);
    int px_h = static_cast<int>(height_dip_ * dpi_scale_);
    int x = anchor_rect_.left;
    int y = anchor_rect_.bottom + static_cast<int>(4.0f * dpi_scale_);

    POINT pt{x, y};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        if (x + px_w > mi.rcWork.right - 4) x = mi.rcWork.right - px_w - 4;
        if (y + px_h > mi.rcWork.bottom - 4) y = anchor_rect_.top - px_h - static_cast<int>(4.0f * dpi_scale_);
        x = std::max<int>(mi.rcWork.left + 4, x);
        y = std::max<int>(mi.rcWork.top + 4, y);
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, px_w, px_h, SWP_NOACTIVATE);
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(std::max(1, px_w)), static_cast<UINT32>(std::max(1, px_h))));
}

void SearchHistoryPopup::ensure_visible(int idx) noexcept {
    const int n = static_cast<int>(items_.size());
    if (n <= 0) {
        scroll_offset_ = 0;
        return;
    }
    const int max_off = std::max(0, n - static_cast<int>(kMaxVisibleRows));
    if (idx < scroll_offset_) scroll_offset_ = idx;
    else if (idx >= scroll_offset_ + static_cast<int>(kMaxVisibleRows)) {
        scroll_offset_ = idx - static_cast<int>(kMaxVisibleRows) + 1;
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_off);
}

void SearchHistoryPopup::move_selection(int delta) noexcept {
    if (!hwnd_ || items_.empty()) return;
    const int n = static_cast<int>(items_.size());
    if (selected_index_ < 0) {
        selected_index_ = (delta >= 0) ? 0 : (n - 1);
    } else {
        selected_index_ = (selected_index_ + delta + n) % n;
    }
    ensure_visible(selected_index_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool SearchHistoryPopup::activate_selected() {
    if (!hwnd_ || selected_index_ < 0 || selected_index_ >= static_cast<int>(items_.size())) {
        return false;
    }
    std::wstring chosen = items_[static_cast<size_t>(selected_index_)];
    auto cb = std::move(on_select_);
    hide();
    if (cb) cb(chosen);
    return true;
}

bool SearchHistoryPopup::delete_selected() {
    if (!hwnd_ || selected_index_ < 0 || selected_index_ >= static_cast<int>(items_.size())) {
        return false;
    }
    size_t idx = static_cast<size_t>(selected_index_);
    if (on_delete_) {
        on_delete_(idx);
        return true;
    }
    return false;
}

D2D1_RECT_F SearchHistoryPopup::clear_button_rect() const noexcept {
    return D2D1::RectF(width_dip_ - 56.0f, 3.0f, width_dip_ - 8.0f, kHeaderH - 3.0f);
}

D2D1_RECT_F SearchHistoryPopup::row_delete_rect(size_t vis_idx) const noexcept {
    float y = kHeaderH + kPadV + static_cast<float>(vis_idx) * kRowH;
    return D2D1::RectF(width_dip_ - 34.0f, y + 5.0f, width_dip_ - 10.0f, y + kRowH - 5.0f);
}

SearchHistoryPopup::HitResult SearchHistoryPopup::hit_test(float x_dip, float y_dip) const noexcept {
    if (point_in_rect(clear_button_rect(), x_dip, y_dip)) {
        return {HitZone::Clear, -1};
    }
    const float list_top = kHeaderH + kPadV;
    const size_t vis = std::min(items_.size() - std::min<size_t>(static_cast<size_t>(scroll_offset_), items_.size()), kMaxVisibleRows);
    const float list_bottom = list_top + static_cast<float>(vis) * kRowH;
    if (y_dip >= list_top && y_dip < list_bottom) {
        size_t vis_idx = static_cast<size_t>((y_dip - list_top) / kRowH);
        int item_idx = scroll_offset_ + static_cast<int>(vis_idx);
        if (item_idx >= 0 && item_idx < static_cast<int>(items_.size())) {
            if (point_in_rect(row_delete_rect(vis_idx), x_dip, y_dip)) {
                return {HitZone::Delete, item_idx};
            }
            return {HitZone::Row, item_idx};
        }
    }
    return {HitZone::None, -1};
}

LRESULT CALLBACK SearchHistoryPopup::wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    SearchHistoryPopup* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = reinterpret_cast<SearchHistoryPopup*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SearchHistoryPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT SearchHistoryPopup::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            // Never steal focus from the search EDIT control.
            return MA_NOACTIVATE;
        case WM_SETCURSOR: {
            if (LOWORD(lparam) == HTCLIENT && hovered_zone_ != HitZone::None) {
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
            float x = static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_;
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            auto hr = hit_test(x, y);
            if (hr.zone != hovered_zone_ || hr.index != hovered_index_) {
                hovered_zone_ = hr.zone;
                hovered_index_ = hr.index;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            tracking_leave_ = false;
            if (hovered_zone_ != HitZone::None || hovered_index_ != -1) {
                hovered_zone_ = HitZone::None;
                hovered_index_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (items_.size() > kMaxVisibleRows) {
                int delta = GET_WHEEL_DELTA_WPARAM(wparam);
                int max_off = static_cast<int>(items_.size() - kMaxVisibleRows);
                scroll_offset_ = std::clamp(scroll_offset_ + (delta > 0 ? -1 : 1), 0, max_off);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_;
            float y = static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_;
            auto hr = hit_test(x, y);
            if (hr.zone == HitZone::Clear) {
                auto cb = std::move(on_clear_);
                hide();
                if (cb) cb();
            } else if (hr.zone == HitZone::Delete && hr.index >= 0) {
                if (on_delete_) on_delete_(static_cast<size_t>(hr.index));
            } else if (hr.zone == HitZone::Row && hr.index >= 0) {
                std::wstring chosen = items_[static_cast<size_t>(hr.index)];
                auto cb = std::move(on_select_);
                hide();
                if (cb) cb(chosen);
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

void SearchHistoryPopup::render() {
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

    // Outer hairline border
    brush_->SetColor(theme_.card_border);
    rt_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, width_dip_ - 0.5f, height_dip_ - 0.5f), brush_.Get(), 1.0f);

    // Header
    brush_->SetColor(theme_.muted);
    rt_->DrawTextW(L"最近搜索", 4, fmt_small_.Get(), D2D1::RectF(14.0f, 0.0f, 120.0f, kHeaderH), brush_.Get());
    D2D1_RECT_F clr_r = clear_button_rect();
    if (hovered_zone_ == HitZone::Clear) {
        brush_->SetColor(theme_.hover);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(clr_r, 5.0f, 5.0f), brush_.Get());
        brush_->SetColor(theme_.danger);
    } else {
        brush_->SetColor(theme_.muted);
    }
    rt_->DrawTextW(L"清空", 2, fmt_small_right_.Get(),
        D2D1::RectF(clr_r.left, clr_r.top, clr_r.right - 8.0f, clr_r.bottom), brush_.Get());

    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(10.0f, kHeaderH), D2D1::Point2F(width_dip_ - 10.0f, kHeaderH), brush_.Get(), 1.0f);

    // History rows
    const size_t safe_off = std::min<size_t>(static_cast<size_t>(scroll_offset_), items_.size());
    const size_t vis = std::min(items_.size() - safe_off, kMaxVisibleRows);
    for (size_t i = 0; i < vis; ++i) {
        const int idx = static_cast<int>(safe_off + i);
        const float y = kHeaderH + kPadV + static_cast<float>(i) * kRowH;
        const bool is_sel = (idx == selected_index_);
        const bool is_hov = ((hovered_zone_ == HitZone::Row || hovered_zone_ == HitZone::Delete) && hovered_index_ == idx);

        if (is_sel || is_hov) {
            brush_->SetColor(is_sel ? theme_.selection : theme_.hover);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(6.0f, y + 1.0f, width_dip_ - 6.0f, y + kRowH - 1.0f), 6.0f, 6.0f), brush_.Get());
        }

        // Vector clock glyph
        const float cx = 21.0f;
        const float cy = y + kRowH * 0.5f;
        brush_->SetColor(is_sel ? theme_.accent : theme_.muted);
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5.2f, 5.2f), brush_.Get(), 1.2f);
        rt_->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx, cy - 2.9f), brush_.Get(), 1.2f);
        rt_->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx + 2.4f, cy + 1.2f), brush_.Get(), 1.2f);

        const std::wstring& q = items_[static_cast<size_t>(idx)];
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(q.c_str(), static_cast<UINT32>(q.size()), fmt_body_.Get(),
            D2D1::RectF(36.0f, y, width_dip_ - 42.0f, y + kRowH), brush_.Get());

        if (is_sel || is_hov) {
            D2D1_RECT_F dr = row_delete_rect(i);
            const bool del_hov = (hovered_zone_ == HitZone::Delete && hovered_index_ == idx);
            if (del_hov) {
                brush_->SetColor(theme_.danger_soft);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(dr, 5.0f, 5.0f), brush_.Get());
            }
            draw_close_x(rt_.Get(), brush_.Get(), del_hov ? theme_.danger : theme_.muted, dr, 3.6f, 1.2f);
        }
    }

    // Subtle footer hint
    const float fy = height_dip_ - kFooterH;
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(10.0f, fy), D2D1::Point2F(width_dip_ - 10.0f, fy), brush_.Get(), 1.0f);
    brush_->SetColor(theme_.placeholder);
    const wchar_t* hint = L"↑↓ 选择  ·  Enter 检索  ·  Del 删除  ·  Esc 关闭";
    rt_->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)), fmt_small_.Get(),
        D2D1::RectF(14.0f, fy, width_dip_ - 14.0f, height_dip_), brush_.Get());

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        rt_.Reset();
    }
}

} // namespace gsnative
