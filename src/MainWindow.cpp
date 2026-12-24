#include "MainWindow.h"
#include "resource.h"

#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace gsnative {

namespace {

constexpr wchar_t kWndClass[] = L"GeoSearchNativeMainWindow";
constexpr float kHeaderH = 66.0f;
constexpr float kChipBarH = 44.0f;
constexpr float kContentTop = kHeaderH + kChipBarH; // 110 DIP
constexpr float kRowHeight = 46.0f;
constexpr float kTableHeaderHeight = 32.0f;
constexpr float kStatusBarHeight = 28.0f;
constexpr float kDrawerWidth = 304.0f;
constexpr float kPadX = 24.0f;
constexpr int kHotkeyQuickHud = 9001;
constexpr UINT kTrayUid = 1;

constexpr float kDefaultWidthDip  = 1120.0f;
constexpr float kDefaultHeightDip = 720.0f;
constexpr float kMinWidthDip      = 780.0f;
constexpr float kMinHeightDip     = 520.0f;

UINT query_monitor_dpi_at_cursor() {
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static auto fn = reinterpret_cast<GetDpiForMonitorFn>(
        GetProcAddress(GetModuleHandleW(L"shcore.dll"), "GetDpiForMonitor"));
    if (fn) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx > 0) {
            return dx;
        }
    }
    return GetDpiForSystem();
}

std::wstring format_bytes(uint64_t bytes) {
    if (bytes == 0) return L"-";
    const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
    wchar_t buf[64]{};
    if (u == 0) std::swprintf(buf, 64, L"%.0f %s", v, units[u]);
    else std::swprintf(buf, 64, L"%.1f %s", v, units[u]);
    return buf;
}

std::wstring format_filetime(uint64_t ft) {
    if (ft == 0) return L"-";
    FILETIME f{};
    f.dwLowDateTime = static_cast<DWORD>(ft & 0xFFFFFFFFull);
    f.dwHighDateTime = static_cast<DWORD>((ft >> 32) & 0xFFFFFFFFull);
    FILETIME local_f{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&f, &local_f) || !FileTimeToSystemTime(&local_f, &st)) return L"-";
    wchar_t buf[64]{};
    std::swprintf(buf, 64, L"%04u-%02u-%02u %02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

std::wstring format_count(uint64_t n) {
    if (n >= 1000000) {
        wchar_t buf[32]{};
        std::swprintf(buf, 32, L"%.2fM", static_cast<double>(n) / 1000000.0);
        return buf;
    }
    wchar_t buf[32]{};
    std::swprintf(buf, 32, L"%llu", static_cast<unsigned long long>(n));
    return buf;
}

std::wstring to_lower_copy(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

std::vector<std::wstring> split_tokens(const std::wstring& query) {
    std::vector<std::wstring> tokens;
    std::wstring cur;
    for (wchar_t c : query) {
        if (c == L' ' || c == L'\t' || c == L'\u3000') {
            if (!cur.empty()) { tokens.push_back(to_lower_copy(cur)); cur.clear(); }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) tokens.push_back(to_lower_copy(cur));
    return tokens;
}

bool point_in_rect(const D2D1_RECT_F& r, float x, float y) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

const wchar_t* geom_name(uint32_t g) noexcept {
    switch (g) {
        case GS_GEOM_POINT:      return L"点 (Point)";
        case GS_GEOM_POLYLINE:   return L"线 (Polyline)";
        case GS_GEOM_POLYGON:    return L"面 (Polygon)";
        case GS_GEOM_MULTIPOINT: return L"多点 (MultiPoint)";
        case GS_GEOM_MULTIPATCH: return L"多面体 (MultiPatch)";
        case GS_GEOM_TABLE:      return L"属性表 (Table)";
        default:                 return L"未知";
    }
}

const wchar_t* kind_badge_text(const UiAssetRow& r) noexcept {
    if (r.kind == GS_ASSET_GIS_DATASET) {
        switch (r.dataset_geometry) {
            case GS_GEOM_POINT:
            case GS_GEOM_MULTIPOINT: return L"点图层";
            case GS_GEOM_POLYLINE:   return L"线图层";
            case GS_GEOM_POLYGON:    return L"面图层";
            case GS_GEOM_MULTIPATCH: return L"多面体";
            case GS_GEOM_TABLE:      return L"属性表";
            default:                 return L"数据集";
        }
    }
    if (r.kind == GS_ASSET_GIS_CONTAINER) {
        switch (r.container_type) {
            case GS_CONTAINER_FILEGDB:     return L"FileGDB";
            case GS_CONTAINER_PERSONALGDB: return L"PGeo";
            default:                       return L"Shapefile";
        }
    }
    if (r.kind == GS_ASSET_DIRECTORY) return L"文件夹";
    return L"文件";
}

} // namespace

MainWindow::MainWindow() = default;

MainWindow::~MainWindow() {
    if (hwnd_) UnregisterHotKey(hwnd_, kHotkeyQuickHud);
    remove_tray_icon();
    if (core_) core_->stop();
    if (edit_font_) DeleteObject(edit_font_);
    if (edit_bg_brush_) DeleteObject(edit_bg_brush_);
}

bool MainWindow::create(HINSTANCE hinstance, int ncmdshow, const std::wstring& initial_index_path) {
    hinstance_ = hinstance;
    theme_ = ThemeTokens::from_system();

    HICON big_icon = static_cast<HICON>(LoadImageW(hinstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    HICON sm_icon  = static_cast<HICON>(LoadImageW(hinstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &MainWindow::wnd_proc;
    wc.hInstance = hinstance;
    wc.hIcon = big_icon ? big_icon : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = sm_icon ? sm_icon : wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);

    create_device_independent();

    // Compute DPI-aware logical initial window size & center on active monitor!
    UINT init_dpi = query_monitor_dpi_at_cursor();
    float init_scale = static_cast<float>(init_dpi) / 96.0f;

    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR mon = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    int work_w = mi.rcWork.right - mi.rcWork.left;
    int work_h = mi.rcWork.bottom - mi.rcWork.top;

    int win_w = std::min(static_cast<int>(kDefaultWidthDip * init_scale), static_cast<int>(work_w * 0.90f));
    int win_h = std::min(static_cast<int>(kDefaultHeightDip * init_scale), static_cast<int>(work_h * 0.88f));
    int win_x = mi.rcWork.left + (work_w - win_w) / 2;
    int win_y = mi.rcWork.top + (work_h - win_h) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kWndClass,
        L"Geo Search",
        WS_OVERLAPPEDWINDOW,
        win_x, win_y, win_w, win_h,
        nullptr,
        nullptr,
        hinstance,
        this);

    if (!hwnd_) return false;

    if (big_icon) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big_icon));
    if (sm_icon)  SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(sm_icon));

    dpi_ = GetDpiForWindow(hwnd_);
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    search_edit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 100, 24,
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(1001)),
        hinstance,
        nullptr);

    SendMessageW(search_edit_, EM_SETCUEBANNER, TRUE,
        reinterpret_cast<LPARAM>(L"搜索图层、要素、拼音或文件（Ctrl+Shift+F 全局唤起）"));
    SetWindowSubclass(search_edit_, &MainWindow::search_edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));

    apply_dwm_theme();
    layout_child_controls();

    core_ = std::make_unique<CoreHost>(hwnd_);
    core_->start(initial_index_path);

    quick_hud_.create(hinstance_, core_.get(), d2d_factory_.Get(), dwrite_factory_.Get(), theme_);
    RegisterHotKey(hwnd_, kHotkeyQuickHud, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'F');
    setup_tray_icon();

    ShowWindow(hwnd_, ncmdshow);
    UpdateWindow(hwnd_);
    SetFocus(search_edit_);
    return true;
}

