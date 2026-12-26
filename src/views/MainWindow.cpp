#include "MainWindow.h"

#include "../app/Formatters.h"
#include "../resource.h"

#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>

namespace gsnative {

namespace {

constexpr int kHotkeyQuickHud = 9001;
constexpr UINT_PTR kTimerIndeterminateAnim = 4001;
constexpr UINT_PTR kTimerElapsedClock      = 4002;
constexpr UINT_PTR kTimerToastDismiss      = 4003;
constexpr UINT_PTR kTimerMicroToast        = 4004;
constexpr UINT_PTR kTimerWatchPoll         = 4005;
constexpr UINT_PTR kTimerHistoryDwell      = 4006;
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

} // namespace

MainWindow::MainWindow() = default;

MainWindow::~MainWindow() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerIndeterminateAnim);
        KillTimer(hwnd_, kTimerElapsedClock);
        KillTimer(hwnd_, kTimerToastDismiss);
        KillTimer(hwnd_, kTimerMicroToast);
        KillTimer(hwnd_, kTimerWatchPoll);
        KillTimer(hwnd_, kTimerHistoryDwell);
        UnregisterHotKey(hwnd_, kHotkeyQuickHud);
    }
    remove_tray_icon();
    if (core_) core_->stop();
    if (edit_font_) DeleteObject(edit_font_);
    if (edit_bg_brush_) DeleteObject(edit_bg_brush_);
    if (big_icon_) DestroyIcon(big_icon_);
    if (sm_icon_) DestroyIcon(sm_icon_);
    if (tray_icon_) DestroyIcon(tray_icon_);
}

bool MainWindow::create(HINSTANCE hinstance, int ncmdshow, const std::wstring& initial_index_path) {
    hinstance_ = hinstance;
    wm_taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");

    settings_.load();
    state_.active_chip = settings_.default_chip;
    apply_theme_from_settings();

    big_icon_ = static_cast<HICON>(LoadImageW(hinstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    sm_icon_  = static_cast<HICON>(LoadImageW(hinstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &MainWindow::wnd_proc;
    wc.hInstance = hinstance;
    wc.hIcon = big_icon_ ? big_icon_ : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = sm_icon_ ? sm_icon_ : wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);

    if (!d2d_.create_device_independent()) return false;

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

    if (settings_.win_w > 0 && settings_.win_h > 0 && settings_.win_x != CW_USEDEFAULT && settings_.win_y != CW_USEDEFAULT) {
        RECT saved{settings_.win_x, settings_.win_y, settings_.win_x + settings_.win_w, settings_.win_y + settings_.win_h};
        HMONITOR smon = MonitorFromRect(&saved, MONITOR_DEFAULTTONEAREST);
        MONITORINFO smi{sizeof(smi)};
        if (GetMonitorInfoW(smon, &smi)) {
            int sw = smi.rcWork.right - smi.rcWork.left;
            int sh = smi.rcWork.bottom - smi.rcWork.top;
            win_w = std::clamp(settings_.win_w, static_cast<int>(kMinWidthDip), sw);
            win_h = std::clamp(settings_.win_h, static_cast<int>(kMinHeightDip), sh);
            win_x = std::clamp(settings_.win_x, static_cast<int>(smi.rcWork.left), static_cast<int>(smi.rcWork.right - win_w));
            win_y = std::clamp(settings_.win_y, static_cast<int>(smi.rcWork.top), static_cast<int>(smi.rcWork.bottom - win_h));
        }
    }

    hwnd_ = CreateWindowExW(
        0,
        kWndClass,
        L"Geo Search",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        win_x, win_y, win_w, win_h,
        nullptr, nullptr, hinstance, this);
    if (!hwnd_) return false;

    if (big_icon_) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big_icon_));
    if (sm_icon_)  SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(sm_icon_));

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
        reinterpret_cast<LPARAM>(L"搜索图层、属性表、拼音或文件..."));
    SetWindowSubclass(search_edit_, &MainWindow::search_edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));

    apply_dwm_theme();
    layout_child_controls();

    core_ = std::make_unique<CoreHost>(hwnd_);
    core_->start(initial_index_path);

    quick_hud_.create(
        hinstance_, core_.get(), &settings_,
        d2d_.d2d_factory(), d2d_.dwrite_factory(),
        d2d_.ui_font_family(), theme_,
        [this](const std::wstring& q) {
            show_main_window();
            set_page_mode(PageMode::Search);
            SetWindowTextW(search_edit_, q.c_str());
            SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(q.size()), static_cast<LPARAM>(q.size()));
        });

    reregister_hotkey();
    setup_tray_icon();

    // Coalesced background dashboard refresh while live USN watcher is active
    SetTimer(hwnd_, kTimerWatchPoll, 10000, nullptr);

    int show_cmd = settings_.win_maximized && ncmdshow == SW_SHOWNORMAL ? SW_SHOWMAXIMIZED : ncmdshow;
    ShowWindow(hwnd_, show_cmd);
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

