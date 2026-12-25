#include "MainWindow.h"
#include "resource.h"

#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <filesystem>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

namespace gsnative {

namespace {

constexpr wchar_t kWndClass[] = L"GeoSearchNativeMainWindow";
constexpr float kHeaderH = 66.0f;
constexpr float kChipBarH = 44.0f;
constexpr float kStatusBarHeight = 28.0f;
constexpr float kRowHeight = 46.0f;
constexpr float kTableHeaderHeight = 32.0f;
constexpr float kDrawerWidth = 304.0f;
constexpr float kPadX = 24.0f;
constexpr int kHotkeyQuickHud = 9001;
constexpr UINT_PTR kTimerProgressAnim = 4001;
constexpr UINT kTrayUid = 1;

constexpr float kDefaultWidthDip  = 1140.0f;
constexpr float kDefaultHeightDip = 730.0f;
constexpr float kMinWidthDip      = 820.0f;
constexpr float kMinHeightDip     = 540.0f;

UINT query_monitor_dpi_at_cursor() {
    POINT pt{};
    GetCursorPos(&pt);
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
    wchar_t raw[32]{};
    std::swprintf(raw, 32, L"%llu", static_cast<unsigned long long>(n));
    std::wstring s(raw);
    if (s.size() <= 3) return s;
    std::wstring out;
    out.reserve(s.size() + 4);
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0) out.push_back(L',');
        out.push_back(s[i]);
    }
    return out;
}

const wchar_t* match_field_label(uint32_t f) noexcept {
    switch (f) {
        case GS_KEY_PHYSICAL_NAME:    return L"物理名称";
        case GS_KEY_DATASET_ALIAS:    return L"数据集别名";
        case GS_KEY_STANDARD_SYNONYM: return L"行业同义词";
        case GS_KEY_USER_ALIAS:       return L"用户别名";
        default:                      return L"路径 / 文件名";
    }
}

const wchar_t* sort_mode_label(SortMode m) noexcept {
    switch (m) {
        case SortMode::NameAsc:  return L"名称 A→Z";
        case SortMode::SizeDesc: return L"大小 ↓";
        case SortMode::TimeDesc: return L"时间 ↓";
        default:                 return L"相关度";
    }
}

bool row_matches_file_lens(const UiAssetRow& r, int chip) noexcept {
    if (chip == 3) { // 工程/影像
        return r.file_class == GS_FILE_CLASS_GIS_PROJECT
            || r.file_class == GS_FILE_CLASS_GIS_LAYER
            || r.file_class == GS_FILE_CLASS_GIS_RASTER
            || r.file_class == GS_FILE_CLASS_GIS_TOOL;
    }
    if (chip == 4) { // 文档/表格/归档/图片
        return r.file_class == GS_FILE_CLASS_DOCUMENT
            || r.file_class == GS_FILE_CLASS_SPREADSHEET
            || r.file_class == GS_FILE_CLASS_ARCHIVE
            || r.file_class == GS_FILE_CLASS_IMAGE;
    }
    if (chip == 5) { // 脚本/目录/其他
        return r.file_class == GS_FILE_CLASS_SCRIPT
            || r.file_class == GS_FILE_CLASS_DIRECTORY
            || r.file_class == GS_FILE_CLASS_GENERAL
            || r.file_class == GS_FILE_CLASS_OTHER
            || r.file_class == GS_FILE_CLASS_UNKNOWN;
    }
    return true;
}

bool row_matches_geom(const UiAssetRow& r, GeomFilter gf) noexcept {
    if (gf == GeomFilter::All || r.kind != GS_ASSET_GIS_DATASET) return true;
    switch (gf) {
        case GeomFilter::Polygon:  return r.dataset_geometry == GS_GEOM_POLYGON;
        case GeomFilter::Polyline: return r.dataset_geometry == GS_GEOM_POLYLINE;
        case GeomFilter::Point:    return r.dataset_geometry == GS_GEOM_POINT || r.dataset_geometry == GS_GEOM_MULTIPOINT;
        case GeomFilter::Table:    return r.dataset_geometry == GS_GEOM_TABLE;
        default:                   return true;
    }
}

std::wstring format_elapsed_clock(uint64_t ms) {
    uint64_t sec = ms / 1000;
    uint64_t min = sec / 60;
    uint64_t rem_s = sec % 60;
    uint64_t tenth = (ms % 1000) / 100;
    wchar_t buf[32]{};
    std::swprintf(buf, 32, L"%02llu:%02llu.%llu",
        static_cast<unsigned long long>(min),
        static_cast<unsigned long long>(rem_s),
        static_cast<unsigned long long>(tenth));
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
    if (hwnd_) {
        KillTimer(hwnd_, kTimerProgressAnim);
        UnregisterHotKey(hwnd_, kHotkeyQuickHud);
    }
    remove_tray_icon();
    if (core_) core_->stop();
    if (edit_font_) DeleteObject(edit_font_);
    if (edit_bg_brush_) DeleteObject(edit_bg_brush_);
}

bool MainWindow::create(HINSTANCE hinstance, int ncmdshow, const std::wstring& initial_index_path) {
    hinstance_ = hinstance;
    settings_.load();
    active_chip_ = settings_.default_chip;
    apply_theme_from_settings();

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
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        win_x, win_y, win_w, win_h,
        nullptr, nullptr, hinstance, this);
    if (!hwnd_) return false;

    if (big_icon) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big_icon));
    if (sm_icon)  SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(sm_icon));

    // Enable drag-and-drop folders / .gdb / .shp / .mdb directly onto the window
    DragAcceptFiles(hwnd_, TRUE);

    dpi_ = GetDpiForWindow(hwnd_);
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;

    search_edit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 100, 24,
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(1001)),
        hinstance, nullptr);

    SendMessageW(search_edit_, EM_SETCUEBANNER, TRUE,
        reinterpret_cast<LPARAM>(L"搜索图层、要素、拼音或文件（可拖入目录添加索引）"));
    SetWindowSubclass(search_edit_, &MainWindow::search_edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));

    apply_dwm_theme();
    layout_child_controls();

    core_ = std::make_unique<CoreHost>(hwnd_);
    core_->start(initial_index_path);

    quick_hud_.create(hinstance_, core_.get(), d2d_factory_.Get(), dwrite_factory_.Get(), theme_);
    reregister_hotkey();
    setup_tray_icon();

    ShowWindow(hwnd_, ncmdshow);
    UpdateWindow(hwnd_);
    SetFocus(search_edit_);
    return true;
}

void MainWindow::apply_theme_from_settings() {
    switch (settings_.theme_mode) {
        case ThemeMode::Light:  theme_ = ThemeTokens::light(); break;
        case ThemeMode::Dark:   theme_ = ThemeTokens::dark(); break;
        default:                theme_ = ThemeTokens::from_system(); break;
    }
}

void MainWindow::reregister_hotkey() {
    if (!hwnd_) return;
    UnregisterHotKey(hwnd_, kHotkeyQuickHud);
    if (settings_.hotkey_mode == HotkeyMode::AltSpace) {
        RegisterHotKey(hwnd_, kHotkeyQuickHud, MOD_ALT | MOD_NOREPEAT, VK_SPACE);
    } else {
        RegisterHotKey(hwnd_, kHotkeyQuickHud, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'F');
    }
}

void MainWindow::sync_progress_timer() {
    if (!hwnd_ || !core_) return;
    auto ts = core_->get_task_state();
    bool need_timer = ts.is_busy || (ts.has_toast && !ts.toast_is_error);
    if (need_timer && !anim_timer_active_) {
        SetTimer(hwnd_, kTimerProgressAnim, 33, nullptr);
        anim_timer_active_ = true;
    } else if (!need_timer && anim_timer_active_) {
        KillTimer(hwnd_, kTimerProgressAnim);
        anim_timer_active_ = false;
    }
}