void MainWindow::setup_tray_icon() {
    if (tray_added_ || !hwnd_) return;
    HICON tray_icon = static_cast<HICON>(LoadImageW(hinstance_, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayUid;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY_ICON;
    nid.hIcon = tray_icon ? tray_icon : LoadIconW(nullptr, IDI_APPLICATION);
    std::wcsncpy(nid.szTip, L"Geo Search (Ctrl+Shift+F 快速搜索)", ARRAYSIZE(nid.szTip) - 1);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        tray_added_ = true;
    }
}

void MainWindow::remove_tray_icon() {
    if (!tray_added_ || !hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayUid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    tray_added_ = false;
}

void MainWindow::show_main_window() {
    ShowWindow(hwnd_, SW_RESTORE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(search_edit_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::show_tray_menu() {
    POINT pt{};
    GetCursorPos(&pt);
    std::vector<PopupMenuItem> items = {
        {1, L"显示主窗口",     L""},
        {2, L"快速搜索 HUD",   L"Ctrl+Shift+F"},
        {0, L"",              L"", true},
        {3, L"添加索引源...",  L""},
        {4, theme_.is_dark ? L"切换浅色主题" : L"切换深色主题", L""},
        {0, L"",              L"", true},
        {5, L"退出 Geo Search", L""}
    };
    popup_menu_.show(hinstance_, hwnd_, theme_, d2d_factory_.Get(), dwrite_factory_.Get(), pt, std::move(items), [this](int id) {
        switch (id) {
            case 1: show_main_window(); break;
            case 2: quick_hud_.toggle(); break;
            case 3: show_main_window(); prompt_add_source_folder(); break;
            case 4:
                follow_system_theme_ = false;
                theme_ = theme_.is_dark ? ThemeTokens::light() : ThemeTokens::dark();
                apply_dwm_theme();
                quick_hud_.set_theme(theme_);
                break;
            case 5:
                exiting_ = true;
                DestroyWindow(hwnd_);
                break;
        }
    });
}

void MainWindow::show_result_context_menu(POINT screen_pt) {
    if (selected_row_ < 0 || !core_) return;
    auto snap = core_->get_results();
    if (!snap || selected_row_ >= static_cast<int>(snap->rows.size())) return;
    const auto row = snap->rows[static_cast<size_t>(selected_row_)];

    std::vector<PopupMenuItem> items = {
        {1, L"打开",                 L"Enter"},
        {2, L"在资源管理器中定位",    L"Ctrl+Enter"},
        {0, L"",                     L"", true},
        {3, L"复制完整路径",          L""},
        {4, L"复制名称",              L""}
    };
    popup_menu_.show(hinstance_, hwnd_, theme_, d2d_factory_.Get(), dwrite_factory_.Get(), screen_pt, std::move(items), [this, row](int id) {
        switch (id) {
            case 1: open_selected_item(false); break;
            case 2: open_selected_item(true); break;
            case 3: copy_to_clipboard(row.full_path); break;
            case 4: copy_to_clipboard(row.display_name); break;
        }
    });
}

void MainWindow::copy_to_clipboard(const std::wstring& text) {
    if (text.empty() || !OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, text.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

void MainWindow::create_device_independent() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_factory_.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_factory_.GetAddressOf()));

    auto make_fmt = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size, IDWriteTextFormat** out) {
        dwrite_factory_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out);
        if (*out) {
            (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            (*out)->SetTrimming(&trim, nullptr);
        }
    };

    const wchar_t* font = L"Segoe UI Variable Text";
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, fmt_title_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_REGULAR,   13.0f, fmt_body_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, fmt_body_bold_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fmt_small_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 28.0f, fmt_metric_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_MEDIUM,    12.5f, fmt_center_.GetAddressOf());
    if (fmt_center_) { fmt_center_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); fmt_center_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); }
    if (fmt_body_) fmt_body_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_body_bold_) fmt_body_bold_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_small_) fmt_small_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_title_) fmt_title_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void MainWindow::create_device_resources() {
    if (rt_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U sz = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (SUCCEEDED(d2d_factory_->CreateHwndRenderTarget(rtp, D2D1::HwndRenderTargetProperties(hwnd_, sz), rt_.GetAddressOf()))) {
        rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        rt_->CreateSolidColorBrush(theme_.text, brush_.GetAddressOf());
    }
}

void MainWindow::discard_device_resources() {
    brush_.Reset();
    rt_.Reset();
}

void MainWindow::apply_dwm_theme() {
    BOOL dark = theme_.is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    // Match Windows 11 titlebar color seamlessly to our surface color!
    COLORREF caption_rgb = theme_.is_dark ? RGB(0x19, 0x1B, 0x1F) : RGB(0xF6, 0xF7, 0xF9);
    DwmSetWindowAttribute(hwnd_, DWMWA_CAPTION_COLOR, &caption_rgb, sizeof(caption_rgb));

    if (edit_bg_brush_) DeleteObject(edit_bg_brush_);
    edit_bg_brush_ = CreateSolidBrush(theme_.is_dark ? RGB(0x25, 0x28, 0x30) : RGB(0xFF, 0xFF, 0xFF));

    if (search_edit_) InvalidateRect(search_edit_, nullptr, TRUE);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::update_dpi(UINT dpi) {
    dpi_ = dpi;
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;
    if (rt_) rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    layout_child_controls();
}

void MainWindow::layout_child_controls() {
    if (!hwnd_ || !search_edit_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float w_dip = static_cast<float>(rc.right - rc.left) / dpi_scale_;

    // Strict non-overlapping responsive 3-zone header layout:
    // Left brand zone:   [24 .. 160]
    // Right action zone: [w - 208 .. w - 24]
    // Search pill:       centered inside [176 .. w - 224], clamped to max 580 DIP
    const float left_limit  = 172.0f;
    const float right_limit = std::max(left_limit + 120.0f, w_dip - 216.0f);
    const float avail_w     = right_limit - left_limit;
    const float pill_w      = std::min(avail_w, 580.0f);
    const float pill_x      = left_limit + (avail_w - pill_w) * 0.5f;
    const float pill_y      = 13.0f;
    const float pill_h      = 40.0f;
    search_pill_rect_ = D2D1::RectF(pill_x, pill_y, pill_x + pill_w, pill_y + pill_h);

    if (edit_font_) DeleteObject(edit_font_);
    int font_px = -static_cast<int>(14.0f * dpi_scale_);
    edit_font_ = CreateFontW(font_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text");
    SendMessageW(search_edit_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);

    // Vertically center native EDIT precisely inside the pill using actual font metrics
    int edit_h = static_cast<int>(20.0f * dpi_scale_);
    HDC hdc = GetDC(search_edit_);
    if (hdc) {
        HGDIOBJ old = SelectObject(hdc, edit_font_);
        TEXTMETRICW tm{};
        if (GetTextMetricsW(hdc, &tm)) {
            edit_h = tm.tmHeight + 2;
        }
        SelectObject(hdc, old);
        ReleaseDC(search_edit_, hdc);
    }

    int ex = static_cast<int>((pill_x + 40.0f) * dpi_scale_);
    int ew = static_cast<int>(std::max(40.0f, pill_w - 76.0f) * dpi_scale_);
    int pill_top_px = static_cast<int>(pill_y * dpi_scale_);
    int pill_h_px = static_cast<int>(pill_h * dpi_scale_);
    int ey = pill_top_px + (pill_h_px - edit_h) / 2;
    MoveWindow(search_edit_, ex, ey, ew, edit_h, TRUE);
}

LRESULT CALLBACK MainWindow::search_edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<MainWindow*>(ref);
    if (self && (msg == WM_SETFOCUS || msg == WM_KILLFOCUS)) {
        InvalidateRect(self->hwnd_, nullptr, FALSE);
    }
    if (msg == WM_KEYDOWN && self) {
        if (wparam == VK_DOWN) {
            auto snap = self->core_ ? self->core_->get_results() : nullptr;
            int n = snap ? static_cast<int>(snap->rows.size()) : 0;
            if (n > 0) self->select_row(std::min(n - 1, self->selected_row_ + 1));
            return 0;
        }
        if (wparam == VK_UP) {
            if (self->selected_row_ > 0) self->select_row(self->selected_row_ - 1);
            return 0;
        }
        if (wparam == VK_RETURN) {
            self->open_selected_item((GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            if (self->drawer_open_) {
                self->drawer_open_ = false;
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            } else {
                SetWindowTextW(hwnd, L"");
            }
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK MainWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT MainWindow::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
            float scale = (dpi_ > 0) ? (static_cast<float>(dpi_) / 96.0f) : 1.0f;
            mmi->ptMinTrackSize.x = static_cast<LONG>(kMinWidthDip * scale);
            mmi->ptMinTrackSize.y = static_cast<LONG>(kMinHeightDip * scale);
            return 0;
        }
        case WM_HOTKEY: {
            if (wparam == kHotkeyQuickHud) {
                quick_hud_.toggle();
                return 0;
            }
            break;
        }
        case WM_APP_TRAY_ICON: {
            if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) {
                show_main_window();
            } else if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
                show_tray_menu();
            }
            return 0;
        }
        case WM_CLOSE: {
            if (!exiting_ && tray_added_) {
                ShowWindow(hwnd_, SW_HIDE);
                discard_device_resources();
                return 0;
            }
            break;
        }
        case WM_SIZE: {
            if (wparam == SIZE_MINIMIZED) {
                discard_device_resources();
                return 0;
            }
            layout_child_controls();
            if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lparam), HIWORD(lparam)));
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            update_dpi(HIWORD(wparam));
            auto* prc = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(hwnd_, nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETTINGCHANGE: {
            if (follow_system_theme_) {
                theme_ = ThemeTokens::from_system();
                apply_dwm_theme();
                quick_hud_.set_theme(theme_);
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            SetTextColor(hdc, theme_.is_dark ? RGB(0xF1, 0xF3, 0xF6) : RGB(0x16, 0x18, 0x1D));
            SetBkColor(hdc, theme_.is_dark ? RGB(0x25, 0x28, 0x30) : RGB(0xFF, 0xFF, 0xFF));
            return reinterpret_cast<LRESULT>(edit_bg_brush_);
        }
        case WM_COMMAND: {
            if (HIWORD(wparam) == EN_CHANGE && reinterpret_cast<HWND>(lparam) == search_edit_) {
                on_search_text_changed();
                return 0;
            }
            break;
        }
        case WM_KEYDOWN: {
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wparam == 'F') {
                SetFocus(search_edit_);
                SendMessageW(search_edit_, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            on_mouse_move(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            on_mouse_down(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_, false);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            on_mouse_down(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_, true);
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT spt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            float x = static_cast<float>(spt.x) / dpi_scale_;
            float y = static_cast<float>(spt.y) / dpi_scale_;
            ClientToScreen(hwnd_, &spt);
            on_right_click(x, y, spt);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            on_mouse_wheel(GET_WHEEL_DELTA_WPARAM(wparam));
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
        case WM_APP_RESULTS_READY: {
            scroll_y_ = 0.0f;
            selected_row_ = -1;
            drawer_open_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_APP_DASHBOARD_READY:
        case WM_APP_STATUS_READY:
        case WM_APP_METADATA_READY: {
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_DESTROY: {
            UnregisterHotKey(hwnd_, kHotkeyQuickHud);
            remove_tray_icon();
            if (core_) core_->stop();
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd_, msg, wparam, lparam);
}

uint32_t MainWindow::current_kind_mask() const noexcept {
    switch (active_chip_) {
        case kChipDatasets:   return (1u << GS_ASSET_GIS_DATASET);
        case kChipContainers: return (1u << GS_ASSET_GIS_CONTAINER);
        case kChipFiles:      return (1u << GS_ASSET_FILE) | (1u << GS_ASSET_DIRECTORY);
        default:              return GS_ASSET_KIND_MASK_ALL;
    }
}

void MainWindow::on_search_text_changed() {
    int len = GetWindowTextLengthW(search_edit_);
    std::wstring q(static_cast<size_t>(std::max(0, len)), L'\0');
    if (len > 0) GetWindowTextW(search_edit_, q.data(), len + 1);
    current_query_ = std::move(q);
    if (current_query_.empty()) drawer_open_ = false;
    if (core_) core_->submit_search(current_query_, current_kind_mask(), 500, hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::select_row(int idx) {
    selected_row_ = idx;
    drawer_open_ = (idx >= 0);
    if (idx >= 0 && core_) {
        auto snap = core_->get_results();
        if (snap && idx < static_cast<int>(snap->rows.size())) {
            const auto& row = snap->rows[static_cast<size_t>(idx)];
            if (row.kind == GS_ASSET_GIS_DATASET && row.dataset_id != UINT32_MAX) {
                core_->request_dataset_metadata(row.dataset_id);
            }
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::on_mouse_move(float x, float y) {
    int new_btn = -1;
    for (const auto& hr : hit_rects_) {
        if (point_in_rect(hr.rect, x, y)) { new_btn = hr.id; break; }
    }

    int new_row = -1;
    if (!current_query_.empty() && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        auto snap = core_ ? core_->get_results() : nullptr;
        if (snap && idx >= 0 && idx < static_cast<int>(snap->rows.size())) new_row = idx;
    }

    if (new_btn != hovered_btn_ || new_row != hovered_row_) {
        hovered_btn_ = new_btn;
        hovered_row_ = new_row;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::on_mouse_down(float x, float y, bool is_double_click) {
    for (const auto& hr : hit_rects_) {
        if (point_in_rect(hr.rect, x, y)) {
            if (hr.id >= kChipAll && hr.id <= kChipFiles) {
                active_chip_ = hr.id;
                if (core_ && !current_query_.empty()) core_->submit_search(current_query_, current_kind_mask(), 500, hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            if (hr.id == kBtnAddSource || hr.id == kBtnHeroAddSource) { prompt_add_source_folder(); return; }
            if (hr.id == kBtnThemeToggle) {
                follow_system_theme_ = false;
                theme_ = theme_.is_dark ? ThemeTokens::light() : ThemeTokens::dark();
                apply_dwm_theme();
                quick_hud_.set_theme(theme_);
                return;
            }
            if (hr.id == kBtnClearSearch) { SetWindowTextW(search_edit_, L""); SetFocus(search_edit_); return; }
            if (hr.id == kBtnDrawerClose) { drawer_open_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return; }
            if (hr.id == kBtnDrawerOpen)  { open_selected_item(false); return; }
            if (hr.id == kBtnDrawerCopy && core_ && selected_row_ >= 0) {
                auto snap = core_->get_results();
                if (snap && selected_row_ < static_cast<int>(snap->rows.size())) {
                    copy_to_clipboard(snap->rows[static_cast<size_t>(selected_row_)].full_path);
                }
                return;
            }
        }
    }

    if (!current_query_.empty() && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        auto snap = core_ ? core_->get_results() : nullptr;
        if (snap && idx >= 0 && idx < static_cast<int>(snap->rows.size())) {
            select_row(idx);
            if (is_double_click) open_selected_item(false);
        }
    }
}

void MainWindow::on_right_click(float x, float y, POINT screen_pt) {
    if (!current_query_.empty() && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        auto snap = core_ ? core_->get_results() : nullptr;
        if (snap && idx >= 0 && idx < static_cast<int>(snap->rows.size())) {
            select_row(idx);
            show_result_context_menu(screen_pt);
        }
    }
}

void MainWindow::on_mouse_wheel(short delta) {
    if (current_query_.empty()) return;
    scroll_y_ -= (static_cast<float>(delta) / WHEEL_DELTA) * (kRowHeight * 2.5f);
    clamp_scroll();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::clamp_scroll() {
    scroll_y_ = std::clamp(scroll_y_, 0.0f, std::max(0.0f, max_scroll_y_));
}

void MainWindow::open_selected_item(bool locate_only) {
    if (selected_row_ < 0 || !core_) return;
    auto snap = core_->get_results();
    if (!snap || selected_row_ >= static_cast<int>(snap->rows.size())) return;
    const auto& row = snap->rows[static_cast<size_t>(selected_row_)];
    if (row.full_path.empty()) return;
    if (locate_only || row.kind == GS_ASSET_GIS_DATASET) {
        std::wstring param = L"/select,\"" + row.full_path + L"\"";
        ShellExecuteW(hwnd_, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(hwnd_, L"open", row.full_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void MainWindow::prompt_add_source_folder() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(dlg.GetAddressOf())))) return;
    DWORD options = 0;
    dlg->GetOptions(&options);
    dlg->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"选择要加入 Geo Search 索引的数据目录");
    if (SUCCEEDED(dlg->Show(hwnd_))) {
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (SUCCEEDED(dlg->GetResult(item.GetAddressOf()))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                if (core_) core_->request_build_source(path);
                CoTaskMemFree(path);
            }
        }
    }
}

void MainWindow::draw_highlighted_text(
    const std::wstring& text, const std::wstring& query, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect)
{
    if (text.empty()) return;
    const float max_w = std::max(1.0f, rect.right - rect.left);
    const float max_h = std::max(1.0f, rect.bottom - rect.top);

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt, max_w, max_h, layout.GetAddressOf()))) {
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, brush_.Get());
        return;
    }

    auto tokens = split_tokens(query);
    if (!tokens.empty()) {
        std::wstring lower_text = to_lower_copy(text);
        brush_->SetColor(theme_.accent_soft);
        for (const auto& tok : tokens) {
            if (tok.empty()) continue;
            size_t pos = 0;
            while ((pos = lower_text.find(tok, pos)) != std::wstring::npos) {
                DWRITE_HIT_TEST_METRICS htm{};
                UINT32 actual = 0;
                if (SUCCEEDED(layout->HitTestTextRange(static_cast<UINT32>(pos), static_cast<UINT32>(tok.size()), rect.left, rect.top, &htm, 1, &actual)) && actual > 0) {
                    D2D1_RECT_F hr = D2D1::RectF(htm.left - 1.5f, htm.top + 1.0f, std::min(rect.right, htm.left + htm.width + 1.5f), htm.top + htm.height - 1.0f);
                    rt_->FillRoundedRectangle(D2D1::RoundedRect(hr, 3.0f, 3.0f), brush_.Get());
                }
                pos += tok.size();
            }
        }
    }

    brush_->SetColor(theme_.text);
    rt_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), brush_.Get());
}

void MainWindow::draw_rounded_button(
    const D2D1_RECT_F& r, const wchar_t* label, bool active, bool hovered, IDWriteTextFormat* fmt)
{
    D2D1_ROUNDED_RECT rr{r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};
    if (active) {
        brush_->SetColor(theme_.accent_soft);
        rt_->FillRoundedRectangle(rr, brush_.Get());
        brush_->SetColor(theme_.accent);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);
        brush_->SetColor(theme_.accent);
    } else {
        brush_->SetColor(hovered ? theme_.hover : theme_.card);
        rt_->FillRoundedRectangle(rr, brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);
        brush_->SetColor(theme_.text);
    }
    rt_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmt, r, brush_.Get());
}

void MainWindow::draw_accent_button(
    const D2D1_RECT_F& r, const wchar_t* label, bool hovered, IDWriteTextFormat* fmt)
{
    D2D1_ROUNDED_RECT rr{r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};
    brush_->SetColor(hovered ? theme_.accent_hover : theme_.accent);
    rt_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    rt_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmt, r, brush_.Get());
}

void MainWindow::draw_header(float w) {
    // Left brand zone (never overlaps search pill)
    D2D1_ROUNDED_RECT logo_rr{D2D1::RectF(kPadX, 19.0f, kPadX + 28.0f, 47.0f), 8.0f, 8.0f};
    brush_->SetColor(theme_.accent);
    rt_->FillRoundedRectangle(logo_rr, brush_.Get());
    brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(kPadX + 12.6f, 31.6f), 5.0f, 5.0f), brush_.Get(), 1.8f);
    rt_->DrawLine(D2D1::Point2F(kPadX + 16.4f, 35.4f), D2D1::Point2F(kPadX + 20.4f, 39.4f), brush_.Get(), 1.8f);

    brush_->SetColor(theme_.text);
    const wchar_t* title = L"Geo Search";
    rt_->DrawTextW(title, static_cast<UINT32>(std::wcslen(title)), fmt_title_.Get(),
        D2D1::RectF(kPadX + 38.0f, 13.0f, 168.0f, 53.0f), brush_.Get());

    // Elevated search pill (delicate Fluent 2 border + crisp accent focus line)
    D2D1_ROUNDED_RECT pill_rr{search_pill_rect_, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium};
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(pill_rr, brush_.Get());
    // Draw subtle focus ring (1px delicate stroke, no harsh double border)
    const bool focused = (GetFocus() == search_edit_);
    brush_->SetColor(focused ? theme_.accent : theme_.card_border);
    rt_->DrawRoundedRectangle(pill_rr, brush_.Get(), 1.0f);

    // Search glyph inside pill
    float gx = search_pill_rect_.left + 19.0f;
    float gy = (search_pill_rect_.top + search_pill_rect_.bottom) * 0.5f - 1.0f;
    brush_->SetColor(focused ? theme_.accent : theme_.muted);
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(gx, gy), 5.2f, 5.2f), brush_.Get(), 1.5f);
    rt_->DrawLine(D2D1::Point2F(gx + 3.8f, gy + 3.8f), D2D1::Point2F(gx + 7.4f, gy + 7.4f), brush_.Get(), 1.5f);

    // Clear button when query non-empty
    if (!current_query_.empty()) {
        D2D1_RECT_F clear_r = D2D1::RectF(search_pill_rect_.right - 32.0f, search_pill_rect_.top + 7.0f, search_pill_rect_.right - 8.0f, search_pill_rect_.bottom - 7.0f);
        hit_rects_.push_back({clear_r, kBtnClearSearch});
        if (hovered_btn_ == kBtnClearSearch) {
            brush_->SetColor(theme_.hover);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(clear_r, 5.0f, 5.0f), brush_.Get());
        }
        brush_->SetColor(theme_.muted);
        float cx = (clear_r.left + clear_r.right) * 0.5f;
        float cy = (clear_r.top + clear_r.bottom) * 0.5f;
        rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 4.0f), D2D1::Point2F(cx + 4.0f, cy + 4.0f), brush_.Get(), 1.3f);
        rt_->DrawLine(D2D1::Point2F(cx + 4.0f, cy - 4.0f), D2D1::Point2F(cx - 4.0f, cy + 4.0f), brush_.Get(), 1.3f);
    }

    // Right action zone (strictly >= right_limit)
    D2D1_RECT_F theme_r = D2D1::RectF(w - kPadX - 66.0f, 17.0f, w - kPadX, 49.0f);
    D2D1_RECT_F add_r   = D2D1::RectF(theme_r.left - 102.0f, 17.0f, theme_r.left - 10.0f, 49.0f);
    hit_rects_.push_back({add_r, kBtnAddSource});
    hit_rects_.push_back({theme_r, kBtnThemeToggle});
    draw_rounded_button(add_r, L"+ 添加源", false, hovered_btn_ == kBtnAddSource, fmt_center_.Get());
    draw_rounded_button(theme_r, theme_.is_dark ? L"浅色" : L"深色", false, hovered_btn_ == kBtnThemeToggle, fmt_center_.Get());
}

void MainWindow::draw_chips(float w) {
    struct ChipDef { int id; const wchar_t* text; float width; };
    const ChipDef chips[] = {
        {kChipAll,        L"全部资产", 80.0f},
        {kChipDatasets,   L"矢量图层", 80.0f},
        {kChipContainers, L"GIS 容器", 80.0f},
        {kChipFiles,      L"文件/目录", 86.0f}
    };
    float x = kPadX;
    for (const auto& c : chips) {
        D2D1_RECT_F r = D2D1::RectF(x, kHeaderH + 4.0f, x + c.width, kHeaderH + 32.0f);
        hit_rects_.push_back({r, c.id});
        draw_rounded_button(r, c.text, active_chip_ == c.id, hovered_btn_ == c.id, fmt_center_.Get());
        x += c.width + 8.0f;
    }

    // Subtle right-side shortcut hint when wide enough
    if (w >= 760.0f) {
        brush_->SetColor(theme_.placeholder);
        const wchar_t* hint = L"快捷键：Ctrl+Shift+F 快速唤起  ·  Ctrl+F 聚焦搜索";
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt_->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)), fmt_small_.Get(),
            D2D1::RectF(x + 20.0f, kHeaderH + 4.0f, w - kPadX, kHeaderH + 32.0f), brush_.Get());
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, kContentTop - 1.0f), D2D1::Point2F(w, kContentTop - 1.0f), brush_.Get(), 1.0f);
}