void MainWindow::apply_dwm_theme() {
    // Keep want_mica=false: native Win32 GDI EDIT writes alpha=0 pixels, which DWM
    // treats as transparent over DwmExtendFrameIntoClientArea(-1) Mica glass.
    mica_active_ = D2DContext::apply_window_backdrop(hwnd_, theme_.is_dark, false, theme_.caption_colorref());

    if (edit_bg_brush_) DeleteObject(edit_bg_brush_);
    edit_bg_brush_ = CreateSolidBrush(theme_.edit_bg_colorref());

    if (d2d_.rt()) {
        d2d_.rt()->SetTextAntialiasMode(mica_active_ ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    }
    if (search_edit_) InvalidateRect(search_edit_, nullptr, TRUE);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::reregister_hotkey() {
    if (!hwnd_) return;
    UnregisterHotKey(hwnd_, kHotkeyQuickHud);
    BOOL ok = FALSE;
    if (settings_.hotkey_mode == HotkeyMode::AltSpace) {
        ok = RegisterHotKey(hwnd_, kHotkeyQuickHud, MOD_ALT | MOD_NOREPEAT, VK_SPACE);
    } else {
        ok = RegisterHotKey(hwnd_, kHotkeyQuickHud, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'F');
    }
    state_.hotkey_conflict = (ok == FALSE);
}

void MainWindow::save_window_geometry() {
    if (!hwnd_) return;
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (GetWindowPlacement(hwnd_, &wp)) {
        settings_.win_maximized = (wp.showCmd == SW_SHOWMAXIMIZED);
        settings_.win_x = wp.rcNormalPosition.left;
        settings_.win_y = wp.rcNormalPosition.top;
        settings_.win_w = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
        settings_.win_h = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        settings_.save();
    }
}

void MainWindow::sync_progress_timers() {
    if (!hwnd_ || !core_) return;
    auto ts = core_->get_task_state();
    const bool need_indeterminate = ts.is_busy && ts.items_total == 0;
    const bool need_clock = ts.is_busy && ts.items_total > 0;
    const bool need_toast = !ts.is_busy && ts.has_toast && !ts.toast_is_error;

    if (need_indeterminate && !anim_timer_active_) {
        SetTimer(hwnd_, kTimerIndeterminateAnim, 33, nullptr);
        anim_timer_active_ = true;
    } else if (!need_indeterminate && anim_timer_active_) {
        KillTimer(hwnd_, kTimerIndeterminateAnim);
        anim_timer_active_ = false;
    }

    if (need_clock && !clock_timer_active_) {
        SetTimer(hwnd_, kTimerElapsedClock, 250, nullptr);
        clock_timer_active_ = true;
    } else if (!need_clock && clock_timer_active_) {
        KillTimer(hwnd_, kTimerElapsedClock);
        clock_timer_active_ = false;
    }

    if (need_toast && !toast_timer_active_) {
        uint64_t elapsed = GetTickCount64() >= ts.toast_tick_ms ? (GetTickCount64() - ts.toast_tick_ms) : 0;
        UINT remain = (elapsed < 4500) ? static_cast<UINT>(4500 - elapsed) : 100u;
        SetTimer(hwnd_, kTimerToastDismiss, remain, nullptr);
        toast_timer_active_ = true;
    } else if (!need_toast && toast_timer_active_) {
        KillTimer(hwnd_, kTimerToastDismiss);
        toast_timer_active_ = false;
    }
}

void MainWindow::show_micro_toast(const std::wstring& msg) {
    state_.micro_toast.text = msg;
    state_.micro_toast.expire_tick_ms = GetTickCount64() + 2000;
    SetTimer(hwnd_, kTimerMicroToast, 2100, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::request_or_confirm(int btn_id, int payload, const std::function<void()>& action) {
    if (state_.pending_confirm.matches(btn_id, payload)) {
        state_.pending_confirm.clear();
        action();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    state_.pending_confirm = PendingConfirm{btn_id, payload, GetTickCount64() + 3000};
    SetTimer(hwnd_, kTimerMicroToast, 3100, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::set_page_mode(PageMode mode) {
    if (state_.page_mode == mode) return;
    if (mode == PageMode::Settings) hide_history_popup();
    state_.page_mode = mode;
    state_.settings_scroll.scroll_y = 0.0f;
    state_.hovered_btn = -1;
    state_.hovered_payload = -1;
    state_.pressed_btn = -1;
    state_.pending_confirm.clear();
    state_.tooltip.clear();
    if (search_edit_) {
        ShowWindow(search_edit_, mode == PageMode::Search ? SW_SHOW : SW_HIDE);
        if (mode == PageMode::Search) SetFocus(search_edit_);
    }
    if (mode == PageMode::Settings && core_) {
        core_->request_refresh_diagnostics();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::restore_search_focus() {
    if (hwnd_ && state_.page_mode == PageMode::Search && search_edit_ && IsWindowVisible(hwnd_)) {
        SetFocus(search_edit_);
    }
}

void MainWindow::setup_tray_icon() {
    if (tray_added_ || !hwnd_) return;
    if (!tray_icon_) {
        tray_icon_ = static_cast<HICON>(LoadImageW(hinstance_, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayUid;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY_ICON;
    nid.hIcon = tray_icon_ ? tray_icon_ : LoadIconW(nullptr, IDI_APPLICATION);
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
    if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    else ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    restore_search_focus();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::show_tray_menu() {
    POINT pt{};
    GetCursorPos(&pt);
    std::wstring hk = settings_.hotkey_mode == HotkeyMode::AltSpace ? L"Alt+Space" : L"Ctrl+Shift+F";
    std::vector<PopupMenuItem> items = {
        {1, L"显示主窗口",     L""},
        {2, L"快速搜索 HUD",   state_.hotkey_conflict ? L"冲突" : hk},
        {0, L"",              L"", true},
        {3, L"索引源与设置...", L"Ctrl+,"},
        {4, L"增量更新索引",   L"F5"},
        {6, L"关于 Geo Search", L""},
        {0, L"",              L"", true},
        {5, L"退出 Geo Search", L""}
    };
    popup_menu_.show(
        hinstance_, hwnd_, theme_,
        d2d_.d2d_factory(), d2d_.dwrite_factory(), d2d_.ui_font_family(),
        pt, std::move(items),
        [this](int id) {
            switch (id) {
                case 1: show_main_window(); break;
                case 2: quick_hud_.toggle(); break;
                case 3: show_main_window(); state_.settings_tab = kTabSources; set_page_mode(PageMode::Settings); break;
                case 4: if (core_) core_->request_update_index(); break;
                case 6: show_main_window(); state_.settings_tab = kTabAbout; set_page_mode(PageMode::Settings); break;
                case 5: exiting_ = true; PostMessageW(hwnd_, WM_APP_EXIT, 0, 0); break;
            }
        });
}

void MainWindow::show_sort_menu() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float w_dip = static_cast<float>(rc.right - rc.left) / dpi_scale_;
    POINT pt{static_cast<LONG>((w_dip - kPadX - 180.0f) * dpi_scale_), static_cast<LONG>((kHeaderH + 34.0f) * dpi_scale_)};
    ClientToScreen(hwnd_, &pt);
    auto mark = [&](SortMode m, const wchar_t* label) -> std::wstring {
        return std::wstring(state_.sort_mode == m ? L"✓  " : L"    ") + label;
    };
    std::vector<PopupMenuItem> items = {
        {1, mark(SortMode::Relevance, L"相关度优先（默认）"), L""},
        {2, mark(SortMode::NameAsc,   L"名称 (A→Z)"),         L""},
        {3, mark(SortMode::NameDesc,  L"名称 (Z→A)"),         L""},
        {4, mark(SortMode::SizeDesc,  L"大小 (从大到小)"),     L""},
        {5, mark(SortMode::SizeAsc,   L"大小 (从小到大)"),     L""},
        {6, mark(SortMode::TimeDesc,  L"修改时间 (最新优先)"), L""},
        {7, mark(SortMode::TimeAsc,   L"修改时间 (最早优先)"), L""}
    };
    popup_menu_.show(
        hinstance_, hwnd_, theme_,
        d2d_.d2d_factory(), d2d_.dwrite_factory(), d2d_.ui_font_family(),
        pt, std::move(items),
        [this](int id) {
            switch (id) {
                case 1: state_.sort_mode = SortMode::Relevance; break;
                case 2: state_.sort_mode = SortMode::NameAsc;   break;
                case 3: state_.sort_mode = SortMode::NameDesc;  break;
                case 4: state_.sort_mode = SortMode::SizeDesc;  break;
                case 5: state_.sort_mode = SortMode::SizeAsc;   break;
                case 6: state_.sort_mode = SortMode::TimeDesc;  break;
                case 7: state_.sort_mode = SortMode::TimeAsc;   break;
                default: return;
            }
            rebuild_view_indices();
            state_.table_scroll.scroll_y = 0.0f;
            state_.selected_row = -1;
            state_.drawer_open = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        },
        [this]() { restore_search_focus(); });
}

void MainWindow::show_history_popup() {
    if (!hwnd_ || state_.page_mode != PageMode::Search || settings_.recent_searches.empty()) return;
    RECT anchor{
        static_cast<LONG>(search_pill_rect_.left * dpi_scale_),
        static_cast<LONG>(search_pill_rect_.top * dpi_scale_),
        static_cast<LONG>(search_pill_rect_.right * dpi_scale_),
        static_cast<LONG>(search_pill_rect_.bottom * dpi_scale_)
    };
    ClientToScreen(hwnd_, reinterpret_cast<POINT*>(&anchor.left));
    ClientToScreen(hwnd_, reinterpret_cast<POINT*>(&anchor.right));
    history_popup_.show(
        hinstance_, hwnd_, theme_,
        d2d_.d2d_factory(), d2d_.dwrite_factory(), d2d_.ui_font_family(),
        anchor, settings_.recent_searches,
        [this](const std::wstring& q) {
            SetWindowTextW(search_edit_, q.c_str());
            SetFocus(search_edit_);
            SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(q.size()), static_cast<LPARAM>(q.size()));
        },
        [this](size_t idx) {
            if (settings_.remove_recent_search(idx)) {
                settings_.save();
                history_popup_.update_items(settings_.recent_searches);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        },
        [this]() {
            settings_.clear_recent_searches();
            settings_.save();
            hide_history_popup();
            show_micro_toast(L"已清空搜索历史");
        });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::hide_history_popup() {
    if (history_popup_.is_open()) {
        history_popup_.hide();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::record_current_query_history() {
    if (state_.browse_active || state_.current_query.size() < 2) return;
    size_t start = 0;
    size_t end = state_.current_query.size();
    auto is_ws = [](wchar_t c) noexcept {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'\u3000';
    };
    while (start < end && is_ws(state_.current_query[start])) ++start;
    while (end > start && is_ws(state_.current_query[end - 1])) --end;
    if (end - start < 2) return;
    std::wstring trimmed = state_.current_query.substr(start, end - start);
    if (!settings_.recent_searches.empty() && _wcsicmp(settings_.recent_searches[0].c_str(), trimmed.c_str()) == 0) {
        return; // Already MRU head; avoid unnecessary disk writes.
    }
    settings_.add_recent_search(trimmed);
    settings_.save();
}

void MainWindow::show_result_context_menu(POINT screen_pt) {
    const UiAssetRow* row_ptr = state_.get_view_row(state_.selected_row);
    if (!row_ptr) return;
    const auto row = *row_ptr;
    std::vector<PopupMenuItem> items = {
        {1, L"打开",                 L"Enter"},
        {2, L"在资源管理器中定位",    L"Ctrl+Enter"},
        {0, L"",                     L"", true},
        {3, L"复制完整路径",          L"Ctrl+C"},
        {4, L"复制名称",              L""}
    };
    popup_menu_.show(
        hinstance_, hwnd_, theme_,
        d2d_.d2d_factory(), d2d_.dwrite_factory(), d2d_.ui_font_family(),
        screen_pt, std::move(items),
        [this, row](int id) {
            switch (id) {
                case 1: open_selected_item(false); break;
                case 2: open_selected_item(true); break;
                case 3: copy_to_clipboard(row.full_path, L"已复制完整路径"); break;
                case 4: copy_to_clipboard(row.display_name, L"已复制名称"); break;
            }
        },
        [this]() { restore_search_focus(); });
}

void MainWindow::rebuild_view_indices() {
    state_.view_indices.clear();
    state_.active_suggested_query.clear();
    if (!core_) return;

    if (state_.browse_active) {
        state_.active_browse_snap = core_->get_browse_snapshot();
        if (state_.active_browse_snap) {
            state_.browse_title = state_.active_browse_snap->title;
            state_.browse_total_available = state_.active_browse_snap->total_available;
            const size_t n = state_.active_browse_snap->rows.size();
            state_.view_indices.reserve(n);
            for (size_t i = 0; i < n; ++i) {
                state_.view_indices.push_back(static_cast<uint32_t>(i));
            }
        }
    } else if (!state_.current_query.empty()) {
        state_.active_result_snap = core_->get_results();
        if (state_.active_result_snap) {
            const auto& snap = *state_.active_result_snap;
            if (!snap.suggested_query.empty() && _wcsicmp(snap.suggested_query.c_str(), state_.current_query.c_str()) != 0) {
                state_.active_suggested_query = snap.suggested_query;
            }
            const size_t n = snap.rows.size();
            state_.view_indices.reserve(n);
            for (size_t i = 0; i < n; ++i) {
                const auto& r = snap.rows[i];
                if (state_.active_chip == kChipDatasets && !row_matches_geom(r.kind, r.dataset_geometry, state_.geom_filter)) continue;
                if (state_.active_chip >= kChipGisFiles && state_.active_chip <= kChipOther) {
                    if (!row_matches_file_lens(r.file_class, state_.active_chip)) continue;
                }
                state_.view_indices.push_back(static_cast<uint32_t>(i));
            }
        }
    }

    const auto* rows = state_.active_rows();
    if (rows && state_.sort_mode != SortMode::Relevance) {
        std::stable_sort(state_.view_indices.begin(), state_.view_indices.end(),
            [&](uint32_t ia, uint32_t ib) {
                const auto& a = (*rows)[ia];
                const auto& b = (*rows)[ib];
                switch (state_.sort_mode) {
                    case SortMode::NameAsc:  return _wcsicmp(a.display_name.c_str(), b.display_name.c_str()) < 0;
                    case SortMode::NameDesc: return _wcsicmp(a.display_name.c_str(), b.display_name.c_str()) > 0;
                    case SortMode::SizeDesc: return a.file_size > b.file_size;
                    case SortMode::SizeAsc:  return a.file_size < b.file_size;
                    case SortMode::TimeDesc: return a.modified_time > b.modified_time;
                    case SortMode::TimeAsc:  return a.modified_time < b.modified_time;
                    default:                 return false;
                }
            });
    }
    ++state_.data_generation;
    d2d_.layout_cache().clear();
}

void MainWindow::submit_current_search() {
    if (!core_) return;
    uint32_t req_limit = (state_.active_chip >= kChipGisFiles)
        ? std::max<uint32_t>(settings_.result_limit, 1000u)
        : settings_.result_limit;
    core_->submit_search(state_.current_query, current_kind_mask(), req_limit, settings_.build_search_flags(), hwnd_, SearchChannel::Main);
}

void MainWindow::copy_to_clipboard(const std::wstring& text, const wchar_t* toast_msg) {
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
    if (toast_msg && toast_msg[0] != L'\0') show_micro_toast(toast_msg);
}

void MainWindow::update_dpi(UINT dpi) {
    if (dpi == 0) return;
    dpi_ = dpi;
    dpi_scale_ = static_cast<float>(dpi_) / 96.0f;
    d2d_.set_dpi(dpi_);
    layout_child_controls();
}

void MainWindow::layout_child_controls() {
    if (!hwnd_ || !search_edit_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float w_dip = static_cast<float>(rc.right - rc.left) / dpi_scale_;

    // Single fixed right action button: "设置" / "返回搜索" (84) + gap (12) + kPadX (24)
    const float settings_w  = 84.0f;
    const float right_limit = w_dip - kPadX - settings_w - 12.0f;
    const float pill_x      = kPadX;
    const float pill_w      = std::max(200.0f, right_limit - pill_x);
    const float pill_y      = 13.0f;
    const float pill_h      = 40.0f;
    search_pill_rect_ = D2D1::RectF(pill_x, pill_y, pill_x + pill_w, pill_y + pill_h);

    // Rebuild GDI font ONLY when DPI actually changes (eliminates resize flicker/stutter).
    if (font_dpi_ != dpi_ || !edit_font_) {
        if (edit_font_) DeleteObject(edit_font_);
        edit_font_ = CreateFontW(
            -static_cast<int>(14.0f * dpi_scale_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, d2d_.ui_font_family().c_str());
        SendMessageW(search_edit_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        font_dpi_ = dpi_;
    }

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
    int ew = static_cast<int>(std::max(40.0f, pill_w - 102.0f) * dpi_scale_);
    int ey = static_cast<int>(pill_y * dpi_scale_) + (static_cast<int>(pill_h * dpi_scale_) - edit_h) / 2;
    MoveWindow(search_edit_, ex, ey, ew, edit_h, TRUE);
}

void MainWindow::handle_list_nav_key(WPARAM vk) {
    const int n = static_cast<int>(state_.view_indices.size());
    if (n <= 0) return;
    const int page_rows = std::max(1, static_cast<int>((state_.last_table_bottom - state_.last_table_top) / kRowHeight));
    int target = state_.selected_row;
    switch (vk) {
        case VK_DOWN:  target = (target < 0) ? 0 : std::min(n - 1, target + 1); break;
        case VK_UP:    target = (target <= 0) ? 0 : target - 1; break;
        case VK_NEXT:  target = (target < 0) ? 0 : std::min(n - 1, target + page_rows); break;
        case VK_PRIOR: target = (target < 0) ? 0 : std::max(0, target - page_rows); break;
        case VK_HOME:  target = 0; break;
        case VK_END:   target = n - 1; break;
        default: return;
    }
    select_row(target, true);
}

LRESULT CALLBACK MainWindow::search_edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<MainWindow*>(ref);
    if (!self) return DefSubclassProc(hwnd, msg, wparam, lparam);

    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        InvalidateRect(self->hwnd_, nullptr, FALSE);
    }
    if (msg == WM_LBUTTONDOWN) {
        if (self->state_.page_mode == PageMode::Search &&
            self->state_.current_query.empty() &&
            !self->state_.browse_active &&
            !self->settings_.recent_searches.empty() &&
            !self->history_popup_.is_open()) {
            self->show_history_popup();
        }
    }
    if (msg == WM_KEYDOWN) {
        if (self->history_popup_.is_open()) {
            if (wparam == VK_DOWN) { self->history_popup_.move_selection(1); return 0; }
            if (wparam == VK_UP)   { self->history_popup_.move_selection(-1); return 0; }
            if (wparam == VK_RETURN && self->history_popup_.activate_selected()) return 0;
            if (wparam == VK_DELETE && self->state_.current_query.empty() && self->history_popup_.delete_selected()) return 0;
            if (wparam == VK_ESCAPE) { self->hide_history_popup(); return 0; }
        } else if (wparam == VK_DOWN && self->state_.current_query.empty() &&
                   !self->state_.browse_active && !self->settings_.recent_searches.empty()) {
            self->show_history_popup();
            self->history_popup_.move_selection(1);
            return 0;
        }
        if (wparam == VK_DOWN || wparam == VK_UP || wparam == VK_NEXT || wparam == VK_PRIOR) {
            if (!self->state_.view_indices.empty()) {
                self->handle_list_nav_key(wparam);
                return 0;
            }
        }
        if (wparam == VK_RETURN) {
            self->record_current_query_history();
            self->open_selected_item((GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        if (wparam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            DWORD s = 0, e = 0;
            SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
            if (s == e) {
                if (const auto* row = self->state_.get_view_row(self->state_.selected_row)) {
                    self->record_current_query_history();
                    self->copy_to_clipboard(row->full_path, L"已复制选中路径");
                    return 0;
                }
            }
        }
        if (wparam == VK_OEM_COMMA && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            self->set_page_mode(PageMode::Settings);
            return 0;
        }
        if (wparam == VK_F5) {
            if (self->core_) self->core_->request_update_index();
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            if (self->state_.drawer_open) {
                self->state_.drawer_open = false;
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            } else if (self->state_.browse_active) {
                self->state_.browse_active = false;
                self->state_.browse_loading = false;
                self->state_.view_indices.clear();
                InvalidateRect(self->hwnd_, nullptr, FALSE);
            } else {
                SetWindowTextW(hwnd, L"");
            }
            return 0;
        }
    }
    if (msg == WM_SYSKEYDOWN) {
        if (wparam == VK_DOWN) {
            if (self->history_popup_.is_open()) self->hide_history_popup();
            else self->show_history_popup();
            return 0;
        }
        if (wparam == VK_LEFT && self->state_.browse_active) {
            self->state_.browse_active = false;
            self->state_.browse_loading = false;
            self->state_.drawer_open = false;
            self->state_.selected_row = -1;
            self->state_.view_indices.clear();
            InvalidateRect(self->hwnd_, nullptr, FALSE);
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
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return self ? self->handle_message(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT MainWindow::handle_message(UINT msg, WPARAM wparam, LPARAM lparam) {
    if (wm_taskbar_created_ != 0 && msg == wm_taskbar_created_) {
        tray_added_ = false;
        setup_tray_icon();
        return 0;
    }

    switch (msg) {
        case WM_APP_ACTIVATE_EXISTING: {
            show_main_window();
            return 0;
        }
        case WM_APP_EXIT: {
            exiting_ = true;
            save_window_geometry();
            DestroyWindow(hwnd_);
            return 0;
        }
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
            if (wparam == kTimerIndeterminateAnim) {
                state_.anim_phase += 0.035f;
                if (state_.anim_phase > 1.0f) state_.anim_phase -= 1.0f;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wparam == kTimerElapsedClock) {
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wparam == kTimerToastDismiss) {
                KillTimer(hwnd_, kTimerToastDismiss);
                toast_timer_active_ = false;
                if (core_) core_->dismiss_toast();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wparam == kTimerMicroToast) {
                if (!state_.micro_toast.is_visible() && state_.pending_confirm.btn_id >= 0 &&
                    GetTickCount64() > state_.pending_confirm.expire_tick_ms) {
                    state_.pending_confirm.clear();
                }
                if (!state_.micro_toast.is_visible() && state_.pending_confirm.btn_id < 0) {
                    KillTimer(hwnd_, kTimerMicroToast);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wparam == kTimerHistoryDwell) {
                KillTimer(hwnd_, kTimerHistoryDwell);
                record_current_query_history();
                return 0;
            }
            if (wparam == kTimerWatchPoll) {
                if (core_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
                    auto st = core_->get_status();
                    if (st.is_open && st.is_watching && !st.is_building) {
                        core_->request_poll_stats();
                    }
                }
                return 0;
            }
            break;
        }
        case WM_HOTKEY: {
            if (wparam == kHotkeyQuickHud) {
                quick_hud_.toggle();
                return 0;
            }
            break;
        }
        case WM_APP_TRAY_ICON: {
            if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) show_main_window();
            else if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) show_tray_menu();
            return 0;
        }
        case WM_ACTIVATE: {
            if (LOWORD(wparam) == WA_INACTIVE) {
                hide_history_popup();
            }
            return 0;
        }
        case WM_MOVE: {
            hide_history_popup();
            break;
        }
        case WM_CLOSE: {
            hide_history_popup();
            save_window_geometry();
            if (!exiting_ && tray_added_ && settings_.close_to_tray) {
                ShowWindow(hwnd_, SW_HIDE);
                d2d_.discard_device_resources();
                return 0;
            }
            break;
        }
        case WM_SIZE: {
            hide_history_popup();
            if (wparam == SIZE_MINIMIZED) {
                d2d_.discard_device_resources();
                return 0;
            }
            layout_child_controls();
            d2d_.resize(LOWORD(lparam), HIWORD(lparam));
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
                history_popup_.set_theme(theme_);
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            SetTextColor(hdc, theme_.edit_text_colorref());
            SetBkColor(hdc, theme_.edit_bg_colorref());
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
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wparam == VK_OEM_COMMA) {
                set_page_mode(PageMode::Settings);
                return 0;
            }
            if (wparam == VK_F5) {
                if (core_) core_->request_update_index();
                return 0;
            }
            if (wparam == VK_ESCAPE && state_.page_mode == PageMode::Settings) {
                set_page_mode(PageMode::Search);
                return 0;
            }
            if (state_.page_mode == PageMode::Search && (wparam == VK_DOWN || wparam == VK_UP || wparam == VK_NEXT || wparam == VK_PRIOR || wparam == VK_HOME || wparam == VK_END)) {
                handle_list_nav_key(wparam);
                return 0;
            }
            if (state_.page_mode == PageMode::Search && wparam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (const auto* row = state_.get_view_row(state_.selected_row)) {
                    record_current_query_history();
                    copy_to_clipboard(row->full_path, L"已复制选中路径");
                    return 0;
                }
            }
            break;
        }
        case WM_SYSKEYDOWN: {
            if (wparam == VK_DOWN && state_.page_mode == PageMode::Search) {
                if (history_popup_.is_open()) hide_history_popup();
                else show_history_popup();
                return 0;
            }
            if (wparam == VK_LEFT && state_.page_mode == PageMode::Search && state_.browse_active) {
                state_.browse_active = false;
                state_.browse_loading = false;
                state_.drawer_open = false;
                state_.selected_row = -1;
                state_.view_indices.clear();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lparam) == HTCLIENT) {
                bool hand = (state_.hovered_btn >= 0) || (state_.hovered_row >= 0) ||
                            state_.table_scroll.hovered || state_.drawer_scroll.hovered ||
                            state_.settings_scroll.hovered || state_.dashboard_scroll.hovered;
                if (hand) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_leave_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                if (TrackMouseEvent(&tme)) tracking_leave_ = true;
            }
            on_mouse_move(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_);
            return 0;
        }
        case WM_MOUSELEAVE: {
            tracking_leave_ = false;
            if (dragging_scrollbar_) return 0;
            bool changed = (state_.hovered_btn != -1 || state_.hovered_row != -1 || state_.tooltip.visible);
            state_.hovered_btn = -1;
            state_.hovered_payload = -1;
            state_.hovered_row = -1;
            state_.tooltip.clear();
            changed |= state_.table_scroll.on_mouse_move(-1.0f, -1.0f);
            changed |= state_.drawer_scroll.on_mouse_move(-1.0f, -1.0f);
            changed |= state_.settings_scroll.on_mouse_move(-1.0f, -1.0f);
            changed |= state_.dashboard_scroll.on_mouse_move(-1.0f, -1.0f);
            if (changed) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            on_mouse_down(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_, false);
            return 0;
        }
        case WM_LBUTTONUP: {
            on_mouse_up(static_cast<float>(GET_X_LPARAM(lparam)) / dpi_scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / dpi_scale_);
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
            POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd_, &pt);
            on_mouse_wheel(static_cast<float>(pt.x) / dpi_scale_, static_cast<float>(pt.y) / dpi_scale_, GET_WHEEL_DELTA_WPARAM(wparam));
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
            // Ignore HUD results or stale callbacks when user cleared query / entered browse mode.
            if (static_cast<SearchChannel>(lparam) != SearchChannel::Main) return 0;
            if (state_.browse_active) return 0;
            auto snap = core_ ? core_->get_results() : nullptr;
            if (!snap) return 0;
            if (snap->query != state_.current_query) return 0;
            state_.expected_search_seq = static_cast<uint64_t>(wparam);
            rebuild_view_indices();
            state_.table_scroll.scroll_y = 0.0f;
            state_.drawer_scroll.scroll_y = 0.0f;
            state_.selected_row = -1;
            state_.drawer_open = false;
            if (!state_.current_query.empty() && !state_.view_indices.empty()) {
                SetTimer(hwnd_, kTimerHistoryDwell, 2000, nullptr);
            } else {
                KillTimer(hwnd_, kTimerHistoryDwell);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_APP_BROWSE_READY: {
            state_.browse_loading = false;
            if (state_.browse_active) {
                rebuild_view_indices();
                state_.table_scroll.scroll_y = 0.0f;
                state_.drawer_scroll.scroll_y = 0.0f;
                state_.selected_row = -1;
                state_.drawer_open = false;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_APP_TASK_UPDATE: {
            sync_progress_timers();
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
            KillTimer(hwnd_, kTimerIndeterminateAnim);
            KillTimer(hwnd_, kTimerElapsedClock);
            KillTimer(hwnd_, kTimerToastDismiss);
            KillTimer(hwnd_, kTimerMicroToast);
            KillTimer(hwnd_, kTimerWatchPoll);
            KillTimer(hwnd_, kTimerHistoryDwell);
            hide_history_popup();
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
    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileW(hdrop, i, nullptr, 0);
        if (len == 0) continue;
        std::wstring path(len, L'\0');
        if (DragQueryFileW(hdrop, i, path.data(), len + 1) > 0 && core_) {
            core_->request_add_source(std::move(path));
        }
    }
    DragFinish(hdrop);
    state_.settings_tab = kTabSources;
    set_page_mode(PageMode::Settings);
}

uint32_t MainWindow::current_kind_mask() const noexcept {
    switch (state_.active_chip) {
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
    state_.current_query = std::move(q);
    state_.query_tokens = split_tokens(state_.current_query);
    if (!state_.current_query.empty()) {
        state_.browse_active = false;
        hide_history_popup();
    } else {
        KillTimer(hwnd_, kTimerHistoryDwell);
    }
    if (state_.current_query.empty() && !state_.browse_active) {
        state_.drawer_open = false;
        state_.selected_row = -1;
        state_.view_indices.clear();
        state_.active_suggested_query.clear();
        state_.active_result_snap.reset();
    }
    submit_current_search();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::select_row(int idx, bool ensure_visible) {
    state_.selected_row = idx;
    state_.drawer_open = (idx >= 0);
    state_.drawer_scroll.scroll_y = 0.0f;
    if (idx >= 0) record_current_query_history();
    if (ensure_visible && idx >= 0) {
        state_.table_scroll.ensure_visible(static_cast<float>(idx) * kRowHeight, static_cast<float>(idx + 1) * kRowHeight);
    }
    if (const UiAssetRow* row = state_.get_view_row(idx); row && core_) {
        if (row->kind == GS_ASSET_GIS_DATASET && row->dataset_id != UINT32_MAX) {
            core_->request_dataset_metadata(row->dataset_id);
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

const HitRect* MainWindow::hit_test_topmost(float x, float y) const noexcept {
    // Reverse Z-order so topmost drawn element wins on overlap.
    for (auto it = hit_rects_.rbegin(); it != hit_rects_.rend(); ++it) {
        if (point_in_rect(it->rect, x, y)) {
            return &(*it);
        }
    }
    return nullptr;
}

ScrollbarState* MainWindow::active_scrollbar_at(float x, float y) noexcept {
    if (state_.page_mode == PageMode::Settings) {
        if (state_.settings_scroll.hit_test_track(x, y)) return &state_.settings_scroll;
        return nullptr;
    }
    if (state_.current_query.empty() && !state_.browse_active) {
        if (state_.dashboard_scroll.hit_test_track(x, y)) return &state_.dashboard_scroll;
        return nullptr;
    }
    if (state_.drawer_open && state_.drawer_scroll.hit_test_track(x, y)) return &state_.drawer_scroll;
    if (state_.table_scroll.hit_test_track(x, y)) return &state_.table_scroll;
    return nullptr;
}

void MainWindow::update_row_tooltip(float x, float y) {
    if (state_.hovered_row >= 0 && state_.last_table_right < 720.0f) {
        if (const auto* row = state_.get_view_row(state_.hovered_row)) {
            const std::wstring& path = row->full_path.empty() ? row->secondary_name : row->full_path;
            if (path.size() >= 36) {
                state_.tooltip.text = path;
                state_.tooltip.anchor_x = x;
                state_.tooltip.anchor_y = y;
                state_.tooltip.visible = true;
                return;
            }
        }
    }
    if (state_.hovered_row >= 0) {
        if (const auto* row = state_.get_view_row(state_.hovered_row)) {
            const std::wstring& path = row->full_path.empty() ? row->secondary_name : row->full_path;
            if (path.size() >= 76) {
                state_.tooltip.text = path;
                state_.tooltip.anchor_x = x;
                state_.tooltip.anchor_y = y;
                state_.tooltip.visible = true;
                return;
            }
        }
    }
    state_.tooltip.clear();
}

void MainWindow::on_mouse_move(float x, float y) {
    if (dragging_scrollbar_) {
        if (dragging_scrollbar_->on_mouse_move(x, y)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    bool sb_changed = false;
    sb_changed |= state_.table_scroll.on_mouse_move(x, y);
    sb_changed |= state_.drawer_scroll.on_mouse_move(x, y);
    sb_changed |= state_.settings_scroll.on_mouse_move(x, y);
    sb_changed |= state_.dashboard_scroll.on_mouse_move(x, y);

    const HitRect* hit = hit_test_topmost(x, y);
    int new_btn = hit ? hit->id : -1;
    int new_payload = hit ? hit->payload : -1;

    int new_row = -1;
    const bool list_mode = (!state_.current_query.empty() || state_.browse_active);
    if (state_.page_mode == PageMode::Search && list_mode &&
        x < state_.last_table_right - 14.0f &&
        y >= state_.last_table_top && y <= state_.last_table_bottom) {
        int idx = static_cast<int>((y - state_.last_table_top + state_.table_scroll.scroll_y) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(state_.view_indices.size())) new_row = idx;
    }

    const bool hover_changed = (new_btn != state_.hovered_btn || new_payload != state_.hovered_payload || new_row != state_.hovered_row);
    state_.hovered_btn = new_btn;
    state_.hovered_payload = new_payload;
    state_.hovered_row = new_row;

    bool old_tip = state_.tooltip.visible;
    update_row_tooltip(x, y);

    if (sb_changed || hover_changed || old_tip != state_.tooltip.visible) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::on_mouse_down(float x, float y, bool is_double_click) {
    // 1. Check overlay scrollbars first
    if (ScrollbarState* sb = active_scrollbar_at(x, y)) {
        if (sb->on_mouse_down(x, y)) {
            dragging_scrollbar_ = sb;
            SetCapture(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    // 2. Check buttons (press state triggers action on WM_LBUTTONUP)
    if (const HitRect* hit = hit_test_topmost(x, y)) {
        if (hit->id != kBtnSearchHistory && hit->id != kBtnSearchPill) {
            hide_history_popup();
        }
        if (hit->id == kBtnSearchPill) {
            if (search_edit_) SetFocus(search_edit_);
            if (state_.current_query.empty() && !state_.browse_active && !settings_.recent_searches.empty() && !history_popup_.is_open()) {
                show_history_popup();
            }
            return;
        }
        state_.pressed_btn = hit->id;
        state_.pressed_payload = hit->payload;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    hide_history_popup();

    // 3. Click/double-click on results table row
    if (state_.page_mode == PageMode::Search && (!state_.current_query.empty() || state_.browse_active) &&
        x < state_.last_table_right - 14.0f &&
        y >= state_.last_table_top && y <= state_.last_table_bottom) {
        int idx = static_cast<int>((y - state_.last_table_top + state_.table_scroll.scroll_y) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(state_.view_indices.size())) {
            select_row(idx, false);
            if (is_double_click) open_selected_item(false);
        }
    }
}

void MainWindow::on_mouse_up(float x, float y) {
    if (dragging_scrollbar_) {
        dragging_scrollbar_->on_mouse_up();
        dragging_scrollbar_ = nullptr;
        ReleaseCapture();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    const int was_btn = state_.pressed_btn;
    const int was_payload = state_.pressed_payload;
    state_.pressed_btn = -1;
    state_.pressed_payload = -1;

    if (was_btn >= 0) {
        const HitRect* hit = hit_test_topmost(x, y);
        if (hit && hit->id == was_btn && hit->payload == was_payload) {
            execute_button_action(was_btn, was_payload);
            return;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::execute_button_action(int id, int payload) {
    switch (id) {
        case kBtnBrandHome: set_page_mode(PageMode::Search); return;
        case kBtnSettings:  set_page_mode(state_.page_mode == PageMode::Settings ? PageMode::Search : PageMode::Settings); return;
        case kBtnBannerDismiss:
            if (core_) core_->dismiss_toast();
            sync_progress_timers();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnBannerCancel:
            if (core_) core_->request_cancel_build();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnAddSource:
        case kBtnHeroAddSource:
        case kBtnSrcAddFolder: prompt_add_source_folder(); return;
        case kBtnSrcAddFile:   prompt_add_source_file(); return;
        case kBtnSrcUpdateAll:
        case kBtnMaintUpdate:  if (core_) core_->request_update_index(); return;
        case kBtnMaintCompact: if (core_) core_->request_compact_index(); return;
        case kBtnMaintVerify:  if (core_) core_->request_verify_index(); return;
        case kBtnMaintRepair:
            request_or_confirm(id, payload, [this]() { if (core_) core_->request_repair_index(); });
            return;
        case kBtnToggleWatch:
            if (core_) core_->request_set_watching(!core_->get_status().is_watching);
            return;
        case kBtnMaintOpenDir:
            if (core_) {
                std::filesystem::path dir = std::filesystem::path(core_->get_status().index_path).parent_path();
                ShellExecuteW(hwnd_, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return;
        case kBtnSrcOpenBase:
            if (core_) {
                auto srcs = core_->get_sources();
                if (payload >= 0 && payload < static_cast<int>(srcs.size())) {
                    const auto& s = srcs[static_cast<size_t>(payload)];
                    if (s.is_directory) ShellExecuteW(hwnd_, L"open", s.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    else {
                        std::wstring param = L"/select,\"" + s.path + L"\"";
                        ShellExecuteW(hwnd_, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
                    }
                }
            }
            return;
        case kBtnSrcRemoveBase:
            request_or_confirm(id, payload, [this, payload]() {
                if (!core_) return;
                auto srcs = core_->get_sources();
                if (payload >= 0 && payload < static_cast<int>(srcs.size())) {
                    core_->request_remove_source(srcs[static_cast<size_t>(payload)].path);
                }
            });
            return;
        case kGeomBase:
            state_.geom_filter = static_cast<GeomFilter>(payload);
            if (state_.browse_active && core_) {
                state_.browse_loading = true;
                state_.view_indices.clear();
                core_->request_browse_datasets(state_.geom_filter);
            } else {
                rebuild_view_indices();
                state_.table_scroll.scroll_y = 0.0f;
                state_.selected_row = -1;
                state_.drawer_open = false;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnSortMenu: show_sort_menu(); return;
        case kBtnSuggestion:
            if (!state_.active_suggested_query.empty()) {
                std::wstring sq = state_.active_suggested_query;
                SetWindowTextW(search_edit_, sq.c_str());
                SetFocus(search_edit_);
                SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(sq.size()), static_cast<LPARAM>(sq.size()));
            }
            return;
        case kBtnBrowseBack:
            state_.browse_active = false;
            state_.browse_loading = false;
            state_.drawer_open = false;
            state_.selected_row = -1;
            state_.view_indices.clear();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kDashContainers:
            if (core_) {
                state_.browse_active = true;
                state_.browse_loading = true;
                state_.browse_title = L"全部 GIS 容器浏览";
                state_.view_indices.clear();
                state_.active_chip = kChipContainers;
                core_->request_browse_containers();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        case kDashDatasets:
            if (core_) {
                state_.browse_active = true;
                state_.browse_loading = true;
                state_.browse_title = L"全部矢量/表数据集浏览";
                state_.view_indices.clear();
                state_.active_chip = kChipDatasets;
                state_.geom_filter = GeomFilter::All;
                core_->request_browse_datasets(GeomFilter::All);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        case kDashGeomBase:
            if (core_) {
                state_.browse_active = true;
                state_.browse_loading = true;
                state_.browse_title = L"数据集筛选浏览";
                state_.view_indices.clear();
                state_.active_chip = kChipDatasets;
                state_.geom_filter = static_cast<GeomFilter>(payload);
                core_->request_browse_datasets(state_.geom_filter);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        case kRecentBase:
            if (payload >= 0 && payload < static_cast<int>(settings_.recent_searches.size())) {
                std::wstring q = settings_.recent_searches[static_cast<size_t>(payload)];
                SetWindowTextW(search_edit_, q.c_str());
                SetFocus(search_edit_);
                SendMessageW(search_edit_, EM_SETSEL, static_cast<WPARAM>(q.size()), static_cast<LPARAM>(q.size()));
            }
            return;
        case kBtnClearHistory:
            request_or_confirm(id, payload, [this]() {
                settings_.recent_searches.clear();
                settings_.save();
                show_micro_toast(L"已清空搜索历史");
            });
            return;
        case kColSortName:
            state_.sort_mode = (state_.sort_mode == SortMode::NameAsc)  ? SortMode::NameDesc
                             : (state_.sort_mode == SortMode::NameDesc) ? SortMode::Relevance
                                                                        : SortMode::NameAsc;
            rebuild_view_indices();
            state_.table_scroll.scroll_y = 0.0f;
            state_.selected_row = -1;
            state_.drawer_open = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kColSortSize:
            state_.sort_mode = (state_.sort_mode == SortMode::SizeDesc) ? SortMode::SizeAsc
                             : (state_.sort_mode == SortMode::SizeAsc)  ? SortMode::Relevance
                                                                        : SortMode::SizeDesc;
            rebuild_view_indices();
            state_.table_scroll.scroll_y = 0.0f;
            state_.selected_row = -1;
            state_.drawer_open = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kColSortTime:
            state_.sort_mode = (state_.sort_mode == SortMode::TimeDesc) ? SortMode::TimeAsc
                             : (state_.sort_mode == SortMode::TimeAsc)  ? SortMode::Relevance
                                                                        : SortMode::TimeDesc;
            rebuild_view_indices();
            state_.table_scroll.scroll_y = 0.0f;
            state_.selected_row = -1;
            state_.drawer_open = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnClearSearch:
            SetWindowTextW(search_edit_, L"");
            SetFocus(search_edit_);
            return;
        case kBtnSearchHistory:
            if (history_popup_.is_open()) hide_history_popup();
            else show_history_popup();
            if (search_edit_) SetFocus(search_edit_);
            return;
        case kBtnDrawerClose:
            state_.drawer_open = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnDrawerOpen:
            open_selected_item(false);
            return;
        case kBtnDrawerCopy:
        case kBtnDrawerCopyPath:
            if (const auto* row = state_.get_view_row(state_.selected_row)) {
                record_current_query_history();
                copy_to_clipboard(row->full_path, L"已复制完整路径");
            }
            return;
        case kToggleSmart:
            settings_.smart_search = !settings_.smart_search;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kToggleDict:
            settings_.dict_expansion = !settings_.dict_expansion;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kTogglePinyin:
            settings_.pinyin_search = !settings_.pinyin_search;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kToggleFuzzy:
            settings_.fuzzy_recovery = !settings_.fuzzy_recovery;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kToggleSidecars:
            settings_.show_internal_components = !settings_.show_internal_components;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kLimitOption:
            settings_.result_limit = static_cast<uint32_t>(payload);
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kDefaultScopeOpt:
            settings_.default_chip = payload;
            state_.active_chip = payload;
            settings_.save();
            if (!state_.current_query.empty()) submit_current_search();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kThemeOpt:
            settings_.theme_mode = static_cast<ThemeMode>(payload);
            settings_.save();
            apply_theme_from_settings();
            apply_dwm_theme();
            quick_hud_.set_theme(theme_);
            history_popup_.set_theme(theme_);
            return;
        case kToggleTray:
            settings_.close_to_tray = !settings_.close_to_tray;
            settings_.save();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kToggleAutostart: {
            bool target = !settings_.startup_with_windows;
            if (AppSettings::set_autostart_enabled(target)) settings_.startup_with_windows = target;
            else show_micro_toast(L"更新开机启动失败");
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        case kHotkeyOpt:
            settings_.hotkey_mode = static_cast<HotkeyMode>(payload);
            settings_.save();
            reregister_hotkey();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case kBtnDiagRefresh:
            if (core_) core_->request_refresh_diagnostics();
            return;
        case kBtnDiagCopy:
            if (core_) copy_to_clipboard(core_->get_status().diagnostics_text, L"已复制诊断报告");
            return;
        case kBtnAboutOpenRepo:
            ShellExecuteW(hwnd_, L"open", kAppRepoUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return;
        case kBtnAboutCopyRepo:
            copy_to_clipboard(kAppRepoUrl, L"已复制 GitHub 仓库链接");
            return;
    }

    if (id >= kNavBase && id <= kNavBase + 5) {
        state_.settings_tab = static_cast<SettingsTab>(id - kNavBase);
        state_.settings_scroll.scroll_y = 0.0f;
        state_.pending_confirm.clear();
        if (state_.settings_tab == kTabDiagnostics && core_) core_->request_refresh_diagnostics();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id >= kChipAll && id <= kChipOther) {
        state_.active_chip = id;
        if (state_.active_chip != kChipDatasets) state_.geom_filter = GeomFilter::All;
        if (state_.browse_active) {
            if (state_.active_chip == kChipContainers && core_) {
                state_.browse_loading = true;
                state_.browse_title = L"全部 GIS 容器浏览";
                state_.view_indices.clear();
                core_->request_browse_containers();
            } else if (state_.active_chip == kChipDatasets && core_) {
                state_.browse_loading = true;
                state_.browse_title = L"矢量/表数据集浏览";
                state_.view_indices.clear();
                core_->request_browse_datasets(state_.geom_filter);
            } else {
                state_.browse_active = false;
                state_.browse_loading = false;
                rebuild_view_indices();
            }
        } else if (!state_.current_query.empty()) {
            submit_current_search();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
}

void MainWindow::on_right_click(float x, float y, POINT screen_pt) {
    if (state_.page_mode == PageMode::Search && (!state_.current_query.empty() || state_.browse_active) &&
        x < state_.last_table_right - 14.0f &&
        y >= state_.last_table_top && y <= state_.last_table_bottom) {
        int idx = static_cast<int>((y - state_.last_table_top + state_.table_scroll.scroll_y) / kRowHeight);
        if (idx >= 0 && idx < static_cast<int>(state_.view_indices.size())) {
            select_row(idx, false);
            show_result_context_menu(screen_pt);
        }
    }
}

void MainWindow::on_mouse_wheel(float x, float y, short delta) {
    const float step = -(static_cast<float>(delta) / WHEEL_DELTA);
    if (state_.page_mode == PageMode::Settings) {
        state_.settings_scroll.scroll_by(step * 64.0f);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state_.current_query.empty() && !state_.browse_active) {
        state_.dashboard_scroll.scroll_by(step * 64.0f);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state_.drawer_open && x >= state_.last_drawer_left && y >= state_.last_drawer_top && y <= state_.last_drawer_bottom) {
        state_.drawer_scroll.scroll_by(step * 56.0f);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    state_.table_scroll.scroll_by(step * kRowHeight * 2.5f);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::open_selected_item(bool locate_only) {
    const UiAssetRow* row = state_.get_view_row(state_.selected_row);
    if (!row || row->full_path.empty()) return;
    record_current_query_history();
    if (locate_only || row->kind == GS_ASSET_GIS_DATASET) {
        std::wstring param = L"/select,\"" + row->full_path + L"\"";
        ShellExecuteW(hwnd_, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(hwnd_, L"open", row->full_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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

void MainWindow::draw_header(float w) {
    auto* rt = d2d_.rt();
    auto* brush = d2d_.brush();

    if (state_.page_mode == PageMode::Search) {
        hit_rects_.push_back({search_pill_rect_, kBtnSearchPill, 0, false});
        D2D1_ROUNDED_RECT pill_rr{search_pill_rect_, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium};
        brush->SetColor(theme_.card);
        rt->FillRoundedRectangle(pill_rr, brush);
        const bool focused = (GetFocus() == search_edit_);
        brush->SetColor(theme_.card_border);
        rt->DrawRoundedRectangle(pill_rr, brush, 1.0f);

        // Fluent 2 bottom accent bar on focus
        if (focused) {
            brush->SetColor(theme_.accent);
            rt->FillRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(search_pill_rect_.left + 8.0f, search_pill_rect_.bottom - 2.5f, search_pill_rect_.right - 8.0f, search_pill_rect_.bottom - 0.3f),
                    1.1f, 1.1f),
                brush);
        }

        float gx = search_pill_rect_.left + 19.0f;
        float gy = (search_pill_rect_.top + search_pill_rect_.bottom) * 0.5f - 1.0f;
        brush->SetColor(focused ? theme_.accent : theme_.muted);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(gx, gy), 5.2f, 5.2f), brush, 1.5f);
        rt->DrawLine(D2D1::Point2F(gx + 3.8f, gy + 3.8f), D2D1::Point2F(gx + 7.4f, gy + 7.4f), brush, 1.5f);

        if (!settings_.recent_searches.empty()) {
            const float right_edge = state_.current_query.empty()
                ? (search_pill_rect_.right - 8.0f)
                : (search_pill_rect_.right - 34.0f);
            D2D1_RECT_F hist_r = D2D1::RectF(right_edge - 24.0f, search_pill_rect_.top + 7.0f, right_edge, search_pill_rect_.bottom - 7.0f);
            hit_rects_.push_back({hist_r, kBtnSearchHistory, 0, true});
            const bool hist_active = history_popup_.is_open();
            const bool hist_hov = (state_.hovered_btn == kBtnSearchHistory);
            if (hist_active || hist_hov) {
                brush->SetColor(hist_active ? theme_.accent_soft : theme_.hover);
                rt->FillRoundedRectangle(D2D1::RoundedRect(hist_r, 5.0f, 5.0f), brush);
            }
            float hcx = (hist_r.left + hist_r.right) * 0.5f;
            float hcy = (hist_r.top + hist_r.bottom) * 0.5f;
            brush->SetColor(hist_active ? theme_.accent : (hist_hov ? theme_.text : theme_.muted));
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(hcx, hcy), 5.6f, 5.6f), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(hcx, hcy), D2D1::Point2F(hcx, hcy - 3.1f), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(hcx, hcy), D2D1::Point2F(hcx + 2.6f, hcy + 1.3f), brush, 1.3f);
        }

        if (!state_.current_query.empty()) {
            D2D1_RECT_F clear_r = D2D1::RectF(search_pill_rect_.right - 32.0f, search_pill_rect_.top + 7.0f, search_pill_rect_.right - 8.0f, search_pill_rect_.bottom - 7.0f);
            hit_rects_.push_back({clear_r, kBtnClearSearch, 0, true});
            if (state_.hovered_btn == kBtnClearSearch) {
                brush->SetColor(theme_.hover);
                rt->FillRoundedRectangle(D2D1::RoundedRect(clear_r, 5.0f, 5.0f), brush);
            }
            draw_close_x(rt, brush, theme_.muted, clear_r);
        }
    } else {
        brush->SetColor(theme_.text);
        const wchar_t* heading = L"设置与数据源";
        rt->DrawTextW(heading, static_cast<UINT32>(std::wcslen(heading)), d2d_.fmt_title(),
            D2D1::RectF(kPadX, 13.0f, std::max(kPadX + 120.0f, w - kPadX - 100.0f), 53.0f), brush);
    }

    // Single fixed-position toggle button across both Search and Settings pages
    const bool in_settings = (state_.page_mode == PageMode::Settings);
    D2D1_RECT_F settings_r = D2D1::RectF(w - kPadX - 84.0f, 17.0f, w - kPadX, 49.0f);
    hit_rects_.push_back({settings_r, kBtnSettings, 0, true});
    draw_rounded_button(rt, brush, theme_, settings_r, in_settings ? L"返回搜索" : L"设置",
        {in_settings, state_.hovered_btn == kBtnSettings, state_.pressed_btn == kBtnSettings, false, false}, d2d_.fmt_center());
}

float MainWindow::draw_chips(float w) {
    auto* rt = d2d_.rt();
    auto* brush = d2d_.brush();
    struct ChipDef { int id; const wchar_t* text; float width; };
    static constexpr ChipDef kChips[] = {
        {kChipAll,        L"全部",      54.0f},
        {kChipDatasets,   L"矢量图层",  76.0f},
        {kChipContainers, L"GIS 容器",  76.0f},
        {kChipGisFiles,   L"工程/影像", 82.0f},
        {kChipDocs,       L"文档/表格", 82.0f},
        {kChipOther,      L"脚本/其他", 82.0f}
    };
    float x = kPadX;
    for (const auto& c : kChips) {
        D2D1_RECT_F r = D2D1::RectF(x, kHeaderH + 4.0f, x + c.width, kHeaderH + 32.0f);
        hit_rects_.push_back({r, c.id, 0, true});
        draw_rounded_button(rt, brush, theme_, r, c.text,
            {state_.active_chip == c.id, state_.hovered_btn == c.id, state_.pressed_btn == c.id, false, false}, d2d_.fmt_center());
        x += c.width + 6.0f;
    }

    const bool list_mode = (!state_.current_query.empty() || state_.browse_active);
    float right_limit = w - kPadX;
    if (list_mode) {
        std::wstring sort_lbl = std::wstring(L"排序：") + sort_mode_label(state_.sort_mode) + L"  ▾";
        D2D1_RECT_F sort_r = D2D1::RectF(w - kPadX - 130.0f, kHeaderH + 4.0f, w - kPadX, kHeaderH + 32.0f);
        hit_rects_.push_back({sort_r, kBtnSortMenu, 0, true});
        draw_rounded_button(rt, brush, theme_, sort_r, sort_lbl.c_str(),
            {state_.sort_mode != SortMode::Relevance, state_.hovered_btn == kBtnSortMenu, state_.pressed_btn == kBtnSortMenu, false, false}, d2d_.fmt_center());
        right_limit = sort_r.left - 14.0f;
    }

    if (state_.hotkey_conflict && right_limit - x > 180.0f) {
        brush->SetColor(theme_.warning);
        const wchar_t* warn = L"⚠ 全局快捷键冲突（前往设置切换）";
        d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt->DrawTextW(warn, static_cast<UINT32>(std::wcslen(warn)), d2d_.fmt_small(),
            D2D1::RectF(x + 12.0f, kHeaderH + 4.0f, right_limit, kHeaderH + 32.0f), brush);
        d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    float bottom_y = kHeaderH + kChipBarH;
    if (state_.active_chip == kChipDatasets) {
        struct GeomDef { GeomFilter gf; const wchar_t* label; float width; };
        static constexpr GeomDef kGdefs[] = {
            {GeomFilter::All,      L"全部几何", 72.0f},
            {GeomFilter::Polygon,  L"面 (Polygon)", 88.0f},
            {GeomFilter::Polyline, L"线 (Polyline)", 90.0f},
            {GeomFilter::Point,    L"点 (Point)", 76.0f},
            {GeomFilter::Table,    L"属性表 (Table)", 94.0f}
        };
        float gx = kPadX;
        for (const auto& gd : kGdefs) {
            D2D1_RECT_F gr = D2D1::RectF(gx, bottom_y - 2.0f, gx + gd.width, bottom_y + 24.0f);
            hit_rects_.push_back({gr, kGeomBase, static_cast<int>(gd.gf), true});
            bool active = (state_.geom_filter == gd.gf);
            bool hov = (state_.hovered_btn == kGeomBase && state_.hovered_payload == static_cast<int>(gd.gf));
            if (active) {
                brush->SetColor(theme_.accent_soft);
                rt->FillRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush);
                brush->SetColor(theme_.accent);
                rt->DrawRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush, 1.0f);
                brush->SetColor(theme_.accent);
            } else {
                brush->SetColor(hov ? theme_.hover : theme_.surface_subtle);
                rt->FillRoundedRectangle(D2D1::RoundedRect(gr, 13.0f, 13.0f), brush);
                brush->SetColor(theme_.muted);
            }
            rt->DrawTextW(gd.label, static_cast<UINT32>(std::wcslen(gd.label)), d2d_.fmt_center(), gr, brush);
            gx += gd.width + 8.0f;
        }
        bottom_y += 34.0f;
    }

    brush->SetColor(theme_.line);
    rt->DrawLine(D2D1::Point2F(0.0f, bottom_y - 1.0f), D2D1::Point2F(w, bottom_y - 1.0f), brush, 1.0f);
    return bottom_y;
}

float MainWindow::draw_progress_banner(float left_x, float width, float top) {
    if (!core_) return top;
    auto ts = core_->get_task_state();
    if (!ts.is_busy && !ts.has_toast) return top;

    auto* rt = d2d_.rt();
    auto* brush = d2d_.brush();
    const float banner_h = ts.is_busy ? 46.0f : 38.0f;
    D2D1_RECT_F br = D2D1::RectF(left_x, top + 8.0f, left_x + width, top + 8.0f + banner_h);
    D2D1_ROUNDED_RECT rr{br, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall};

    if (ts.is_busy) {
        brush->SetColor(theme_.accent_soft);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(theme_.accent);
        rt->DrawRoundedRectangle(rr, brush, 1.0f);

        std::wstring line = ts.phase_text;
        if (ts.items_total > 0) {
            uint64_t pct = std::min<uint64_t>(100, (ts.items_done * 100) / ts.items_total);
            line += L" · " + std::to_wstring(pct) + L"% (" + format_count(ts.items_done) + L" / " + format_count(ts.items_total) + L")";
        } else if (ts.items_done > 0) {
            line += L" · 已扫描 " + format_count(ts.items_done) + L" 项";
        }
        if (!ts.current_item.empty()) line += L" · " + ts.current_item;
        else if (!ts.target_path.empty()) line += L" · " + ts.target_path;
        if (ts.queued_count > 0) line += L"  (队列 +" + std::to_wstring(ts.queued_count) + L")";

        uint64_t elapsed_ms = GetTickCount64() >= ts.start_tick_ms ? (GetTickCount64() - ts.start_tick_ms) : 0;
        std::wstring clk = L"已用时 " + format_elapsed_clock(elapsed_ms);

        float right_reserve = ts.can_cancel ? 186.0f : 120.0f;
        brush->SetColor(theme_.text);
        rt->DrawTextW(line.c_str(), static_cast<UINT32>(line.size()), d2d_.fmt_body_bold(),
            D2D1::RectF(br.left + 14.0f, br.top + 4.0f, br.right - right_reserve, br.top + 28.0f), brush);

        brush->SetColor(theme_.accent);
        d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt->DrawTextW(clk.c_str(), static_cast<UINT32>(clk.size()), d2d_.fmt_small(),
            D2D1::RectF(br.right - right_reserve, br.top + 4.0f, br.right - (ts.can_cancel ? 74.0f : 14.0f), br.top + 28.0f), brush);
        d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        if (ts.can_cancel) {
            D2D1_RECT_F cancel_r = D2D1::RectF(br.right - 64.0f, br.top + 6.0f, br.right - 14.0f, br.top + 29.0f);
            hit_rects_.push_back({cancel_r, kBtnBannerCancel, 0, true});
            draw_rounded_button(rt, brush, theme_, cancel_r, L"取消",
                {false, state_.hovered_btn == kBtnBannerCancel, state_.pressed_btn == kBtnBannerCancel, false, false}, d2d_.fmt_center());
        }

        float track_l = br.left + 14.0f;
        float track_r = br.right - 14.0f;
        float track_w = std::max(20.0f, track_r - track_l);
        float track_y = br.bottom - 10.0f;
        brush->SetColor(theme_.card_border);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track_l, track_y, track_r, track_y + 4.0f), 2.0f, 2.0f), brush);

        if (ts.items_total > 0) {
            float ratio = std::clamp(static_cast<float>(ts.items_done) / static_cast<float>(ts.items_total), 0.0f, 1.0f);
            if (ratio > 0.0f) {
                brush->SetColor(theme_.accent);
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track_l, track_y, track_l + std::max(6.0f, track_w * ratio), track_y + 4.0f), 2.0f, 2.0f), brush);
            }
        } else {
            float seg_w = track_w * 0.24f;
            float pos = track_l - seg_w + (track_w + seg_w) * state_.anim_phase;
            float sl = std::max(track_l, pos);
            float sr = std::min(track_r, pos + seg_w);
            if (sr > sl) {
                brush->SetColor(theme_.accent);
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sl, track_y, sr, track_y + 4.0f), 2.0f, 2.0f), brush);
            }
        }
    } else if (ts.has_toast) {
        brush->SetColor(ts.toast_is_error ? theme_.danger_soft : theme_.success_soft);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(ts.toast_is_error ? theme_.danger : theme_.success);
        rt->DrawRoundedRectangle(rr, brush, 0.9f);

        brush->SetColor(theme_.text);
        rt->DrawTextW(ts.toast_text.c_str(), static_cast<UINT32>(ts.toast_text.size()), d2d_.fmt_body(),
            D2D1::RectF(br.left + 14.0f, br.top, br.right - 38.0f, br.bottom), brush);

        D2D1_RECT_F close_r = D2D1::RectF(br.right - 30.0f, br.top + 7.0f, br.right - 6.0f, br.bottom - 7.0f);
        hit_rects_.push_back({close_r, kBtnBannerDismiss, 0, true});
        draw_close_x(rt, brush, theme_.muted, close_r);
    }

    return top + banner_h + 16.0f;
}

void MainWindow::draw_status_bar(float w, float h) {
    auto* rt = d2d_.rt();
    auto* brush = d2d_.brush();
    float top = h - kStatusBarHeight;
    brush->SetColor(theme_.surface_subtle);
    rt->FillRectangle(D2D1::RectF(0.0f, top, w, h), brush);
    brush->SetColor(theme_.line);
    rt->DrawLine(D2D1::Point2F(0.0f, top), D2D1::Point2F(w, top), brush, 1.0f);

    auto st = core_ ? core_->get_status() : EngineUiStatus{};
    std::wstring left;
    if (state_.micro_toast.is_visible()) {
        left = L"✓ " + state_.micro_toast.text;
        brush->SetColor(theme_.success);
    } else if (state_.page_mode == PageMode::Search && state_.browse_active) {
        wchar_t buf[160]{};
        if (state_.browse_total_available > state_.view_indices.size()) {
            std::swprintf(buf, ARRAYSIZE(buf), L"分类浏览：%s · 显示前 %zu / 共 %s 项（双击定位）",
                state_.browse_title.c_str(), state_.view_indices.size(), format_count(state_.browse_total_available).c_str());
        } else {
            std::swprintf(buf, ARRAYSIZE(buf), L"分类浏览：%s · 当前显示 %zu 项（双击定位）",
                state_.browse_title.c_str(), state_.view_indices.size());
        }
        left = buf;
        brush->SetColor(theme_.muted);
    } else if (state_.page_mode == PageMode::Search && !state_.current_query.empty() && state_.active_result_snap) {
        const auto& snap = *state_.active_result_snap;
        wchar_t buf[192]{};
        std::swprintf(buf, ARRAYSIZE(buf), L"共 %s 项匹配（当前透镜显示 %zu 项 · 强匹配 %u） · 耗时 %.2f ms%s",
            format_count(snap.total_matched).c_str(), state_.view_indices.size(), snap.strong_count, snap.elapsed_ms,
            snap.was_fuzzy ? L" · 已启用模糊纠错" : L"");
        left = buf;
        brush->SetColor(theme_.muted);
    } else {
        left = st.status_text;
        brush->SetColor(theme_.muted);
    }

    const float right_w = 290.0f;
    rt->DrawTextW(left.c_str(), static_cast<UINT32>(left.size()), d2d_.fmt_small(),
        D2D1::RectF(kPadX, top, std::max(kPadX + 100.0f, w - right_w - kPadX), h), brush);

    wchar_t right_buf[160]{};
    std::swprintf(right_buf, ARRAYSIZE(right_buf), L"v%s  ·  %u 源 / %s 数据集 / %s 文件",
        format_abi_version(st.abi_version).c_str(),
        st.source_count,
        format_count(st.num_datasets).c_str(),
        format_count(st.num_files).c_str());
    brush->SetColor(theme_.muted);
    d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    rt->DrawTextW(right_buf, static_cast<UINT32>(std::wcslen(right_buf)), d2d_.fmt_small(),
        D2D1::RectF(w - right_w - kPadX, top, w - kPadX, h), brush);
    d2d_.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void MainWindow::render() {
    if (!d2d_.create_device_resources(hwnd_, dpi_, mica_active_)) return;
    auto* rt = d2d_.rt();
    auto* brush = d2d_.brush();

    rt->BeginDraw();
    D2D1_SIZE_F sz = rt->GetSize();
    hit_rects_.clear();

    if (mica_active_) {
        rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        brush->SetColor(theme_.surface_mica_tint);
        rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, sz.width, sz.height), brush);
    } else {
        rt->Clear(theme_.surface);
    }

    draw_header(sz.width);
    const float content_bottom = sz.height - kStatusBarHeight;

    if (state_.page_mode == PageMode::Settings) {
        const float rx = 196.0f + 28.0f;
        const float rw = std::min(std::max(360.0f, sz.width - 196.0f - 56.0f), 760.0f);
        float banner_bottom = draw_progress_banner(rx, rw, kHeaderH);
        float content_top = (banner_bottom > kHeaderH) ? (banner_bottom + 6.0f) : (kHeaderH + 14.0f);
        settings_view_.render(d2d_, theme_, settings_, core_.get(), state_, hit_rects_, dpi_, sz.width, content_top, content_bottom);
    } else {
        float chips_bottom = draw_chips(sz.width);
        float content_top = draw_progress_banner(kPadX, std::max(100.0f, sz.width - kPadX * 2.0f), chips_bottom);
        if (state_.current_query.empty() && !state_.browse_active) {
            dashboard_view_.render(d2d_, theme_, settings_, core_.get(), state_, hit_rects_, sz.width, content_top, content_bottom);
        } else {
            float table_w = (state_.drawer_open && state_.selected_row >= 0 && sz.width > 740.0f)
                ? (sz.width - kDrawerWidth)
                : sz.width;
            if (state_.browse_active) {
                content_top = results_view_.draw_browse_bar(d2d_, theme_, state_, hit_rects_, table_w, content_top);
            } else {
                content_top = results_view_.draw_suggestion_bar(d2d_, theme_, state_, hit_rects_, table_w, content_top);
            }
            results_view_.draw_results_table(d2d_, theme_, state_, hit_rects_, dpi_, table_w, content_top, content_bottom);
            if (table_w < sz.width) {
                results_view_.draw_details_drawer(d2d_, theme_, core_.get(), state_, hit_rects_, sz.width, content_top, content_bottom);
            }
        }
    }

    draw_status_bar(sz.width, sz.height);

    if (state_.tooltip.visible) {
        draw_tooltip(rt, d2d_.dwrite_factory(), brush, theme_, d2d_.fmt_small_wrap(),
            state_.tooltip.text, state_.tooltip.anchor_x, state_.tooltip.anchor_y, sz.width, sz.height);
    }

    if (rt->EndDraw() == D2DERR_RECREATE_TARGET) {
        d2d_.discard_device_resources();
    }
}

} // namespace gsnative