void MainWindow::set_page_mode(PageMode mode) {
    if (page_mode_ == mode) return;
    page_mode_ = mode;
    settings_scroll_y_ = 0.0f;
    hovered_btn_ = -1;
    hovered_payload_ = -1;
    if (search_edit_) {
        ShowWindow(search_edit_, mode == PageMode::Search ? SW_SHOW : SW_HIDE);
        if (mode == PageMode::Search) SetFocus(search_edit_);
    }
    if (mode == PageMode::Settings && core_) {
        core_->request_refresh_diagnostics();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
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
    std::wcsncpy(nid.szTip, L"Geo Search", ARRAYSIZE(nid.szTip) - 1);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) tray_added_ = true;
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
    if (page_mode_ == PageMode::Search && search_edit_) SetFocus(search_edit_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::show_tray_menu() {
    POINT pt{};
    GetCursorPos(&pt);
    std::wstring hk = settings_.hotkey_mode == HotkeyMode::AltSpace ? L"Alt+Space" : L"Ctrl+Shift+F";
    std::vector<PopupMenuItem> items = {
        {1, L"显示主窗口",     L""},
        {2, L"快速搜索 HUD",   hk},
        {0, L"",              L"", true},
        {3, L"索引源与设置...", L""},
        {4, L"增量更新索引",   L""},
        {0, L"",              L"", true},
        {5, L"退出 Geo Search", L""}
    };
    popup_menu_.show(hinstance_, hwnd_, theme_, d2d_factory_.Get(), dwrite_factory_.Get(), pt, std::move(items), [this](int id) {
        switch (id) {
            case 1: show_main_window(); break;
            case 2: quick_hud_.toggle(); break;
            case 3: show_main_window(); settings_tab_ = kTabSources; set_page_mode(PageMode::Settings); break;
            case 4: if (core_) core_->request_update_index(); break;
            case 5: exiting_ = true; DestroyWindow(hwnd_); break;
        }
    });
}

void MainWindow::show_sort_menu() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float w_dip = static_cast<float>(rc.right - rc.left) / dpi_scale_;
    POINT pt{static_cast<LONG>((w_dip - kPadX - 150.0f) * dpi_scale_), static_cast<LONG>((kHeaderH + 34.0f) * dpi_scale_)};
    ClientToScreen(hwnd_, &pt);
    std::vector<PopupMenuItem> items = {
        {1, sort_mode_ == SortMode::Relevance ? L"✓  相关度优先（默认）" : L"    相关度优先（默认）", L""},
        {2, sort_mode_ == SortMode::NameAsc   ? L"✓  名称 (A→Z)"         : L"    名称 (A→Z)",         L""},
        {3, sort_mode_ == SortMode::SizeDesc  ? L"✓  大小 (从大到小)"     : L"    大小 (从大到小)",     L""},
        {4, sort_mode_ == SortMode::TimeDesc  ? L"✓  修改时间 (最新优先)" : L"    修改时间 (最新优先)", L""}
    };
    popup_menu_.show(hinstance_, hwnd_, theme_, d2d_factory_.Get(), dwrite_factory_.Get(), pt, std::move(items), [this](int id) {
        switch (id) {
            case 1: sort_mode_ = SortMode::Relevance; break;
            case 2: sort_mode_ = SortMode::NameAsc;   break;
            case 3: sort_mode_ = SortMode::SizeDesc;  break;
            case 4: sort_mode_ = SortMode::TimeDesc;  break;
            default: return;
        }
        rebuild_display_rows();
        scroll_y_ = 0.0f;
        selected_row_ = -1;
        drawer_open_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
    });
}

void MainWindow::rebuild_display_rows() {
    display_rows_.clear();
    active_suggested_query_.clear();
    if (!core_) return;

    if (browse_active_) {
        auto bs = core_->get_browse_snapshot();
        if (bs) {
            browse_title_ = bs->title;
            display_rows_ = bs->rows;
        }
    } else if (!current_query_.empty()) {
        auto snap = core_->get_results();
        if (snap) {
            if (!snap->suggested_query.empty() && _wcsicmp(snap->suggested_query.c_str(), current_query_.c_str()) != 0) {
                active_suggested_query_ = snap->suggested_query;
            }
            display_rows_.reserve(snap->rows.size());
            for (const auto& r : snap->rows) {
                if (active_chip_ == kChipDatasets && !row_matches_geom(r, geom_filter_)) continue;
                if (active_chip_ >= kChipGisFiles && active_chip_ <= kChipOther) {
                    if (!row_matches_file_lens(r, active_chip_)) continue;
                }
                display_rows_.push_back(r);
            }
        }
    }

    if (sort_mode_ == SortMode::NameAsc) {
        std::stable_sort(display_rows_.begin(), display_rows_.end(), [](const UiAssetRow& a, const UiAssetRow& b) {
            return _wcsicmp(a.display_name.c_str(), b.display_name.c_str()) < 0;
        });
    } else if (sort_mode_ == SortMode::SizeDesc) {
        std::stable_sort(display_rows_.begin(), display_rows_.end(), [](const UiAssetRow& a, const UiAssetRow& b) {
            return a.file_size > b.file_size;
        });
    } else if (sort_mode_ == SortMode::TimeDesc) {
        std::stable_sort(display_rows_.begin(), display_rows_.end(), [](const UiAssetRow& a, const UiAssetRow& b) {
            return a.modified_time > b.modified_time;
        });
    }
}

void MainWindow::show_result_context_menu(POINT screen_pt) {
    if (selected_row_ < 0 || selected_row_ >= static_cast<int>(display_rows_.size())) return;
    const auto row = display_rows_[static_cast<size_t>(selected_row_)];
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
        if (p) { std::memcpy(p, text.c_str(), bytes); GlobalUnlock(hg); SetClipboardData(CF_UNICODETEXT, hg); }
        else GlobalFree(hg);
    }
    CloseClipboard();
}