void MainWindow::draw_asset_icon(const UiAssetRow& row, float cx, float cy, float size) {
    float hs = size * 0.5f;
    D2D1_COLOR_F col = theme_.icon_file;
    if (row.kind == GS_ASSET_GIS_DATASET || row.kind == GS_ASSET_GIS_CONTAINER) {
        if (row.container_type == GS_CONTAINER_FILEGDB) col = theme_.icon_gdb;
        else if (row.container_type == GS_CONTAINER_PERSONALGDB) col = theme_.icon_mdb;
        else col = theme_.icon_shp;
    } else if (row.kind == GS_ASSET_DIRECTORY) {
        col = theme_.icon_dir;
    }
    D2D1_COLOR_F bg = col;
    bg.a = theme_.is_dark ? 0.18f : 0.12f;
    brush_->SetColor(bg);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - hs, cy - hs, cx + hs, cy + hs), 6.0f, 6.0f), brush_.Get());
    brush_->SetColor(col);
    if (row.kind == GS_ASSET_DIRECTORY) {
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.5f, cy - 3.0f, cx + 5.5f, cy + 4.5f), 1.5f, 1.5f), brush_.Get(), 1.4f);
    } else if (row.kind == GS_ASSET_GIS_DATASET) {
        if (row.dataset_geometry == GS_GEOM_POINT || row.dataset_geometry == GS_GEOM_MULTIPOINT) {
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.4f, 3.4f), brush_.Get());
        } else if (row.dataset_geometry == GS_GEOM_POLYLINE) {
            rt_->DrawLine(D2D1::Point2F(cx - 5.0f, cy + 3.0f), D2D1::Point2F(cx - 1.0f, cy - 3.0f), brush_.Get(), 1.6f);
            rt_->DrawLine(D2D1::Point2F(cx - 1.0f, cy - 3.0f), D2D1::Point2F(cx + 5.0f, cy + 2.0f), brush_.Get(), 1.6f);
        } else {
            rt_->DrawRectangle(D2D1::RectF(cx - 4.8f, cy - 4.2f, cx + 4.8f, cy + 4.2f), brush_.Get(), 1.5f);
        }
    } else if (row.kind == GS_ASSET_GIS_CONTAINER) {
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 3.0f), 5.0f, 2.2f), brush_.Get(), 1.3f);
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 3.0f), 5.0f, 2.2f), brush_.Get(), 1.3f);
    } else {
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 4.0f, cy - 5.0f, cx + 4.0f, cy + 5.0f), 1.0f, 1.0f), brush_.Get(), 1.3f);
    }
}

