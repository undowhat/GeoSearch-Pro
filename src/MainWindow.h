#pragma once

#include <windows.h>
#include <shellapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <memory>
#include <string>
#include <vector>

#include "AppSettings.h"
#include "CoreHost.h"
#include "FluentPopupMenu.h"
#include "QuickHudWindow.h"
#include "ThemeTokens.h"

namespace gsnative {

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool create(HINSTANCE hinstance, int ncmdshow, const std::wstring& initial_index_path);
    HWND hwnd() const noexcept { return hwnd_; }

private:
    struct HitRect {
        D2D1_RECT_F rect{};
        int id{0};
        int payload{0};
    };

    enum class PageMode : int {
        Search   = 0,
        Settings = 1
    };

    enum SettingsTab : int {
        kTabSources     = 0,
        kTabMaintenance = 1,
        kTabSearch      = 2,
        kTabGeneral     = 3,
        kTabDiagnostics = 4
    };

    enum ButtonId : int {
        kChipAll = 0,
        kChipDatasets,
        kChipContainers,
        kChipGisFiles,
        kChipDocs,
        kChipOther,
        kBtnAddSource = 10,
        kBtnSettings = 11,
        kBtnClearSearch = 12,
        kBtnHeroAddSource = 13,
        kBtnBannerDismiss = 14,
        kBtnBrandHome = 15,
        kBtnSortMenu = 16,
        kBtnSuggestion = 17,
        kBtnBrowseBack = 18,
        kBtnClearHistory = 19,
        kBtnDrawerClose = 20,
        kBtnDrawerOpen = 21,
        kBtnDrawerCopy = 22,
        kBtnBannerCancel = 23,

        // Geometry sub-filter pills
        kGeomBase = 40, // payload = GeomFilter (0..4)

        // Dashboard drill-down cards / bars
        kDashContainers = 50,
        kDashDatasets   = 51,
        kDashGeomBase   = 52, // payload = GeomFilter (1..4)

        // Recent search history chips
        kRecentBase = 60, // payload = index

        // Table column header sorting
        kColSortName = 70,
        kColSortSize = 71,
        kColSortTime = 72,

        // Settings navigation
        kNavBase = 100, // 100..104

        // Sources page
        kBtnSrcAddFolder = 200,
        kBtnSrcAddFile   = 201,
        kBtnSrcUpdateAll = 202,
        kBtnSrcOpenBase  = 300, // payload = source index
        kBtnSrcRemoveBase= 301, // payload = source index

        // Maintenance page
        kBtnMaintUpdate  = 400,
        kBtnMaintCompact = 401,
        kBtnMaintVerify  = 402,
        kBtnMaintRepair  = 403,
        kBtnMaintOpenDir = 404,

        // Search preferences
        kToggleSmart     = 500,
        kToggleDict      = 501,
        kTogglePinyin    = 502,
        kToggleFuzzy     = 503,
        kToggleSidecars  = 504,
        kLimitOption     = 510, // payload = limit
        kDefaultScopeOpt = 520, // payload = chip id

        // General preferences
        kThemeOpt        = 600, // payload = ThemeMode
        kToggleTray      = 610,
        kToggleAutostart = 611,
        kHotkeyOpt       = 620, // payload = HotkeyMode

        // Diagnostics
        kBtnDiagRefresh  = 700,
        kBtnDiagCopy     = 701
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK search_edit_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR uid, DWORD_PTR ref);
    LRESULT handle_message(UINT msg, WPARAM wparam, LPARAM lparam);

    void create_device_independent();
    void create_device_resources();
    void discard_device_resources();
    void apply_theme_from_settings();
    void apply_dwm_theme();
    void reregister_hotkey();
    void layout_child_controls();
    void update_dpi(UINT dpi);
    void setup_tray_icon();
    void remove_tray_icon();
    void show_tray_menu();
    void show_sort_menu();
    void show_result_context_menu(POINT screen_pt);
    void show_main_window();
    void sync_progress_timer();
    void set_page_mode(PageMode mode);
    void rebuild_display_rows();