void MainWindow::create_device_independent() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_factory_.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_factory_.GetAddressOf()));

    auto make_fmt = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size, IDWriteTextFormat** out, bool wrap = false) {
        dwrite_factory_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out);
        if (*out) {
            (*out)->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
            if (!wrap) {
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                (*out)->SetTrimming(&trim, nullptr);
            }
        }
    };

    const wchar_t* font = L"Segoe UI Variable Text";
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, fmt_title_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_REGULAR,   13.0f, fmt_body_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, fmt_body_bold_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fmt_small_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fmt_small_wrap_.GetAddressOf(), true);
    make_fmt(font, DWRITE_FONT_WEIGHT_SEMI_BOLD, 28.0f, fmt_metric_.GetAddressOf());
    make_fmt(font, DWRITE_FONT_WEIGHT_MEDIUM,    12.5f, fmt_center_.GetAddressOf());
    make_fmt(L"Cascadia Mono", DWRITE_FONT_WEIGHT_REGULAR, 12.0f, fmt_mono_.GetAddressOf(), true);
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
    int corner = 2;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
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

    const float left_limit  = 172.0f;
    const float right_limit = std::max(left_limit + 120.0f, w_dip - 224.0f);
    const float avail_w     = right_limit - left_limit;
    const float pill_w      = std::min(avail_w, 560.0f);
    const float pill_x      = left_limit + (avail_w - pill_w) * 0.5f;
    const float pill_y      = 13.0f;
    const float pill_h      = 40.0f;
    search_pill_rect_ = D2D1::RectF(pill_x, pill_y, pill_x + pill_w, pill_y + pill_h);

    if (edit_font_) DeleteObject(edit_font_);
    edit_font_ = CreateFontW(-static_cast<int>(14.0f * dpi_scale_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Text");
    SendMessageW(search_edit_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);

    int edit_h = static_cast<int>(20.0f * dpi_scale_);
    HDC hdc = GetDC(search_edit_);
    if (hdc) {
        HGDIOBJ old = SelectObject(hdc, edit_font_);
        TEXTMETRICW tm{};
        if (GetTextMetricsW(hdc, &tm)) edit_h = tm.tmHeight + 2;
        SelectObject(hdc, old);
        ReleaseDC(search_edit_, hdc);
    }

    int ex = static_cast<int>((pill_x + 40.0f) * dpi_scale_);
    int ew = static_cast<int>(std::max(40.0f, pill_w - 76.0f) * dpi_scale_);
    int ey = static_cast<int>(pill_y * dpi_scale_) + (static_cast<int>(pill_h * dpi_scale_) - edit_h) / 2;
    MoveWindow(search_edit_, ex, ey, ew, edit_h, TRUE);
}

LRESULT CALLBACK MainWindow::search_edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<MainWindow*>(ref);
    if (self && (msg == WM_SETFOCUS || msg == WM_KILLFOCUS)) InvalidateRect(self->hwnd_, nullptr, FALSE);
    if (msg == WM_KEYDOWN && self) {
        if (wparam == VK_DOWN) {
            int n = static_cast<int>(self->display_rows_.size());
            if (n > 0) self->select_row(std::min(n - 1, self->selected_row_ + 1));
            return 0;
        }
        if (wparam == VK_UP) {
            if (self->selected_row_ > 0) self->select_row(self->selected_row_ - 1);
            return 0;
        }
        if (wparam == VK_RETURN) {
            if (!self->current_query_.empty()) {
                self->settings_.add_recent_search(self->current_query_);
                self->settings_.save();
            }
            self->open_selected_item((GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            if (self->drawer_open_) { self->drawer_open_ = false; InvalidateRect(self->hwnd_, nullptr, FALSE); }
            else SetWindowTextW(hwnd, L"");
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
        case WM_DROPFILES: {
            on_drop_files(reinterpret_cast<HDROP>(wparam));
            return 0;
        }
        case WM_TIMER: {
            if (wparam == kTimerProgressAnim) {
                anim_phase_ += 0.035f;
                if (anim_phase_ > 1.0f) anim_phase_ -= 1.0f;
                if (core_) {
                    auto ts = core_->get_task_state();
                    if (!ts.is_busy && ts.has_toast && !ts.toast_is_error &&
                        GetTickCount64() - ts.toast_tick_ms > 4500) {
                        core_->dismiss_toast();
                    }
                    sync_progress_timer();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_HOTKEY: {
            if (wparam == kHotkeyQuickHud) { quick_hud_.toggle(); return 0; }
            break;
        }
        case WM_APP_TRAY_ICON: {
            if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) show_main_window();
            else if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) show_tray_menu();
            return 0;
        }
        case WM_CLOSE: {
            if (!exiting_ && tray_added_ && settings_.close_to_tray) {
                ShowWindow(hwnd_, SW_HIDE);
                discard_device_resources();
                return 0;
            }
            break;
        }
        case WM_SIZE: {
            if (wparam == SIZE_MINIMIZED) { discard_device_resources(); return 0; }
            layout_child_controls();
            if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lparam), HIWORD(lparam)));
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            update_dpi(HIWORD(wparam));
            auto* prc = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(hwnd_, nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETTINGCHANGE: {
            if (settings_.theme_mode == ThemeMode::System) {
                apply_theme_from_settings();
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
                set_page_mode(PageMode::Search);
                SetFocus(search_edit_);
                SendMessageW(search_edit_, EM_SETSEL, 0, -1);
                return 0;
            }
            if (wparam == VK_ESCAPE && page_mode_ == PageMode::Settings) {
                set_page_mode(PageMode::Search);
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
            rebuild_display_rows();
            scroll_y_ = 0.0f;
            selected_row_ = -1;
            drawer_open_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_APP_BROWSE_READY: {
            browse_loading_ = false;
            if (browse_active_) {
                rebuild_display_rows();
                scroll_y_ = 0.0f;
                selected_row_ = -1;
                drawer_open_ = false;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_APP_TASK_UPDATE: {
            sync_progress_timer();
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
            KillTimer(hwnd_, kTimerProgressAnim);
            UnregisterHotKey(hwnd_, kHotkeyQuickHud);
            remove_tray_icon();
            if (core_) core_->stop();
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd_, msg, wparam, lparam);
}

void MainWindow::on_drop_files(HDROP hdrop) {
    UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
    wchar_t buf[MAX_PATH * 2]{};
    for (UINT i = 0; i < count; ++i) {
        if (DragQueryFileW(hdrop, i, buf, ARRAYSIZE(buf)) > 0 && core_) {
            core_->request_add_source(buf);
        }
    }
    DragFinish(hdrop);
    settings_tab_ = kTabSources;
    set_page_mode(PageMode::Settings);
}

uint32_t MainWindow::current_kind_mask() const noexcept {
    switch (active_chip_) {
        case kChipDatasets:   return (1u << GS_ASSET_GIS_DATASET);
        case kChipContainers: return (1u << GS_ASSET_GIS_CONTAINER);
        case kChipGisFiles:
        case kChipDocs:
        case kChipOther:      return (1u << GS_ASSET_FILE) | (1u << GS_ASSET_DIRECTORY);
        default:              return GS_ASSET_KIND_MASK_ALL;
    }
}

void MainWindow::on_search_text_changed() {
    int len = GetWindowTextLengthW(search_edit_);
    std::wstring q(static_cast<size_t>(std::max(0, len)), L'\0');
    if (len > 0) GetWindowTextW(search_edit_, q.data(), len + 1);
    current_query_ = std::move(q);
    if (!current_query_.empty()) browse_active_ = false;
    if (current_query_.empty() && !browse_active_) {
        drawer_open_ = false;
        display_rows_.clear();
        active_suggested_query_.clear();
    }
    uint32_t req_limit = (active_chip_ >= kChipGisFiles) ? std::max<uint32_t>(settings_.result_limit, 1000u) : settings_.result_limit;
    if (core_) core_->submit_search(current_query_, current_kind_mask(), req_limit, settings_.build_search_flags(), hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::select_row(int idx) {
    selected_row_ = idx;
    drawer_open_ = (idx >= 0);
    if (idx >= 0 && core_ && idx < static_cast<int>(display_rows_.size())) {
        const auto& row = display_rows_[static_cast<size_t>(idx)];
        if (row.kind == GS_ASSET_GIS_DATASET && row.dataset_id != UINT32_MAX) {
            core_->request_dataset_metadata(row.dataset_id);
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::on_mouse_move(float x, float y) {
    int new_btn = -1;
    int new_payload = -1;
    for (const auto& hr : hit_rects_) {
        if (point_in_rect(hr.rect, x, y)) { new_btn = hr.id; new_payload = hr.payload; break; }
    }

    int new_row = -1;
    const bool list_mode = (!current_query_.empty() || browse_active_);
    if (page_mode_ == PageMode::Search && list_mode && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(display_rows_.size())) new_row = idx;
    }

    if (new_btn != hovered_btn_ || new_payload != hovered_payload_ || new_row != hovered_row_) {
        hovered_btn_ = new_btn;
        hovered_payload_ = new_payload;
        hovered_row_ = new_row;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::on_mouse_down(float x, float y, bool is_double_click) {
    for (const auto& hr : hit_rects_) {
        if (!point_in_rect(hr.rect, x, y)) continue;

        if (hr.id == kBtnBrandHome) { set_page_mode(PageMode::Search); return; }
        if (hr.id == kBtnSettings) {
            set_page_mode(page_mode_ == PageMode::Settings ? PageMode::Search : PageMode::Settings);
            return;
        }
        if (hr.id == kBtnBannerDismiss && core_) {
            core_->dismiss_toast();
            sync_progress_timer();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kBtnBannerCancel && core_) {
            core_->request_cancel_build();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kBtnAddSource || hr.id == kBtnHeroAddSource || hr.id == kBtnSrcAddFolder) {
            prompt_add_source_folder();
            return;
        }
        if (hr.id == kBtnSrcAddFile) { prompt_add_source_file(); return; }
        if (hr.id == kBtnSrcUpdateAll || hr.id == kBtnMaintUpdate) { if (core_) core_->request_update_index(); return; }
        if (hr.id == kBtnMaintCompact) { if (core_) core_->request_compact_index(); return; }
        if (hr.id == kBtnMaintVerify)  { if (core_) core_->request_verify_index(); return; }
        if (hr.id == kBtnMaintRepair)  { if (core_) core_->request_repair_index(); return; }
        if (hr.id == kBtnMaintOpenDir && core_) {
            auto st = core_->get_status();
            std::filesystem::path dir = std::filesystem::path(st.index_path).parent_path();
            ShellExecuteW(hwnd_, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        if (hr.id >= kNavBase && hr.id <= kNavBase + 4) {
            settings_tab_ = static_cast<SettingsTab>(hr.id - kNavBase);
            settings_scroll_y_ = 0.0f;
            if (settings_tab_ == kTabDiagnostics && core_) core_->request_refresh_diagnostics();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kBtnSrcOpenBase && core_) {
            auto srcs = core_->get_sources();
            if (hr.payload >= 0 && hr.payload < static_cast<int>(srcs.size())) {
                const auto& s = srcs[static_cast<size_t>(hr.payload)];
                if (s.is_directory) ShellExecuteW(hwnd_, L"open", s.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                else { std::wstring param = L"/select,\"" + s.path + L"\""; ShellExecuteW(hwnd_, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL); }
            }
            return;
        }
        if (hr.id == kBtnSrcRemoveBase && core_) {
            auto srcs = core_->get_sources();
            if (hr.payload >= 0 && hr.payload < static_cast<int>(srcs.size())) {
                core_->request_remove_source(srcs[static_cast<size_t>(hr.payload)].path);
            }
            return;
        }
        if (hr.id >= kChipAll && hr.id <= kChipOther) {
            active_chip_ = hr.id;
            if (active_chip_ != kChipDatasets) geom_filter_ = GeomFilter::All;
            if (browse_active_) {
                if (active_chip_ == kChipContainers && core_) {
                    browse_loading_ = true; browse_title_ = L"全部 GIS 容器浏览"; display_rows_.clear();
                    core_->request_browse_containers();
                } else if (active_chip_ == kChipDatasets && core_) {
                    browse_loading_ = true; browse_title_ = L"矢量/表数据集浏览"; display_rows_.clear();
                    core_->request_browse_datasets(geom_filter_);
                } else { browse_active_ = false; browse_loading_ = false; rebuild_display_rows(); }
            } else if (core_ && !current_query_.empty()) {
                uint32_t req_limit = (active_chip_ >= kChipGisFiles) ? std::max<uint32_t>(settings_.result_limit, 1000u) : settings_.result_limit;
                core_->submit_search(current_query_, current_kind_mask(), req_limit, settings_.build_search_flags(), hwnd_);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kGeomBase) {
            geom_filter_ = static_cast<GeomFilter>(hr.payload);
            if (browse_active_ && core_) { browse_loading_ = true; display_rows_.clear(); core_->request_browse_datasets(geom_filter_); }
            else { rebuild_display_rows(); scroll_y_ = 0.0f; selected_row_ = -1; drawer_open_ = false; }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kBtnSortMenu) { show_sort_menu(); return; }
        if (hr.id == kBtnSuggestion && !active_suggested_query_.empty()) {
            SetWindowTextW(search_edit_, active_suggested_query_.c_str());
            SetFocus(search_edit_);
            SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(active_suggested_query_.size()), static_cast<LPARAM>(active_suggested_query_.size()));
            return;
        }
        if (hr.id == kBtnBrowseBack) {
            browse_active_ = false;
            browse_loading_ = false;
            drawer_open_ = false;
            selected_row_ = -1;
            display_rows_.clear();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kDashContainers && core_) {
            browse_active_ = true;
            browse_loading_ = true;
            browse_title_ = L"全部 GIS 容器浏览";
            display_rows_.clear();
            active_chip_ = kChipContainers;
            core_->request_browse_containers();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kDashDatasets && core_) {
            browse_active_ = true;
            browse_loading_ = true;
            browse_title_ = L"全部矢量/表数据集浏览";
            display_rows_.clear();
            active_chip_ = kChipDatasets;
            geom_filter_ = GeomFilter::All;
            core_->request_browse_datasets(GeomFilter::All);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kDashGeomBase && core_) {
            browse_active_ = true;
            browse_loading_ = true;
            browse_title_ = L"数据集筛选浏览";
            display_rows_.clear();
            active_chip_ = kChipDatasets;
            geom_filter_ = static_cast<GeomFilter>(hr.payload);
            core_->request_browse_datasets(geom_filter_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kRecentBase && hr.payload >= 0 && hr.payload < static_cast<int>(settings_.recent_searches.size())) {
            std::wstring q = settings_.recent_searches[static_cast<size_t>(hr.payload)];
            SetWindowTextW(search_edit_, q.c_str());
            SetFocus(search_edit_);
            SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(q.size()), static_cast<LPARAM>(q.size()));
            return;
        }
        if (hr.id == kBtnClearHistory) {
            settings_.recent_searches.clear();
            settings_.save();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kColSortName || hr.id == kColSortSize || hr.id == kColSortTime) {
            SortMode target = (hr.id == kColSortName) ? SortMode::NameAsc
                            : (hr.id == kColSortSize) ? SortMode::SizeDesc
                                                      : SortMode::TimeDesc;
            sort_mode_ = (sort_mode_ == target) ? SortMode::Relevance : target;
            rebuild_display_rows();
            scroll_y_ = 0.0f;
            selected_row_ = -1;
            drawer_open_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kBtnClearSearch) { SetWindowTextW(search_edit_, L""); SetFocus(search_edit_); return; }
        if (hr.id == kBtnDrawerClose) { drawer_open_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kBtnDrawerOpen)  { open_selected_item(false); return; }
        if (hr.id == kBtnDrawerCopy && selected_row_ >= 0 && selected_row_ < static_cast<int>(display_rows_.size())) {
            copy_to_clipboard(display_rows_[static_cast<size_t>(selected_row_)].full_path);
            return;
        }
        // Search toggles
        if (hr.id == kToggleSmart)    { settings_.smart_search = !settings_.smart_search; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kToggleDict)     { settings_.dict_expansion = !settings_.dict_expansion; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kTogglePinyin)   { settings_.pinyin_search = !settings_.pinyin_search; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kToggleFuzzy)    { settings_.fuzzy_recovery = !settings_.fuzzy_recovery; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kToggleSidecars) { settings_.show_internal_components = !settings_.show_internal_components; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kLimitOption)    { settings_.result_limit = static_cast<uint32_t>(hr.payload); settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kDefaultScopeOpt){ settings_.default_chip = hr.payload; active_chip_ = hr.payload; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }

        // General toggles
        if (hr.id == kThemeOpt) {
            settings_.theme_mode = static_cast<ThemeMode>(hr.payload);
            settings_.save();
            apply_theme_from_settings();
            apply_dwm_theme();
            quick_hud_.set_theme(theme_);
            return;
        }
        if (hr.id == kToggleTray) { settings_.close_to_tray = !settings_.close_to_tray; settings_.save(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (hr.id == kToggleAutostart) {
            bool target = !settings_.startup_with_windows;
            if (AppSettings::set_autostart_enabled(target)) settings_.startup_with_windows = target;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (hr.id == kHotkeyOpt) {
            settings_.hotkey_mode = static_cast<HotkeyMode>(hr.payload);
            settings_.save();
            reregister_hotkey();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        // Diagnostics
        if (hr.id == kBtnDiagRefresh && core_) { core_->request_refresh_diagnostics(); return; }
        if (hr.id == kBtnDiagCopy && core_) { copy_to_clipboard(core_->get_status().diagnostics_text); return; }
    }

    if (page_mode_ == PageMode::Search && (!current_query_.empty() || browse_active_) && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(display_rows_.size())) {
            select_row(idx);
            if (is_double_click) open_selected_item(false);
        }
    }
}

void MainWindow::on_right_click(float x, float y, POINT screen_pt) {
    if (page_mode_ == PageMode::Search && (!current_query_.empty() || browse_active_) && x < last_table_right_ && y >= last_table_top_ && y <= last_table_bottom_) {
        int idx = static_cast<int>((y - last_table_top_ + scroll_y_) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(display_rows_.size())) {
            select_row(idx);
            show_result_context_menu(screen_pt);
        }
    }
}

void MainWindow::on_mouse_wheel(short delta) {
    if (page_mode_ == PageMode::Settings) {
        settings_scroll_y_ -= (static_cast<float>(delta) / WHEEL_DELTA) * 56.0f;
        settings_scroll_y_ = std::clamp(settings_scroll_y_, 0.0f, std::max(0.0f, settings_max_scroll_y_));
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (current_query_.empty() && !browse_active_) return;
    scroll_y_ -= (static_cast<float>(delta) / WHEEL_DELTA) * (kRowHeight * 2.5f);
    clamp_scroll();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::clamp_scroll() {
    scroll_y_ = std::clamp(scroll_y_, 0.0f, std::max(0.0f, max_scroll_y_));
}

void MainWindow::open_selected_item(bool locate_only) {
    if (selected_row_ < 0 || selected_row_ >= static_cast<int>(display_rows_.size())) return;
    const auto& row = display_rows_[static_cast<size_t>(selected_row_)];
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
                if (core_) core_->request_add_source(path);
                CoTaskMemFree(path);
            }
        }
    }
}

void MainWindow::prompt_add_source_file() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(dlg.GetAddressOf())))) return;
    COMDLG_FILTERSPEC spec[] = {
        {L"GIS 数据容器 (*.shp;*.mdb)", L"*.shp;*.mdb"},
        {L"所有文件 (*.*)", L"*.*"}
    };
    dlg->SetFileTypes(2, spec);
    dlg->SetTitle(L"选择 Shapefile (.shp) 或 PersonalGDB (.mdb)");
    if (SUCCEEDED(dlg->Show(hwnd_))) {
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (SUCCEEDED(dlg->GetResult(item.GetAddressOf()))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                if (core_) core_->request_add_source(path);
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

void MainWindow::draw_toggle_switch(const D2D1_RECT_F& track, bool on) {
    float r = (track.bottom - track.top) * 0.5f;
    if (on) {
        brush_->SetColor(theme_.accent);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(track, r, r), brush_.Get());
        brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(track.right - r, (track.top + track.bottom) * 0.5f), r - 3.5f, r - 3.5f), brush_.Get());
    } else {
        brush_->SetColor(theme_.hover);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(track, r, r), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(track, r, r), brush_.Get(), 1.0f);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(track.left + r, (track.top + track.bottom) * 0.5f), r - 4.0f, r - 4.0f), brush_.Get());
    }
}

void MainWindow::draw_header(float w) {
    // Clickable brand home zone
    D2D1_RECT_F brand_r = D2D1::RectF(kPadX, 14.0f, 166.0f, 52.0f);
    hit_rects_.push_back({brand_r, kBtnBrandHome, 0});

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

    if (page_mode_ == PageMode::Search) {
        D2D1_ROUNDED_RECT pill_rr{search_pill_rect_, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium};
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(pill_rr, brush_.Get());
        const bool focused = (GetFocus() == search_edit_);
        brush_->SetColor(focused ? theme_.accent : theme_.card_border);
        rt_->DrawRoundedRectangle(pill_rr, brush_.Get(), 1.0f);

        float gx = search_pill_rect_.left + 19.0f;
        float gy = (search_pill_rect_.top + search_pill_rect_.bottom) * 0.5f - 1.0f;
        brush_->SetColor(focused ? theme_.accent : theme_.muted);
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(gx, gy), 5.2f, 5.2f), brush_.Get(), 1.5f);
        rt_->DrawLine(D2D1::Point2F(gx + 3.8f, gy + 3.8f), D2D1::Point2F(gx + 7.4f, gy + 7.4f), brush_.Get(), 1.5f);

        if (!current_query_.empty()) {
            D2D1_RECT_F clear_r = D2D1::RectF(search_pill_rect_.right - 32.0f, search_pill_rect_.top + 7.0f, search_pill_rect_.right - 8.0f, search_pill_rect_.bottom - 7.0f);
            hit_rects_.push_back({clear_r, kBtnClearSearch, 0});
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
    } else {
        brush_->SetColor(theme_.muted);
        const wchar_t* crumb = L"/  设置与多源管理";
        rt_->DrawTextW(crumb, static_cast<UINT32>(std::wcslen(crumb)), fmt_body_.Get(),
            D2D1::RectF(172.0f, 13.0f, 400.0f, 53.0f), brush_.Get());
    }

    // Right actions
    D2D1_RECT_F settings_r = D2D1::RectF(w - kPadX - 78.0f, 17.0f, w - kPadX, 49.0f);
    D2D1_RECT_F add_r      = D2D1::RectF(settings_r.left - 102.0f, 17.0f, settings_r.left - 10.0f, 49.0f);
    hit_rects_.push_back({add_r, kBtnAddSource, 0});
    hit_rects_.push_back({settings_r, kBtnSettings, 0});
    draw_rounded_button(add_r, L"+ 添加源", false, hovered_btn_ == kBtnAddSource, fmt_center_.Get());
    draw_rounded_button(settings_r, page_mode_ == PageMode::Settings ? L"返回搜索" : L"设置/源",
        page_mode_ == PageMode::Settings, hovered_btn_ == kBtnSettings, fmt_center_.Get());
}

float MainWindow::draw_chips(float w) {
    struct ChipDef { int id; const wchar_t* text; float width; };
    const ChipDef chips[] = {
        {kChipAll,        L"全部",      54.0f},
        {kChipDatasets,   L"矢量图层",  76.0f},
        {kChipContainers, L"GIS 容器",  76.0f},
        {kChipGisFiles,   L"工程/影像", 82.0f},
        {kChipDocs,       L"文档/表格", 82.0f},
        {kChipOther,      L"脚本/其他", 82.0f}
    };
    float x = kPadX;
    for (const auto& c : chips) {
        D2D1_RECT_F r = D2D1::RectF(x, kHeaderH + 4.0f, x + c.width, kHeaderH + 32.0f);
        hit_rects_.push_back({r, c.id, 0});
        draw_rounded_button(r, c.text, active_chip_ == c.id, hovered_btn_ == c.id, fmt_center_.Get());
        x += c.width + 6.0f;
    }

    // Right-aligned Fluent Sort button (never unstyled Win32 ComboBox)
    std::wstring sort_lbl = std::wstring(L"排序：") + sort_mode_label(sort_mode_) + L"  ▾";
    D2D1_RECT_F sort_r = D2D1::RectF(w - kPadX - 126.0f, kHeaderH + 4.0f, w - kPadX, kHeaderH + 32.0f);
    hit_rects_.push_back({sort_r, kBtnSortMenu, 0});
    draw_rounded_button(sort_r, sort_lbl.c_str(), sort_mode_ != SortMode::Relevance, hovered_btn_ == kBtnSortMenu, fmt_center_.Get());

    if (w >= 900.0f && sort_r.left - x > 180.0f) {
        brush_->SetColor(theme_.placeholder);
        const wchar_t* hint = settings_.hotkey_mode == HotkeyMode::AltSpace
            ? L"Alt+Space 快速唤起"
            : L"Ctrl+Shift+F 快速唤起";
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt_->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)), fmt_small_.Get(),
            D2D1::RectF(x + 12.0f, kHeaderH + 4.0f, sort_r.left - 14.0f, kHeaderH + 32.0f), brush_.Get());
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    float bottom_y = kHeaderH + kChipBarH;
    // Contextual Geometry sub-filter bar shown only on 矢量图层 lens
    if (active_chip_ == kChipDatasets) {
        struct GeomDef { GeomFilter gf; const wchar_t* label; float width; };
        const GeomDef gdefs[] = {
            {GeomFilter::All,      L"全部几何", 72.0f},
            {GeomFilter::Polygon,  L"面 (Polygon)", 88.0f},
            {GeomFilter::Polyline, L"线 (Polyline)", 90.0f},
            {GeomFilter::Point,    L"点 (Point)", 76.0f},
            {GeomFilter::Table,    L"属性表 (Table)", 94.0f}
        };
        float gx = kPadX;
        for (const auto& gd : gdefs) {
            D2D1_RECT_F gr = D2D1::RectF(gx, bottom_y - 2.0f, gx + gd.width, bottom_y + 24.0f);
            hit_rects_.push_back({gr, kGeomBase, static_cast<int>(gd.gf)});
            bool active = (geom_filter_ == gd.gf);
            bool hov = (hovered_btn_ == kGeomBase && hovered_payload_ == static_cast<int>(gd.gf));
            if (active) {
                brush_->SetColor(theme_.accent_soft);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush_.Get());
                brush_->SetColor(theme_.accent);
                rt_->DrawRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush_.Get(), 1.0f);
                brush_->SetColor(theme_.accent);
            } else {
                brush_->SetColor(hov ? theme_.hover : theme_.surface_subtle);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush_.Get());
                brush_->SetColor(theme_.muted);
            }
            rt_->DrawTextW(gd.label, static_cast<UINT32>(std::wcslen(gd.label)), fmt_center_.Get(), gr, brush_.Get());
            gx += gd.width + 8.0f;
        }
        bottom_y += 34.0f;
    }

    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, bottom_y - 1.0f), D2D1::Point2F(w, bottom_y - 1.0f), brush_.Get(), 1.0f);
    return bottom_y;
}

float MainWindow::draw_suggestion_bar(float table_w, float top) {
    if (active_suggested_query_.empty()) return top;
    const float h = 34.0f;
    D2D1_RECT_F sr = D2D1::RectF(kPadX, top + 6.0f, table_w - kPadX, top + 6.0f + h);
    hit_rects_.push_back({sr, kBtnSuggestion, 0});
    brush_->SetColor(hovered_btn_ == kBtnSuggestion ? theme_.accent_soft : theme_.surface_subtle);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
    brush_->SetColor(theme_.accent);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get(), 0.8f);
    std::wstring msg = L"您是不是要找： " + active_suggested_query_ + L"    （点击替换搜索）";
    rt_->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), fmt_body_.Get(),
        D2D1::RectF(sr.left + 12.0f, sr.top, sr.right - 12.0f, sr.bottom), brush_.Get());
    return top + h + 12.0f;
}

float MainWindow::draw_browse_bar(float table_w, float top) {
    const float h = 38.0f;
    D2D1_RECT_F br = D2D1::RectF(kPadX, top + 8.0f, kPadX + 94.0f, top + 8.0f + 28.0f);
    hit_rects_.push_back({br, kBtnBrowseBack, 0});
    draw_rounded_button(br, L"← 返回概览", false, hovered_btn_ == kBtnBrowseBack, fmt_center_.Get());
    brush_->SetColor(theme_.text);
    std::wstring title = browse_title_ + (browse_loading_ ? L"  ·  加载中..." : (L"  ·  共 " + format_count(display_rows_.size()) + L" 项"));
    rt_->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmt_body_bold_.Get(),
        D2D1::RectF(br.right + 14.0f, top + 6.0f, table_w - kPadX, top + 38.0f), brush_.Get());
    return top + h + 4.0f;
}