void MainWindow::draw_dashboard(float w, float top, float bottom) {
    auto stats = core_ ? core_->get_dashboard_stats() : gs_dashboard_stats{};
    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    const float avail_h = std::max(1.0f, bottom - top);
    const float content_w = std::min(w - kPadX * 2.0f, 980.0f);
    const float x0 = (w - content_w) * 0.5f;

    const bool is_empty = (stats.num_containers == 0 && stats.num_datasets == 0 && stats.num_files == 0 && !st.is_building);

    if (is_empty) {
        // Polished empty-state onboarding hero card (never blank!)
        float card_w = std::min(content_w, 600.0f);
        float card_h = std::min(avail_h - 40.0f, 320.0f);
        float cx = (w - card_w) * 0.5f;
        float cy = top + std::max(16.0f, (avail_h - card_h) * 0.42f);

        D2D1_RECT_F hr = D2D1::RectF(cx, cy, cx + card_w, cy + card_h);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusLarge, ThemeTokens::kRadiusLarge), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusLarge, ThemeTokens::kRadiusLarge), brush_.Get(), 1.0f);

        float mid_x = (hr.left + hr.right) * 0.5f;
        float icon_y = hr.top + 58.0f;
        D2D1_COLOR_F halo = theme_.accent;
        halo.a = theme_.is_dark ? 0.16f : 0.10f;
        brush_->SetColor(halo);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mid_x - 30.0f, icon_y - 30.0f, mid_x + 30.0f, icon_y + 30.0f), 16.0f, 16.0f), brush_.Get());
        brush_->SetColor(theme_.accent);
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mid_x - 2.0f, icon_y - 2.0f), 11.0f, 11.0f), brush_.Get(), 2.4f);
        rt_->DrawLine(D2D1::Point2F(mid_x + 6.0f, icon_y + 6.0f), D2D1::Point2F(mid_x + 14.0f, icon_y + 14.0f), brush_.Get(), 2.4f);

        fmt_title_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush_->SetColor(theme_.text);
        const wchar_t* hero_t = L"瞬时检索您的地理空间资产";
        rt_->DrawTextW(hero_t, static_cast<UINT32>(std::wcslen(hero_t)), fmt_title_.Get(),
            D2D1::RectF(hr.left + 24.0f, icon_y + 42.0f, hr.right - 24.0f, icon_y + 72.0f), brush_.Get());
        fmt_title_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        fmt_body_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush_->SetColor(theme_.muted);
        const wchar_t* hero_s = L"支持 FileGDB / PersonalGDB / Shapefile、中文拼音与工程文档 · < 1 MB 原生极速引擎";
        rt_->DrawTextW(hero_s, static_cast<UINT32>(std::wcslen(hero_s)), fmt_body_.Get(),
            D2D1::RectF(hr.left + 24.0f, icon_y + 74.0f, hr.right - 24.0f, icon_y + 100.0f), brush_.Get());
        fmt_body_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        // Primary CTA button
        D2D1_RECT_F cta_r = D2D1::RectF(mid_x - 108.0f, icon_y + 122.0f, mid_x + 108.0f, icon_y + 162.0f);
        hit_rects_.push_back({cta_r, kBtnHeroAddSource});
        draw_accent_button(cta_r, L"选择数据目录并建立索引", hovered_btn_ == kBtnHeroAddSource, fmt_center_.Get());

        // Subtle feature chips at bottom of hero card
        if (card_h >= 290.0f) {
            const wchar_t* feats[] = {L"微秒级倒排检索", L"拼音首字母 / 同义词", L"USN 实时增量监听"};
            float fx = mid_x - 208.0f;
            float fy = hr.bottom - 52.0f;
            for (int i = 0; i < 3; ++i) {
                D2D1_RECT_F fr = D2D1::RectF(fx, fy, fx + 132.0f, fy + 28.0f);
                brush_->SetColor(theme_.surface_subtle);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(fr, 14.0f, 14.0f), brush_.Get());
                brush_->SetColor(theme_.muted);
                rt_->DrawTextW(feats[i], static_cast<UINT32>(std::wcslen(feats[i])), fmt_center_.Get(), fr, brush_.Get());
                fx += 142.0f;
            }
        }
        return;
    }

    float y = top + 28.0f;
    brush_->SetColor(theme_.text);
    const wchar_t* heading = L"索引资产概览";
    rt_->DrawTextW(heading, static_cast<UINT32>(std::wcslen(heading)), fmt_title_.Get(),
        D2D1::RectF(x0, y, x0 + content_w, y + 26.0f), brush_.Get());

    brush_->SetColor(theme_.muted);
    std::wstring sub = L"数据源：" + (st.source_summary.empty() ? L"未配置" : st.source_summary) + L"  ·  " + st.status_text;
    rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), fmt_small_.Get(),
        D2D1::RectF(x0, y + 26.0f, x0 + content_w, y + 48.0f), brush_.Get());

    y += 64.0f;
    const float gap = 14.0f;
    const float card_w = (content_w - gap * 3.0f) * 0.25f;
    const float card_h = 108.0f;
    struct CardInfo { const wchar_t* label; uint64_t val; std::wstring detail; D2D1_COLOR_F accent; };
    CardInfo cards[4] = {
        {L"GIS 容器", stats.num_containers, L"SHP " + std::to_wstring(stats.num_shapefiles) + L" · GDB " + std::to_wstring(stats.num_filegdb) + L" · MDB " + std::to_wstring(stats.num_personalgdb), theme_.icon_gdb},
        {L"矢量/表数据集", stats.num_datasets, L"支持物理名 / 别名 / 拼音", theme_.icon_shp},
        {L"通用/工程文件", stats.num_files, L"CAD / 影像 / 文档 / 脚本", theme_.icon_file},
        {L"目录节点", stats.num_directories, L"实时 USN 增量同步", theme_.icon_dir}
    };
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F cr = D2D1::RectF(x0 + i * (card_w + gap), y, x0 + i * (card_w + gap) + card_w, y + card_h);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(cards[i].accent);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cr.left + 16.0f, cr.top + 16.0f, cr.left + 20.0f, cr.top + 32.0f), 2.0f, 2.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(cards[i].label, static_cast<UINT32>(std::wcslen(cards[i].label)), fmt_small_.Get(), D2D1::RectF(cr.left + 28.0f, cr.top + 14.0f, cr.right - 14.0f, cr.top + 32.0f), brush_.Get());
        std::wstring val_s = format_count(cards[i].val);
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(val_s.c_str(), static_cast<UINT32>(val_s.size()), fmt_metric_.Get(), D2D1::RectF(cr.left + 16.0f, cr.top + 38.0f, cr.right - 14.0f, cr.top + 74.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(cards[i].detail.c_str(), static_cast<UINT32>(cards[i].detail.size()), fmt_small_.Get(), D2D1::RectF(cr.left + 16.0f, cr.top + 78.0f, cr.right - 14.0f, cr.bottom - 12.0f), brush_.Get());
    }

    y += card_h + 18.0f;
    if (y + 132.0f < bottom && stats.num_datasets > 0) {
        D2D1_RECT_F gr = D2D1::RectF(x0, y, x0 + content_w, y + 132.0f);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(gr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(gr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(theme_.text);
        const wchar_t* gh = L"几何类型分布";
        rt_->DrawTextW(gh, static_cast<UINT32>(std::wcslen(gh)), fmt_body_bold_.Get(), D2D1::RectF(gr.left + 20.0f, gr.top + 16.0f, gr.right - 20.0f, gr.top + 36.0f), brush_.Get());

        struct GeomBar { const wchar_t* name; uint64_t count; };
        GeomBar bars[] = {
            {L"面 (Polygon)",  stats.geom_counts[GS_GEOM_POLYGON]},
            {L"线 (Polyline)", stats.geom_counts[GS_GEOM_POLYLINE]},
            {L"点 (Point)",    stats.geom_counts[GS_GEOM_POINT] + stats.geom_counts[GS_GEOM_MULTIPOINT]},
            {L"表 (Table)",    stats.geom_counts[GS_GEOM_TABLE]}
        };
        float bw = (content_w - 40.0f - 48.0f) * 0.25f;
        for (int i = 0; i < 4; ++i) {
            float bx = gr.left + 20.0f + i * (bw + 16.0f);
            float by = gr.top + 54.0f;
            float ratio = static_cast<float>(bars[i].count) / static_cast<float>(std::max<uint64_t>(1, stats.num_datasets));
            brush_->SetColor(theme_.muted);
            rt_->DrawTextW(bars[i].name, static_cast<UINT32>(std::wcslen(bars[i].name)), fmt_small_.Get(), D2D1::RectF(bx, by, bx + bw, by + 18.0f), brush_.Get());
            brush_->SetColor(theme_.hover);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by + 24.0f, bx + bw, by + 32.0f), 4.0f, 4.0f), brush_.Get());
            if (ratio > 0.0f) {
                brush_->SetColor(theme_.accent);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by + 24.0f, bx + std::max(6.0f, bw * ratio), by + 32.0f), 4.0f, 4.0f), brush_.Get());
            }
            std::wstring cnt = format_count(bars[i].count);
            brush_->SetColor(theme_.text);
            rt_->DrawTextW(cnt.c_str(), static_cast<UINT32>(cnt.size()), fmt_body_bold_.Get(), D2D1::RectF(bx, by + 40.0f, bx + bw, by + 60.0f), brush_.Get());
        }
    }
}

