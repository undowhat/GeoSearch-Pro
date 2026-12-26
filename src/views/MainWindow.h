#pragma once

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <string>
#include <vector>

#include "../app/AppSettings.h"
#include "../core/CoreHost.h"
#include "../ui/D2DContext.h"
#include "../ui/FluentPopupMenu.h"
#include "../ui/QuickHudWindow.h"
#include "../ui/SearchHistoryPopup.h"
#include "../ui/ThemeTokens.h"
#include "AppState.h"
#include "DashboardView.h"
#include "ResultsView.h"
#include "SettingsView.h"

namespace gsnative {

class MainWindow {
public:
    static constexpr wchar_t kWndClass[] = L"GeoSearchNativeMainWindow";

    MainWindow();
    ~MainWindow();

    bool create(HINSTANCE hinstance, int ncmdshow, const std::wstring& initial_index_path);
    HWND hwnd() const noexcept { return hwnd_; }

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK search_edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR uid, DWORD_PTR ref);
    LRESULT handle_message(UINT msg, WPARAM wparam, LPARAM lparam);

    void apply_theme_from_settings();
    void apply_dwm_theme();
    void reregister_hotkey();
    void layout_child_controls();
    void update_dpi(UINT dpi);
    void setup_tray_icon();
    void remove_tray_icon();
    void show_tray_menu();
    void show_sort_menu();
    void show_history_popup();
    void hide_history_popup();
    void record_current_query_history();
    void show_result_context_menu(POINT screen_pt);
    void show_main_window();
    void restore_search_focus();
    void sync_progress_timers();
    void save_window_geometry();
    void set_page_mode(PageMode mode);
    void rebuild_view_indices();
    void submit_current_search();
    void request_or_confirm(int btn_id, int payload, const std::function<void()>& action);
    void show_micro_toast(const std::wstring& msg);
    void update_row_tooltip(float x, float y);
    void execute_button_action(int id, int payload);

    void render();
    void draw_header(float w);
    float draw_chips(float w);
    float draw_progress_banner(float left_x, float width, float top);
    void draw_status_bar(float w, float h);

    void on_search_text_changed();
    void on_mouse_move(float x, float y);
    void on_mouse_down(float x, float y, bool is_double_click);
    void on_mouse_up(float x, float y);
    void on_right_click(float x, float y, POINT screen_pt);
    void on_mouse_wheel(float x, float y, short delta);
    void on_drop_files(HDROP hdrop);
    void handle_list_nav_key(WPARAM vk);
    void select_row(int idx, bool ensure_visible = true);
    void open_selected_item(bool locate_only);
    void copy_to_clipboard(const std::wstring& text, const wchar_t* toast_msg = L"已复制到剪贴板");
    void prompt_add_source_folder();
    void prompt_add_source_file();

    uint32_t current_kind_mask() const noexcept;
    const HitRect* hit_test_topmost(float x, float y) const noexcept;
    ScrollbarState* active_scrollbar_at(float x, float y) noexcept;

    HINSTANCE hinstance_{nullptr};
    HWND hwnd_{nullptr};
    HWND search_edit_{nullptr};
    HFONT edit_font_{nullptr};
    UINT font_dpi_{0};
    HBRUSH edit_bg_brush_{nullptr};
    HICON big_icon_{nullptr};
    HICON sm_icon_{nullptr};
    HICON tray_icon_{nullptr};
    UINT wm_taskbar_created_{0};

    bool tray_added_{false};
    bool exiting_{false};
    bool mica_active_{false};
    bool tracking_leave_{false};
    bool anim_timer_active_{false};
    bool clock_timer_active_{false};
    bool toast_timer_active_{false};
    ScrollbarState* dragging_scrollbar_{nullptr};

    UINT dpi_{96};
    float dpi_scale_{1.0f};
    AppSettings settings_{};
    ThemeTokens theme_{};

    D2DContext d2d_;
    std::unique_ptr<CoreHost> core_;
    FluentPopupMenu popup_menu_;
    SearchHistoryPopup history_popup_;
    QuickHudWindow quick_hud_;

    DashboardView dashboard_view_;
    ResultsView results_view_;
    SettingsView settings_view_;

    UiState state_{};
    D2D1_RECT_F search_pill_rect_{};
    std::vector<HitRect> hit_rects_;
};

} // namespace gsnative