float MainWindow::draw_progress_banner(float left_x, float width, float top) {
    if (!core_) return top;
    auto ts = core_->get_task_state();
    if (!ts.is_busy && !ts.has_toast) return top;

    const float banner_h = ts.is_busy ? 46.0f : 38.0f;
    D2D1_RECT_F br = D2D1::RectF(left_x, top + 8.0f, left_x + width, top + 8.0f + banner_h);
    D2D1_ROUNDED_RECT rr{br, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};

    if (ts.is_busy) {
        brush_->SetColor(theme_.accent_soft);
        rt_->FillRoundedRectangle(rr, brush_.Get());
        brush_->SetColor(theme_.accent);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);

        std::wstring line = ts.phase_text;
        if (ts.items_total > 0) {
            uint64_t pct = std::min<uint64_t>(100, (ts.items_done * 100) / ts.items_total);
            line += L" · " + std::to_wstring(pct) + L"% (" + format_count(ts.items_done) + L" / " + format_count(ts.items_total) + L")";
        } else if (ts.items_done > 0) {
            line += L" · 已扫描 " + format_count(ts.items_done) + L" 项";
        }
        if (!ts.current_item.empty()) {
            line += L" · " + ts.current_item;
        } else if (!ts.target_path.empty()) {
            line += L" · " + ts.target_path;
        }
        if (ts.queued_count > 0) line += L"  (队列 +" + std::to_wstring(ts.queued_count) + L")";

        uint64_t elapsed_ms = GetTickCount64() >= ts.start_tick_ms ? (GetTickCount64() - ts.start_tick_ms) : 0;
        std::wstring clk = L"已用时 " + format_elapsed_clock(elapsed_ms);

        float right_reserve = ts.can_cancel ? 186.0f : 120.0f;
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(line.c_str(), static_cast<UINT32>(line.size()), fmt_body_bold_.Get(),
            D2D1::RectF(br.left + 14.0f, br.top + 4.0f, br.right - right_reserve, br.top + 28.0f), brush_.Get());

        brush_->SetColor(theme_.accent);
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt_->DrawTextW(clk.c_str(), static_cast<UINT32>(clk.size()), fmt_small_.Get(),
            D2D1::RectF(br.right - right_reserve, br.top + 4.0f, br.right - (ts.can_cancel ? 74.0f : 14.0f), br.top + 28.0f), brush_.Get());
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        if (ts.can_cancel) {
            D2D1_RECT_F cancel_r = D2D1::RectF(br.right - 64.0f, br.top + 6.0f, br.right - 14.0f, br.top + 29.0f);
            hit_rects_.push_back({cancel_r, kBtnBannerCancel, 0});
            draw_rounded_button(cancel_r, L"取消", false, hovered_btn_ == kBtnBannerCancel, fmt_center_.Get());
        }

        // Smooth determinate bar when items_total > 0, else Fluent indeterminate sliding bar
        float track_l = br.left + 14.0f;
        float track_r = br.right - 14.0f;
        float track_w = std::max(20.0f, track_r - track_l);
        float track_y = br.bottom - 10.0f;
        brush_->SetColor(theme_.card_border);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track_l, track_y, track_r, track_y + 4.0f), 2.0f, 2.0f), brush_.Get());

        if (ts.items_total > 0) {
            float ratio = std::clamp(static_cast<float>(ts.items_done) / static_cast<float>(ts.items_total), 0.0f, 1.0f);
            if (ratio > 0.0f) {
                brush_->SetColor(theme_.accent);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track_l, track_y, track_l + std::max(6.0f, track_w * ratio), track_y + 4.0f), 2.0f, 2.0f), brush_.Get());
            }
        } else {
            float seg_w = track_w * 0.24f;
            float pos = track_l - seg_w + (track_w + seg_w) * anim_phase_;
            float sl = std::max(track_l, pos);
            float sr = std::min(track_r, pos + seg_w);
            if (sr > sl) {
                brush_->SetColor(theme_.accent);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sl, track_y, sr, track_y + 4.0f), 2.0f, 2.0f), brush_.Get());
            }
        }
    } else if (ts.has_toast) {
        D2D1_COLOR_F bg = ts.toast_is_error ? ThemeTokens::rgba(0xDC2626, theme_.is_dark ? 0.22f : 0.10f)
                                            : ThemeTokens::rgba(0x0F7B6C, theme_.is_dark ? 0.24f : 0.10f);
        D2D1_COLOR_F bd = ts.toast_is_error ? ThemeTokens::rgba(0xDC2626, 0.55f)
                                            : ThemeTokens::rgba(0x0F7B6C, 0.45f);
        brush_->SetColor(bg);
        rt_->FillRoundedRectangle(rr, brush_.Get());
        brush_->SetColor(bd);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);

        brush_->SetColor(theme_.text);
        rt_->DrawTextW(ts.toast_text.c_str(), static_cast<UINT32>(ts.toast_text.size()), fmt_body_.Get(),
            D2D1::RectF(br.left + 14.0f, br.top, br.right - 38.0f, br.bottom), brush_.Get());

        D2D1_RECT_F close_r = D2D1::RectF(br.right - 30.0f, br.top + 7.0f, br.right - 6.0f, br.bottom - 7.0f);
        hit_rects_.push_back({close_r, kBtnBannerDismiss, 0});
        brush_->SetColor(theme_.muted);
        float cx = (close_r.left + close_r.right) * 0.5f;
        float cy = (close_r.top + close_r.bottom) * 0.5f;
        rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 4.0f), D2D1::Point2F(cx + 4.0f, cy + 4.0f), brush_.Get(), 1.3f);
        rt_->DrawLine(D2D1::Point2F(cx + 4.0f, cy - 4.0f), D2D1::Point2F(cx - 4.0f, cy + 4.0f), brush_.Get(), 1.3f);
    }

    return top + banner_h + 16.0f;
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

    if (stats.num_containers == 0 && stats.num_datasets == 0 && stats.num_files == 0 && !st.is_building) {
        float card_w = std::min(content_w, 600.0f);
        float card_h = std::min(avail_h - 32.0f, 320.0f);
        float cx = (w - card_w) * 0.5f;
        float cy = top + std::max(14.0f, (avail_h - card_h) * 0.42f);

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

        D2D1_RECT_F cta_r = D2D1::RectF(mid_x - 108.0f, icon_y + 122.0f, mid_x + 108.0f, icon_y + 162.0f);
        hit_rects_.push_back({cta_r, kBtnHeroAddSource, 0});
        draw_accent_button(cta_r, L"选择数据目录并建立索引", hovered_btn_ == kBtnHeroAddSource, fmt_center_.Get());

        if (card_h >= 290.0f) {
            const wchar_t* feats[] = {L"支持拖放文件夹", L"多源管理与增量更新", L"USN 实时增量监听"};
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

    float y = top + 24.0f;
    brush_->SetColor(theme_.text);
    const wchar_t* heading = L"索引资产概览";
    rt_->DrawTextW(heading, static_cast<UINT32>(std::wcslen(heading)), fmt_title_.Get(), D2D1::RectF(x0, y, x0 + content_w, y + 26.0f), brush_.Get());
    brush_->SetColor(theme_.muted);
    std::wstring sub = L"数据源：" + (st.source_summary.empty() ? L"未配置" : st.source_summary) + L"  ·  " + st.status_text;
    rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), fmt_small_.Get(), D2D1::RectF(x0, y + 26.0f, x0 + content_w, y + 48.0f), brush_.Get());

    y += 62.0f;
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
        int click_id = (i == 0) ? kDashContainers : (i == 1 ? kDashDatasets : -1);
        if (click_id >= 0) hit_rects_.push_back({cr, click_id, 0});
        bool hov = (click_id >= 0 && hovered_btn_ == click_id);
        brush_->SetColor(hov ? theme_.hover : theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(hov ? theme_.accent : theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(cards[i].accent);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cr.left + 16.0f, cr.top + 16.0f, cr.left + 20.0f, cr.top + 32.0f), 2.0f, 2.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(cards[i].label, static_cast<UINT32>(std::wcslen(cards[i].label)), fmt_small_.Get(), D2D1::RectF(cr.left + 28.0f, cr.top + 14.0f, cr.right - 50.0f, cr.top + 32.0f), brush_.Get());
        if (click_id >= 0) {
            brush_->SetColor(hov ? theme_.accent : theme_.placeholder);
            fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            rt_->DrawTextW(L"浏览 ›", 4, fmt_small_.Get(), D2D1::RectF(cr.right - 58.0f, cr.top + 14.0f, cr.right - 14.0f, cr.top + 32.0f), brush_.Get());
            fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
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
        const wchar_t* gh = L"几何类型分布（点击任意类型下钻浏览）";
        rt_->DrawTextW(gh, static_cast<UINT32>(std::wcslen(gh)), fmt_body_bold_.Get(), D2D1::RectF(gr.left + 20.0f, gr.top + 16.0f, gr.right - 20.0f, gr.top + 36.0f), brush_.Get());
        struct GeomBar { const wchar_t* name; uint64_t count; GeomFilter gf; };
        GeomBar bars[] = {
            {L"面 (Polygon)",  stats.geom_counts[GS_GEOM_POLYGON], GeomFilter::Polygon},
            {L"线 (Polyline)", stats.geom_counts[GS_GEOM_POLYLINE], GeomFilter::Polyline},
            {L"点 (Point)",    stats.geom_counts[GS_GEOM_POINT] + stats.geom_counts[GS_GEOM_MULTIPOINT], GeomFilter::Point},
            {L"表 (Table)",    stats.geom_counts[GS_GEOM_TABLE], GeomFilter::Table}
        };
        float bw = (content_w - 40.0f - 48.0f) * 0.25f;
        for (int i = 0; i < 4; ++i) {
            float bx = gr.left + 20.0f + i * (bw + 16.0f);
            float by = gr.top + 54.0f;
            D2D1_RECT_F hit_b = D2D1::RectF(bx - 6.0f, by - 6.0f, bx + bw + 6.0f, by + 64.0f);
            hit_rects_.push_back({hit_b, kDashGeomBase, static_cast<int>(bars[i].gf)});
            if (hovered_btn_ == kDashGeomBase && hovered_payload_ == static_cast<int>(bars[i].gf)) {
                brush_->SetColor(theme_.hover);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(hit_b, 8.0f, 8.0f), brush_.Get());
            }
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
        y += 150.0f;
    }

    // Recent search history chips
    if (!settings_.recent_searches.empty() && y + 60.0f < bottom) {
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(L"最近搜索", 4, fmt_small_.Get(), D2D1::RectF(x0, y, x0 + 80.0f, y + 22.0f), brush_.Get());
        D2D1_RECT_F clr_r = D2D1::RectF(x0 + content_w - 56.0f, y, x0 + content_w, y + 22.0f);
        hit_rects_.push_back({clr_r, kBtnClearHistory, 0});
        brush_->SetColor(hovered_btn_ == kBtnClearHistory ? theme_.accent : theme_.placeholder);
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt_->DrawTextW(L"清空历史", 4, fmt_small_.Get(), clr_r, brush_.Get());
        fmt_small_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        float rx = x0;
        float ry = y + 28.0f;
        const size_t max_hist = std::min<size_t>(settings_.recent_searches.size(), 8);
        for (size_t i = 0; i < max_hist; ++i) {
            const auto& q = settings_.recent_searches[i];
            float chip_w = std::clamp(static_cast<float>(q.size()) * 13.0f + 28.0f, 64.0f, 220.0f);
            if (rx + chip_w > x0 + content_w) break;
            D2D1_RECT_F hr = D2D1::RectF(rx, ry, rx + chip_w, ry + 30.0f);
            hit_rects_.push_back({hr, kRecentBase, static_cast<int>(i)});
            draw_rounded_button(hr, q.c_str(), false, hovered_btn_ == kRecentBase && hovered_payload_ == static_cast<int>(i), fmt_center_.Get());
            rx += chip_w + 8.0f;
        }
    }
}