void MainWindow::draw_results_table(float table_w, float top, float bottom) {
    auto snap = core_ ? core_->get_results() : nullptr;
    const size_t n = snap ? snap->rows.size() : 0;
    last_table_right_ = table_w;

    float col_name_l = kPadX;
    float col_time_r = table_w - kPadX - 10.0f;
    float col_time_l = col_time_r - 126.0f;
    float col_size_l = col_time_l - 80.0f;
    float col_kind_l = col_size_l - 82.0f;
    float col_name_r = std::max(col_name_l + 180.0f, col_kind_l - 12.0f);

    brush_->SetColor(theme_.muted);
    rt_->DrawTextW(L"名称 / 路径", 7, fmt_small_.Get(), D2D1::RectF(col_name_l + 34.0f, top, col_name_r, top + kTableHeaderHeight), brush_.Get());
    if (col_kind_l > col_name_l + 180.0f) {
        rt_->DrawTextW(L"类型", 2, fmt_small_.Get(), D2D1::RectF(col_kind_l, top, col_size_l - 8.0f, top + kTableHeaderHeight), brush_.Get());
        rt_->DrawTextW(L"大小", 2, fmt_small_.Get(), D2D1::RectF(col_size_l, top, col_time_l - 8.0f, top + kTableHeaderHeight), brush_.Get());
        rt_->DrawTextW(L"修改时间", 4, fmt_small_.Get(), D2D1::RectF(col_time_l, top, col_time_r, top + kTableHeaderHeight), brush_.Get());
    }
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, top + kTableHeaderHeight), D2D1::Point2F(table_w, top + kTableHeaderHeight), brush_.Get(), 1.0f);

    float list_top = top + kTableHeaderHeight;
    float list_h = std::max(1.0f, bottom - list_top);
    last_table_top_ = list_top;
    last_table_bottom_ = bottom;

    if (n == 0) {
        brush_->SetColor(theme_.muted);
        const wchar_t* msg = L"未找到匹配资产，尝试缩短关键词或使用拼音首字母检索";
        rt_->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)), fmt_center_.Get(), D2D1::RectF(0.0f, list_top, table_w, bottom), brush_.Get());
        max_scroll_y_ = 0.0f;
        return;
    }

    float total_h = static_cast<float>(n) * kRowHeight;
    max_scroll_y_ = std::max(0.0f, total_h - list_h);
    clamp_scroll();

    size_t first = static_cast<size_t>(std::max(0.0f, scroll_y_ / kRowHeight));
    size_t last = std::min(n, static_cast<size_t>((scroll_y_ + list_h) / kRowHeight) + 2);

    rt_->PushAxisAlignedClip(D2D1::RectF(0.0f, list_top, table_w, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = first; i < last; ++i) {
        float ry = list_top + static_cast<float>(i) * kRowHeight - scroll_y_;
        const auto& row = snap->rows[i];

        D2D1_RECT_F row_r = D2D1::RectF(10.0f, ry + 2.0f, table_w - 14.0f, ry + kRowHeight - 2.0f);
        if (static_cast<int>(i) == selected_row_) {
            brush_->SetColor(theme_.selection);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(row_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
        } else if (static_cast<int>(i) == hovered_row_) {
            brush_->SetColor(theme_.hover);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(row_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
        }

        draw_asset_icon(row, col_name_l + 12.0f, ry + kRowHeight * 0.5f, 24.0f);
        draw_highlighted_text(row.display_name, current_query_, fmt_body_bold_.Get(),
            D2D1::RectF(col_name_l + 34.0f, ry + 5.0f, col_name_r, ry + 24.0f));

        brush_->SetColor(theme_.muted);
        const std::wstring& sub = row.full_path.empty() ? row.secondary_name : row.full_path;
        rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), fmt_small_.Get(),
            D2D1::RectF(col_name_l + 34.0f, ry + 23.0f, col_name_r, ry + 41.0f), brush_.Get());

        if (col_kind_l > col_name_l + 180.0f) {
            const wchar_t* badge = kind_badge_text(row);
            rt_->DrawTextW(badge, static_cast<UINT32>(std::wcslen(badge)), fmt_small_.Get(), D2D1::RectF(col_kind_l, ry, col_size_l - 8.0f, ry + kRowHeight), brush_.Get());
            std::wstring sz_s = format_bytes(row.file_size);
            rt_->DrawTextW(sz_s.c_str(), static_cast<UINT32>(sz_s.size()), fmt_small_.Get(), D2D1::RectF(col_size_l, ry, col_time_l - 8.0f, ry + kRowHeight), brush_.Get());
            std::wstring tm_s = format_filetime(row.modified_time);
            rt_->DrawTextW(tm_s.c_str(), static_cast<UINT32>(tm_s.size()), fmt_small_.Get(), D2D1::RectF(col_time_l, ry, col_time_r, ry + kRowHeight), brush_.Get());
        }
    }
    rt_->PopAxisAlignedClip();

    if (max_scroll_y_ > 0.0f) {
        float track_h = list_h - 6.0f;
        float thumb_h = std::max(28.0f, track_h * (list_h / total_h));
        float thumb_y = list_top + 3.0f + (track_h - thumb_h) * (scroll_y_ / max_scroll_y_);
        D2D1_COLOR_F sc = theme_.muted;
        sc.a = 0.35f;
        brush_->SetColor(sc);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(table_w - 8.0f, thumb_y, table_w - 4.0f, thumb_y + thumb_h), 2.0f, 2.0f), brush_.Get());
    }
}