    void render();
    void draw_header(float w);
    float draw_chips(float w);
    float draw_progress_banner(float left_x, float width, float top);
    float draw_suggestion_bar(float table_w, float top);
    float draw_browse_bar(float table_w, float top);
    void draw_dashboard(float w, float top, float bottom);
    void draw_results_table(float w, float top, float bottom);
    void draw_details_drawer(float w, float top, float bottom);
    void draw_settings_view(float w, float top, float bottom);
    void draw_settings_sources(float x, float y, float w, float bottom);
    void draw_settings_maintenance(float x, float y, float w, float bottom);
    void draw_settings_search(float x, float y, float w, float bottom);
    void draw_settings_general(float x, float y, float w, float bottom);
    void draw_settings_diagnostics(float x, float y, float w, float bottom);
    void draw_status_bar(float w, float h);
    void draw_asset_icon(const UiAssetRow& row, float cx, float cy, float size);
    void draw_highlighted_text(const std::wstring& text, const std::wstring& query, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect);
    void draw_rounded_button(const D2D1_RECT_F& r, const wchar_t* label, bool active, bool hovered, IDWriteTextFormat* fmt);
    void draw_accent_button(const D2D1_RECT_F& r, const wchar_t* label, bool hovered, IDWriteTextFormat* fmt);
    void draw_toggle_switch(const D2D1_RECT_F& track, bool on);

    void on_search_text_changed();
    void on_mouse_move(float x, float y);
    void on_mouse_down(float x, float y, bool is_double_click);
    void on_right_click(float x, float y, POINT screen_pt);
    void on_mouse_wheel(short delta);
    void on_drop_files(HDROP hdrop);
    void select_row(int idx);
    void open_selected_item(bool locate_only);
    void copy_to_clipboard(const std::wstring& text);
    void prompt_add_source_folder();
    void prompt_add_source_file();

    uint32_t current_kind_mask() const noexcept;
    void clamp_scroll();

    HINSTANCE hinstance_{nullptr};
    HWND hwnd_{nullptr};
    HWND search_edit_{nullptr};
    HFONT edit_font_{nullptr};
    HBRUSH edit_bg_brush_{nullptr};
    bool tray_added_{false};
    bool exiting_{false};
    bool anim_timer_active_{false};
    float anim_phase_{0.0f};

    UINT dpi_{96};
    float dpi_scale_{1.0f};
    AppSettings settings_{};
    ThemeTokens theme_{};

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_factory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_bold_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_wrap_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_metric_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_center_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_mono_;

    std::unique_ptr<CoreHost> core_;
    FluentPopupMenu popup_menu_;
    QuickHudWindow quick_hud_;

    // UI state
    PageMode page_mode_{PageMode::Search};
    SettingsTab settings_tab_{kTabSources};
    std::wstring current_query_;
    std::wstring active_suggested_query_;
    int active_chip_{kChipAll};
    GeomFilter geom_filter_{GeomFilter::All};
    SortMode sort_mode_{SortMode::Relevance};
    bool browse_active_{false};
    bool browse_loading_{false};
    std::wstring browse_title_;
    std::vector<UiAssetRow> display_rows_;
    int hovered_btn_{-1};
    int hovered_payload_{-1};
    int hovered_row_{-1};
    int selected_row_{-1};
    bool drawer_open_{false};
    float scroll_y_{0.0f};
    float max_scroll_y_{0.0f};
    float settings_scroll_y_{0.0f};
    float settings_max_scroll_y_{0.0f};
    float last_table_top_{124.0f};
    float last_table_bottom_{600.0f};
    float last_table_right_{1000.0f};

    D2D1_RECT_F search_pill_rect_{};
    std::vector<HitRect> hit_rects_;
};

} // namespace gsnative