void MainWindow::draw_results_table(float table_w, float top, float bottom) {
    const size_t n = display_rows_.size();
    last_table_right_ = table_w;

    float col_name_l = kPadX;
    float col_time_r = table_w - kPadX - 10.0f;
    float col_time_l = col_time_r - 126.0f;
    float col_size_l = col_time_l - 80.0f;
    float col_kind_l = col_size_l - 82.0f;
    float col_name_r = std::max(col_name_l + 180.0f, col_kind_l - 12.0f);

    // Clickable column headers for instant sort toggle
    D2D1_RECT_F h_name = D2D1::RectF(col_name_l + 34.0f, top, col_name_r, top + kTableHeaderHeight);
    hit_rects_.push_back({h_name, kColSortName, 0});
    brush_->SetColor((sort_mode_ == SortMode::NameAsc || hovered_btn_ == kColSortName) ? theme_.accent : theme_.muted);
    const wchar_t* name_hdr = sort_mode_ == SortMode::NameAsc ? L"名称 / 路径  ↑" : L"名称 / 路径";
    rt_->DrawTextW(name_hdr, static_cast<UINT32>(std::wcslen(name_hdr)), fmt_small_.Get(), h_name, brush_.Get());

    if (col_kind_l > col_name_l + 180.0f) {
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(L"类型", 2, fmt_small_.Get(), D2D1::RectF(col_kind_l, top, col_size_l - 8.0f, top + kTableHeaderHeight), brush_.Get());

        D2D1_RECT_F h_size = D2D1::RectF(col_size_l, top, col_time_l - 8.0f, top + kTableHeaderHeight);
        hit_rects_.push_back({h_size, kColSortSize, 0});
        brush_->SetColor((sort_mode_ == SortMode::SizeDesc || hovered_btn_ == kColSortSize) ? theme_.accent : theme_.muted);
        const wchar_t* sz_hdr = sort_mode_ == SortMode::SizeDesc ? L"大小  ↓" : L"大小";
        rt_->DrawTextW(sz_hdr, static_cast<UINT32>(std::wcslen(sz_hdr)), fmt_small_.Get(), h_size, brush_.Get());

        D2D1_RECT_F h_time = D2D1::RectF(col_time_l, top, col_time_r, top + kTableHeaderHeight);
        hit_rects_.push_back({h_time, kColSortTime, 0});
        brush_->SetColor((sort_mode_ == SortMode::TimeDesc || hovered_btn_ == kColSortTime) ? theme_.accent : theme_.muted);
        const wchar_t* tm_hdr = sort_mode_ == SortMode::TimeDesc ? L"修改时间  ↓" : L"修改时间";
        rt_->DrawTextW(tm_hdr, static_cast<UINT32>(std::wcslen(tm_hdr)), fmt_small_.Get(), h_time, brush_.Get());
    }
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, top + kTableHeaderHeight), D2D1::Point2F(table_w, top + kTableHeaderHeight), brush_.Get(), 1.0f);

    float list_top = top + kTableHeaderHeight;
    float list_h = std::max(1.0f, bottom - list_top);
    last_table_top_ = list_top;
    last_table_bottom_ = bottom;

    if (n == 0) {
        brush_->SetColor(theme_.muted);
        const wchar_t* msg = browse_loading_ ? L"正在从索引加载资产列表..."
                           : browse_active_  ? L"该分类下暂无资产记录"
                                             : L"未找到匹配资产，尝试切换透镜、缩短关键词或使用拼音首字母检索";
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
        const auto& row = display_rows_[i];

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
    if (!drawer_open_ || selected_row_ < 0 || selected_row_ >= static_cast<int>(display_rows_.size())) return;
    const auto& row = display_rows_[static_cast<size_t>(selected_row_)];

    float left = w - kDrawerWidth;
    brush_->SetColor(theme_.surface_subtle);
    rt_->FillRectangle(D2D1::RectF(left, top, w, bottom), brush_.Get());
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(left, top), D2D1::Point2F(left, bottom), brush_.Get(), 1.0f);

    D2D1_RECT_F close_r = D2D1::RectF(w - 36.0f, top + 12.0f, w - 12.0f, top + 36.0f);
    hit_rects_.push_back({close_r, kBtnDrawerClose, 0});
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

    if (row.kind == GS_ASSET_GIS_DATASET && row.dataset_id != UINT32_MAX && core_) {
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

        // Match explanation card (strictly from Core C ABI gs_asset_results_get_explain)
    if (!browse_active_ && !current_query_.empty() && y + 64.0f < bottom - 56.0f) {
        D2D1_RECT_F er = D2D1::RectF(left + 14.0f, y, w - 14.0f, std::min(bottom - 58.0f, y + 86.0f));
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get(), 1.0f);

        std::wstring hdr = std::wstring(L"命中依据 · ") + match_field_label(row.match_field);
        if (row.match_score > 0) hdr += L" (得分 " + std::to_wstring(row.match_score) + L")";
        brush_->SetColor(theme_.accent);
        rt_->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), fmt_small_.Get(),
            D2D1::RectF(er.left + 10.0f, er.top + 8.0f, er.right - 10.0f, er.top + 26.0f), brush_.Get());

        std::wstring exp = row.explain_text.empty() ? L"精确/前缀匹配" : row.explain_text;
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(exp.c_str(), static_cast<UINT32>(exp.size()), fmt_small_wrap_.Get(),
            D2D1::RectF(er.left + 10.0f, er.top + 28.0f, er.right - 10.0f, er.bottom - 8.0f), brush_.Get());
    }

    float btn_y = bottom - 50.0f;
    D2D1_RECT_F open_r = D2D1::RectF(left + 18.0f, btn_y, left + 140.0f, btn_y + 34.0f);
    D2D1_RECT_F copy_r = D2D1::RectF(left + 150.0f, btn_y, w - 18.0f, btn_y + 34.0f);
    hit_rects_.push_back({open_r, kBtnDrawerOpen, 0});
    hit_rects_.push_back({copy_r, kBtnDrawerCopy, 0});
    draw_accent_button(open_r, row.kind == GS_ASSET_GIS_DATASET ? L"定位文件" : L"打开", hovered_btn_ == kBtnDrawerOpen, fmt_center_.Get());
    draw_rounded_button(copy_r, L"复制路径", false, hovered_btn_ == kBtnDrawerCopy, fmt_center_.Get());
}