void MainWindow::draw_details_drawer(float w, float top, float bottom) {
    if (!drawer_open_ || selected_row_ < 0 || !core_) return;
    auto snap = core_->get_results();
    if (!snap || selected_row_ >= static_cast<int>(snap->rows.size())) return;
    const auto& row = snap->rows[static_cast<size_t>(selected_row_)];

    float left = w - kDrawerWidth;
    brush_->SetColor(theme_.surface_subtle);
    rt_->FillRectangle(D2D1::RectF(left, top, w, bottom), brush_.Get());
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(left, top), D2D1::Point2F(left, bottom), brush_.Get(), 1.0f);

    D2D1_RECT_F close_r = D2D1::RectF(w - 36.0f, top + 12.0f, w - 12.0f, top + 36.0f);
    hit_rects_.push_back({close_r, kBtnDrawerClose});
    if (hovered_btn_ == kBtnDrawerClose) {
        brush_->SetColor(theme_.hover);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(close_r, 5.0f, 5.0f), brush_.Get());
    }
    brush_->SetColor(theme_.muted);
    float cx = (close_r.left + close_r.right) * 0.5f;
    float cy = (close_r.top + close_r.bottom) * 0.5f;
    rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 4.0f), D2D1::Point2F(cx + 4.0f, cy + 4.0f), brush_.Get(), 1.3f);
    rt_->DrawLine(D2D1::Point2F(cx + 4.0f, cy - 4.0f), D2D1::Point2F(cx - 4.0f, cy + 4.0f), brush_.Get(), 1.3f);

    draw_asset_icon(row, left + 30.0f, top + 30.0f, 30.0f);
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(row.display_name.c_str(), static_cast<UINT32>(row.display_name.size()), fmt_title_.Get(),
        D2D1::RectF(left + 52.0f, top + 14.0f, w - 40.0f, top + 46.0f), brush_.Get());

    float y = top + 64.0f;
    auto draw_kv = [&](const wchar_t* k, const std::wstring& v) {
        if (y + 38.0f > bottom - 60.0f) return;
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(k, static_cast<UINT32>(std::wcslen(k)), fmt_small_.Get(), D2D1::RectF(left + 18.0f, y, w - 18.0f, y + 16.0f), brush_.Get());
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(v.c_str(), static_cast<UINT32>(v.size()), fmt_body_.Get(), D2D1::RectF(left + 18.0f, y + 16.0f, w - 18.0f, y + 36.0f), brush_.Get());
        y += 46.0f;
    };

    draw_kv(L"资产类型", kind_badge_text(row));
    if (!row.secondary_name.empty()) draw_kv(L"物理名称", row.secondary_name);
    draw_kv(L"大小", format_bytes(row.file_size));
    draw_kv(L"修改时间", format_filetime(row.modified_time));

    if (row.kind == GS_ASSET_GIS_DATASET && row.dataset_id != UINT32_MAX) {
        auto meta = core_->get_dataset_details();
        if (meta.dataset_id == row.dataset_id && meta.loaded) {
            draw_kv(L"几何类型", geom_name(meta.geometry_type));
            draw_kv(L"要素数量", format_count(meta.feature_count));
            draw_kv(L"空间参考 (CRS)", meta.spatial_ref.empty() ? L"未定义" : meta.spatial_ref);
        } else {
            draw_kv(L"空间元数据", L"加载中...");
        }
    }
    draw_kv(L"位置路径", row.full_path.empty() ? L"-" : row.full_path);

    float btn_y = bottom - 50.0f;
    D2D1_RECT_F open_r = D2D1::RectF(left + 18.0f, btn_y, left + 140.0f, btn_y + 34.0f);
    D2D1_RECT_F copy_r = D2D1::RectF(left + 150.0f, btn_y, w - 18.0f, btn_y + 34.0f);
    hit_rects_.push_back({open_r, kBtnDrawerOpen});
    hit_rects_.push_back({copy_r, kBtnDrawerCopy});
    draw_accent_button(open_r, row.kind == GS_ASSET_GIS_DATASET ? L"定位文件" : L"打开", hovered_btn_ == kBtnDrawerOpen, fmt_center_.Get());
    draw_rounded_button(copy_r, L"复制路径", false, hovered_btn_ == kBtnDrawerCopy, fmt_center_.Get());
}