void MainWindow::draw_settings_view(float w, float top, float bottom) {
    // Left navigation rail (196 DIP)
    const float nav_w = 196.0f;
    brush_->SetColor(theme_.surface_subtle);
    rt_->FillRectangle(D2D1::RectF(0.0f, kHeaderH, nav_w, bottom), brush_.Get());
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, kHeaderH), D2D1::Point2F(w, kHeaderH), brush_.Get(), 1.0f);
    rt_->DrawLine(D2D1::Point2F(nav_w, kHeaderH), D2D1::Point2F(nav_w, bottom), brush_.Get(), 1.0f);

    const wchar_t* tabs[] = {L"索引源管理", L"索引维护", L"搜索与筛选", L"常规与外观", L"诊断信息"};
    float ny = kHeaderH + 18.0f;
    for (int i = 0; i < 5; ++i) {
        D2D1_RECT_F tr = D2D1::RectF(12.0f, ny, nav_w - 12.0f, ny + 38.0f);
        hit_rects_.push_back({tr, kNavBase + i, 0});
        bool active = (static_cast<int>(settings_tab_) == i);
        bool hov = (hovered_btn_ == kNavBase + i);
        if (active) {
            brush_->SetColor(theme_.accent_soft);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
            brush_->SetColor(theme_.accent);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 2.0f, tr.top + 9.0f, tr.left + 5.5f, tr.bottom - 9.0f), 2.0f, 2.0f), brush_.Get());
            brush_->SetColor(theme_.accent);
        } else {
            if (hov) {
                brush_->SetColor(theme_.hover);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush_.Get());
            }
            brush_->SetColor(theme_.text);
        }
        rt_->DrawTextW(tabs[i], static_cast<UINT32>(std::wcslen(tabs[i])), active ? fmt_body_bold_.Get() : fmt_body_.Get(),
            D2D1::RectF(tr.left + 16.0f, tr.top, tr.right - 10.0f, tr.bottom), brush_.Get());
        ny += 44.0f;
    }

    // Right content area (progress banner aligns pixel-perfectly with settings cards)
    float rx = nav_w + 28.0f;
    float rw = std::min(w - nav_w - 56.0f, 760.0f);
    float content_top = draw_progress_banner(rx, rw, kHeaderH);
    float ry = std::max(content_top + 10.0f, kHeaderH + 20.0f);
    if (core_) {
        auto ts = core_->get_task_state();
        if (ts.is_busy || ts.has_toast) ry = content_top + 8.0f;
    }

    rt_->PushAxisAlignedClip(D2D1::RectF(nav_w, ry, w, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    switch (settings_tab_) {
        case kTabSources:     draw_settings_sources(rx, ry, rw, bottom); break;
        case kTabMaintenance: draw_settings_maintenance(rx, ry, rw, bottom); break;
        case kTabSearch:      draw_settings_search(rx, ry, rw, bottom); break;
        case kTabGeneral:     draw_settings_general(rx, ry, rw, bottom); break;
        case kTabDiagnostics: draw_settings_diagnostics(rx, ry, rw, bottom); break;
    }
    rt_->PopAxisAlignedClip();
}

void MainWindow::draw_settings_sources(float x, float y, float w, float bottom) {
    auto srcs = core_ ? core_->get_sources() : std::vector<SourceEntryUi>{};

    brush_->SetColor(theme_.text);
    const wchar_t* t = L"数据源管理";
    rt_->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), fmt_title_.Get(), D2D1::RectF(x, y, x + 200.0f, y + 30.0f), brush_.Get());

    D2D1_RECT_F upd_r  = D2D1::RectF(x + w - 84.0f, y, x + w, y + 32.0f);
    D2D1_RECT_F file_r = D2D1::RectF(upd_r.left - 96.0f, y, upd_r.left - 8.0f, y + 32.0f);
    D2D1_RECT_F dir_r  = D2D1::RectF(file_r.left - 114.0f, y, file_r.left - 8.0f, y + 32.0f);
    hit_rects_.push_back({dir_r,  kBtnSrcAddFolder, 0});
    hit_rects_.push_back({file_r, kBtnSrcAddFile,   0});
    hit_rects_.push_back({upd_r,  kBtnSrcUpdateAll, 0});
    draw_accent_button(dir_r, L"+ 添加文件夹", hovered_btn_ == kBtnSrcAddFolder, fmt_center_.Get());
    draw_rounded_button(file_r, L"+ 添加文件", false, hovered_btn_ == kBtnSrcAddFile, fmt_center_.Get());
    draw_rounded_button(upd_r, L"全部更新", false, hovered_btn_ == kBtnSrcUpdateAll, fmt_center_.Get());

    brush_->SetColor(theme_.muted);
    std::wstring sub = L"已配置 " + std::to_wstring(srcs.size()) + L" 个索引源 · 支持直接将文件夹、.gdb、.shp 或 .mdb 拖入本窗口";
    rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), fmt_small_.Get(), D2D1::RectF(x, y + 32.0f, x + w, y + 52.0f), brush_.Get());

    float list_top = y + 66.0f;
    float view_h = std::max(1.0f, bottom - list_top - 12.0f);
    if (srcs.empty()) {
        D2D1_RECT_F er = D2D1::RectF(x, list_top, x + w, list_top + 120.0f);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(theme_.muted);
        const wchar_t* em = L"暂未添加任何数据源，点击右上角「+ 添加文件夹」或拖入目录开始索引";
        rt_->DrawTextW(em, static_cast<UINT32>(std::wcslen(em)), fmt_center_.Get(), er, brush_.Get());
        settings_max_scroll_y_ = 0.0f;
        return;
    }

    float total_h = static_cast<float>(srcs.size()) * 78.0f;
    settings_max_scroll_y_ = std::max(0.0f, total_h - view_h);
    settings_scroll_y_ = std::clamp(settings_scroll_y_, 0.0f, settings_max_scroll_y_);

    rt_->PushAxisAlignedClip(D2D1::RectF(x - 2.0f, list_top, x + w + 2.0f, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    float cy = list_top - settings_scroll_y_;
    for (size_t i = 0; i < srcs.size(); ++i) {
        const auto& s = srcs[i];
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 68.0f);
        if (cr.bottom >= list_top && cr.top <= bottom) {
            brush_->SetColor(theme_.card);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
            brush_->SetColor(theme_.card_border);
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);

            // Status dot
            D2D1_COLOR_F dot = s.is_busy ? theme_.accent
                             : s.is_online ? ThemeTokens::rgba(0x16A34A, 1.0f)
                                           : ThemeTokens::rgba(0xD97706, 1.0f);
            brush_->SetColor(dot);
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cr.left + 20.0f, cr.top + 34.0f), 4.5f, 4.5f), brush_.Get());

            brush_->SetColor(theme_.text);
            rt_->DrawTextW(s.display_name.c_str(), static_cast<UINT32>(s.display_name.size()), fmt_body_bold_.Get(),
                D2D1::RectF(cr.left + 36.0f, cr.top + 12.0f, cr.right - 156.0f, cr.top + 34.0f), brush_.Get());

            std::wstring status_label = s.is_busy ? L"索引中" : (s.is_online ? L"在线" : L"离线/不可访问");
            std::wstring detail = status_label + L"  ·  " + s.path;
            brush_->SetColor(theme_.muted);
            rt_->DrawTextW(detail.c_str(), static_cast<UINT32>(detail.size()), fmt_small_.Get(),
                D2D1::RectF(cr.left + 36.0f, cr.top + 34.0f, cr.right - 156.0f, cr.top + 56.0f), brush_.Get());

            D2D1_RECT_F open_r = D2D1::RectF(cr.right - 140.0f, cr.top + 19.0f, cr.right - 78.0f, cr.top + 49.0f);
            D2D1_RECT_F rm_r   = D2D1::RectF(cr.right - 70.0f,  cr.top + 19.0f, cr.right - 14.0f, cr.top + 49.0f);
            if (open_r.top >= list_top && open_r.bottom <= bottom) {
                hit_rects_.push_back({open_r, kBtnSrcOpenBase,   static_cast<int>(i)});
                hit_rects_.push_back({rm_r,   kBtnSrcRemoveBase, static_cast<int>(i)});
            }
            draw_rounded_button(open_r, L"定位", false, hovered_btn_ == kBtnSrcOpenBase && hovered_payload_ == static_cast<int>(i), fmt_center_.Get());
            draw_rounded_button(rm_r,   L"移除", false, hovered_btn_ == kBtnSrcRemoveBase && hovered_payload_ == static_cast<int>(i), fmt_center_.Get());
        }
        cy += 78.0f;
    }
    rt_->PopAxisAlignedClip();
}