void MainWindow::draw_status_bar(float w, float h) {
    float top = h - kStatusBarHeight;
    brush_->SetColor(theme_.surface_subtle);
    rt_->FillRectangle(D2D1::RectF(0.0f, top, w, h), brush_.Get());
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, top), D2D1::Point2F(w, top), brush_.Get(), 1.0f);

    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    std::wstring left;
    if (!current_query_.empty()) {
        auto snap = core_ ? core_->get_results() : nullptr;
        if (snap) {
            wchar_t buf[160]{};
            std::swprintf(buf, 160, L"共 %u 项匹配（显示前 %zu 项） · 耗时 %.2f ms%s",
                snap->total_matched, snap->rows.size(), snap->elapsed_ms,
                snap->was_fuzzy ? L" · 已启用模糊纠错" : L"");
            left = buf;
        }
    } else {
        left = st.status_text;
    }

    const float right_w = 240.0f;
    brush_->SetColor(theme_.muted);
    rt_->DrawTextW(left.c_str(), static_cast<UINT32>(left.size()), fmt_small_.Get(),
        D2D1::RectF(kPadX, top, std::max(kPadX + 100.0f, w - right_w - kPadX), h), brush_.Get());

    wchar_t right_buf[128]{};
    std::swprintf(right_buf, 128, L"SDK 0.7.0  ·  %llu 数据集 / %llu 文件",
        static_cast<unsigned long long>(st.num_datasets),
        static_cast<unsigned long long>(st.num_files));
    fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    rt_->DrawTextW(right_buf, static_cast<UINT32>(std::wcslen(right_buf)), fmt_small_.Get(),
        D2D1::RectF(w - right_w - kPadX, top, w - kPadX, h), brush_.Get());
    fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void MainWindow::render() {
    create_device_resources();
    if (!rt_) return;

    rt_->BeginDraw();
    D2D1_SIZE_F sz = rt_->GetSize();
    hit_rects_.clear();
    rt_->Clear(theme_.surface);

    draw_header(sz.width);
    draw_chips(sz.width);

    float content_bottom = sz.height - kStatusBarHeight;
    if (current_query_.empty()) {
        draw_dashboard(sz.width, kContentTop, content_bottom);
    } else {
        float table_w = (drawer_open_ && selected_row_ >= 0 && sz.width > 740.0f) ? (sz.width - kDrawerWidth) : sz.width;
        draw_results_table(table_w, kContentTop, content_bottom);
        if (table_w < sz.width) {
            draw_details_drawer(sz.width, kContentTop, content_bottom);
        }
    }
    draw_status_bar(sz.width, sz.height);

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        discard_device_resources();
    }
}

} // namespace gsnative