void MainWindow::draw_settings_maintenance(float x, float y, float w, float /*bottom*/) {
    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    brush_->SetColor(theme_.text);
    const wchar_t* t = L"索引维护与修复";
    rt_->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), fmt_title_.Get(), D2D1::RectF(x, y, x + w, y + 30.0f), brush_.Get());

    float cy = y + 48.0f;
    struct MaintCard { int id; const wchar_t* title; const wchar_t* desc; const wchar_t* btn; };
    MaintCard cards[] = {
        {kBtnMaintUpdate,  L"增量更新索引",   L"扫描所有已配置数据源的变更并同步至索引",       L"立即更新"},
        {kBtnMaintCompact, L"压缩优化索引",   L"清理废弃段与碎片，降低磁盘占用与加载耗时",     L"开始压缩"},
        {kBtnMaintVerify,  L"完整性校验",     L"核对双 Superblock、Manifest 及 CRC32c 校验链", L"执行校验"},
        {kBtnMaintRepair,  L"离线修复索引",   L"遇到异常断电或损坏时重建可用索引副本",         L"尝试修复"}
    };
    for (const auto& c : cards) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 68.0f);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(c.title, static_cast<UINT32>(std::wcslen(c.title)), fmt_body_bold_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 12.0f, cr.right - 120.0f, cr.top + 34.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(c.desc, static_cast<UINT32>(std::wcslen(c.desc)), fmt_small_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 34.0f, cr.right - 120.0f, cr.top + 56.0f), brush_.Get());
        D2D1_RECT_F br = D2D1::RectF(cr.right - 104.0f, cr.top + 18.0f, cr.right - 16.0f, cr.top + 50.0f);
        hit_rects_.push_back({br, c.id, 0});
        draw_rounded_button(br, c.btn, false, hovered_btn_ == c.id, fmt_center_.Get());
        cy += 78.0f;
    }

    D2D1_RECT_F pr = D2D1::RectF(x, cy + 6.0f, x + w, cy + 74.0f);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(pr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(pr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
    brush_->SetColor(theme_.muted);
    rt_->DrawTextW(L"索引存储路径", 6, fmt_small_.Get(), D2D1::RectF(pr.left + 18.0f, pr.top + 12.0f, pr.right - 120.0f, pr.top + 30.0f), brush_.Get());
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(st.index_path.c_str(), static_cast<UINT32>(st.index_path.size()), fmt_body_.Get(), D2D1::RectF(pr.left + 18.0f, pr.top + 32.0f, pr.right - 120.0f, pr.top + 54.0f), brush_.Get());
    D2D1_RECT_F od = D2D1::RectF(pr.right - 104.0f, pr.top + 18.0f, pr.right - 16.0f, pr.top + 50.0f);
    hit_rects_.push_back({od, kBtnMaintOpenDir, 0});
    draw_rounded_button(od, L"打开目录", false, hovered_btn_ == kBtnMaintOpenDir, fmt_center_.Get());
}

void MainWindow::draw_settings_search(float x, float y, float w, float /*bottom*/) {
    brush_->SetColor(theme_.text);
    const wchar_t* t = L"搜索与智能能力";
    rt_->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), fmt_title_.Get(), D2D1::RectF(x, y, x + w, y + 30.0f), brush_.Get());

    float cy = y + 48.0f;
    struct ToggleRow { int id; const wchar_t* title; const wchar_t* desc; bool on; };
    ToggleRow rows[] = {
        {kToggleSmart,    L"智能搜索总开关",         L"开启词典扩展、中文拼音及模糊纠错增强能力",       settings_.smart_search},
        {kToggleDict,     L"领域词典同义词扩展",     L"自动关联国土/测绘标准简称与别名（如 图斑 ↔ DLTB）", settings_.dict_expansion},
        {kTogglePinyin,   L"中文拼音检索",           L"支持全拼与拼音首字母定位中文图层和文件",         settings_.pinyin_search},
        {kToggleFuzzy,    L"拼写容错与模糊恢复",     L"命中过少时启用带硬预算的编辑距离纠错",           settings_.fuzzy_recovery},
        {kToggleSidecars, L"显示 Shapefile 伴随文件", L"在搜索结果中展示 .dbf / .shx / .prj 等内部文件",  settings_.show_internal_components}
    };
    for (const auto& r : rows) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 58.0f);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(r.title, static_cast<UINT32>(std::wcslen(r.title)), fmt_body_bold_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 8.0f, cr.right - 80.0f, cr.top + 28.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(r.desc, static_cast<UINT32>(std::wcslen(r.desc)), fmt_small_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 29.0f, cr.right - 80.0f, cr.top + 49.0f), brush_.Get());

        D2D1_RECT_F sw = D2D1::RectF(cr.right - 62.0f, cr.top + 18.0f, cr.right - 18.0f, cr.top + 40.0f);
        hit_rects_.push_back({cr, r.id, 0});
        draw_toggle_switch(sw, r.on);
        cy += 66.0f;
    }

    // Result limit selector
    D2D1_RECT_F lr = D2D1::RectF(x, cy + 4.0f, x + w, cy + 62.0f);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(lr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(lr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(L"单次返回上限", 6, fmt_body_bold_.Get(), D2D1::RectF(lr.left + 18.0f, lr.top, lr.left + 180.0f, lr.bottom), brush_.Get());
    int limits[] = {100, 250, 500, 1000};
    float bx = lr.right - 18.0f - (4 * 66.0f + 3 * 8.0f);
    for (int lim : limits) {
        D2D1_RECT_F br = D2D1::RectF(bx, lr.top + 14.0f, bx + 66.0f, lr.top + 44.0f);
        hit_rects_.push_back({br, kLimitOption, lim});
        wchar_t lbl[16]{};
        std::swprintf(lbl, 16, L"%d", lim);
        draw_rounded_button(br, lbl, settings_.result_limit == static_cast<uint32_t>(lim),
            hovered_btn_ == kLimitOption && hovered_payload_ == lim, fmt_center_.Get());
        bx += 74.0f;
    }
}

void MainWindow::draw_settings_general(float x, float y, float w, float /*bottom*/) {
    brush_->SetColor(theme_.text);
    const wchar_t* t = L"常规与外观";
    rt_->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), fmt_title_.Get(), D2D1::RectF(x, y, x + w, y + 30.0f), brush_.Get());

    float cy = y + 48.0f;
    // Theme selector
    D2D1_RECT_F tr = D2D1::RectF(x, cy, x + w, cy + 62.0f);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(L"界面主题", 4, fmt_body_bold_.Get(), D2D1::RectF(tr.left + 18.0f, tr.top, tr.left + 180.0f, tr.bottom), brush_.Get());
    struct ThemeOpt { ThemeMode mode; const wchar_t* label; };
    ThemeOpt topts[] = {{ThemeMode::System, L"跟随系统"}, {ThemeMode::Light, L"浅色"}, {ThemeMode::Dark, L"深色"}};
    float tx = tr.right - 18.0f - (3 * 76.0f + 2 * 8.0f);
    for (const auto& o : topts) {
        D2D1_RECT_F br = D2D1::RectF(tx, tr.top + 16.0f, tx + 76.0f, tr.top + 46.0f);
        hit_rects_.push_back({br, kThemeOpt, static_cast<int>(o.mode)});
        draw_rounded_button(br, o.label, settings_.theme_mode == o.mode,
            hovered_btn_ == kThemeOpt && hovered_payload_ == static_cast<int>(o.mode), fmt_center_.Get());
        tx += 84.0f;
    }
    cy += 72.0f;

    // Close to tray + Autostart toggles
    struct GenToggle { int id; const wchar_t* title; const wchar_t* desc; bool on; };
    GenToggle gts[] = {
        {kToggleTray,      L"关闭时最小化到系统托盘", L"后台保持实时监听并支持快捷键秒唤起", settings_.close_to_tray},
        {kToggleAutostart, L"开机自动启动",           L"随 Windows 登录静默就绪",             settings_.startup_with_windows}
    };
    for (const auto& g : gts) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 58.0f);
        brush_->SetColor(theme_.card);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
        brush_->SetColor(theme_.card_border);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
        brush_->SetColor(theme_.text);
        rt_->DrawTextW(g.title, static_cast<UINT32>(std::wcslen(g.title)), fmt_body_bold_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 8.0f, cr.right - 80.0f, cr.top + 28.0f), brush_.Get());
        brush_->SetColor(theme_.muted);
        rt_->DrawTextW(g.desc, static_cast<UINT32>(std::wcslen(g.desc)), fmt_small_.Get(), D2D1::RectF(cr.left + 18.0f, cr.top + 29.0f, cr.right - 80.0f, cr.top + 49.0f), brush_.Get());
        hit_rects_.push_back({cr, g.id, 0});
        draw_toggle_switch(D2D1::RectF(cr.right - 62.0f, cr.top + 18.0f, cr.right - 18.0f, cr.top + 40.0f), g.on);
        cy += 68.0f;
    }

    // Hotkey selector
    D2D1_RECT_F hr = D2D1::RectF(x, cy, x + w, cy + 62.0f);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(L"全局快速搜索快捷键", 9, fmt_body_bold_.Get(), D2D1::RectF(hr.left + 18.0f, hr.top, hr.left + 200.0f, hr.bottom), brush_.Get());
    struct HkOpt { HotkeyMode mode; const wchar_t* label; };
    HkOpt hopts[] = {{HotkeyMode::CtrlShiftF, L"Ctrl+Shift+F"}, {HotkeyMode::AltSpace, L"Alt+Space"}};
    float hx = hr.right - 18.0f - (2 * 104.0f + 8.0f);
    for (const auto& o : hopts) {
        D2D1_RECT_F br = D2D1::RectF(hx, hr.top + 16.0f, hx + 104.0f, hr.top + 46.0f);
        hit_rects_.push_back({br, kHotkeyOpt, static_cast<int>(o.mode)});
        draw_rounded_button(br, o.label, settings_.hotkey_mode == o.mode,
            hovered_btn_ == kHotkeyOpt && hovered_payload_ == static_cast<int>(o.mode), fmt_center_.Get());
        hx += 112.0f;
    }
}

void MainWindow::draw_settings_diagnostics(float x, float y, float w, float bottom) {
    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    brush_->SetColor(theme_.text);
    const wchar_t* t = L"诊断信息";
    rt_->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), fmt_title_.Get(), D2D1::RectF(x, y, x + 200.0f, y + 30.0f), brush_.Get());

    D2D1_RECT_F cp_r = D2D1::RectF(x + w - 104.0f, y, x + w, y + 32.0f);
    D2D1_RECT_F rf_r = D2D1::RectF(cp_r.left - 80.0f, y, cp_r.left - 8.0f, y + 32.0f);
    hit_rects_.push_back({rf_r, kBtnDiagRefresh, 0});
    hit_rects_.push_back({cp_r, kBtnDiagCopy, 0});
    draw_rounded_button(rf_r, L"刷新", false, hovered_btn_ == kBtnDiagRefresh, fmt_center_.Get());
    draw_accent_button(cp_r, L"复制报告", hovered_btn_ == kBtnDiagCopy, fmt_center_.Get());

    float box_h = std::max(180.0f, std::min(300.0f, bottom - (y + 52.0f) - 24.0f));
    D2D1_RECT_F dr = D2D1::RectF(x, y + 48.0f, x + w, y + 48.0f + box_h);
    brush_->SetColor(theme_.card);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(dr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get());
    brush_->SetColor(theme_.card_border);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(dr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush_.Get(), 1.0f);

    std::wstring report = st.diagnostics_text.empty() ? L"正在收集诊断信息..." : st.diagnostics_text;
    brush_->SetColor(theme_.text);
    rt_->DrawTextW(report.c_str(), static_cast<UINT32>(report.size()), fmt_mono_.Get(),
        D2D1::RectF(dr.left + 18.0f, dr.top + 16.0f, dr.right - 18.0f, dr.bottom - 16.0f), brush_.Get());
}

void MainWindow::draw_status_bar(float w, float h) {
    float top = h - kStatusBarHeight;
    brush_->SetColor(theme_.surface_subtle);
    rt_->FillRectangle(D2D1::RectF(0.0f, top, w, h), brush_.Get());
    brush_->SetColor(theme_.line);
    rt_->DrawLine(D2D1::Point2F(0.0f, top), D2D1::Point2F(w, top), brush_.Get(), 1.0f);

    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    std::wstring left;
    if (page_mode_ == PageMode::Search && browse_active_) {
        wchar_t buf[128]{};
        std::swprintf(buf, 128, L"分类浏览：%s · 当前显示 %zu 项（双击定位）", browse_title_.c_str(), display_rows_.size());
        left = buf;
    } else if (page_mode_ == PageMode::Search && !current_query_.empty()) {
        auto snap = core_ ? core_->get_results() : nullptr;
        if (snap) {
            wchar_t buf[192]{};
            std::swprintf(buf, 192, L"共 %s 项匹配（当前透镜显示 %zu 项 · 强匹配 %u） · 耗时 %.2f ms%s",
                format_count(snap->total_matched).c_str(), display_rows_.size(), snap->strong_count, snap->elapsed_ms,
                snap->was_fuzzy ? L" · 已启用模糊纠错" : L"");
            left = buf;
        }
    } else {
        left = st.status_text;
    }

    const float right_w = 270.0f;
    brush_->SetColor(theme_.muted);
    rt_->DrawTextW(left.c_str(), static_cast<UINT32>(left.size()), fmt_small_.Get(),
        D2D1::RectF(kPadX, top, std::max(kPadX + 100.0f, w - right_w - kPadX), h), brush_.Get());

    wchar_t right_buf[128]{};
    std::swprintf(right_buf, 128, L"SDK 0.8.1  ·  %u 源 / %s 数据集 / %s 文件",
        st.source_count,
        format_count(st.num_datasets).c_str(),
        format_count(st.num_files).c_str());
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
    float content_bottom = sz.height - kStatusBarHeight;

    if (page_mode_ == PageMode::Settings) {
        draw_settings_view(sz.width, kHeaderH, content_bottom);
    } else {
        float chips_bottom = draw_chips(sz.width);
        float content_top = draw_progress_banner(kPadX, std::max(100.0f, sz.width - kPadX * 2.0f), chips_bottom);
        if (current_query_.empty() && !browse_active_) {
            draw_dashboard(sz.width, content_top, content_bottom);
        } else {
            float table_w = (drawer_open_ && selected_row_ >= 0 && sz.width > 740.0f) ? (sz.width - kDrawerWidth) : sz.width;
            if (browse_active_) {
                content_top = draw_browse_bar(table_w, content_top);
            } else {
                content_top = draw_suggestion_bar(table_w, content_top);
            }
            draw_results_table(table_w, content_top, content_bottom);
            if (table_w < sz.width) {
                draw_details_drawer(sz.width, content_top, content_bottom);
            }
        }
    }
    draw_status_bar(sz.width, sz.height);

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        discard_device_resources();
    }
}

} // namespace gsnative
