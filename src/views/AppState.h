#pragma once

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../app/AppSettings.h"
#include "../app/Formatters.h"
#include "../core/CoreHost.h"
#include "../ui/UiPrimitives.h"

namespace gsnative {

inline constexpr float kHeaderH           = 66.0f;
inline constexpr float kChipBarH          = 44.0f;
inline constexpr float kStatusBarHeight   = 28.0f;
inline constexpr float kRowHeight         = 48.0f;
inline constexpr float kTableHeaderHeight = 32.0f;
inline constexpr float kDrawerWidth       = 312.0f;
inline constexpr float kPadX              = 24.0f;

enum class PageMode : int {
    Search   = 0,
    Settings = 1
};

inline constexpr const wchar_t* kAppRepoUrl = L"https://github.com/undowhat/GeoSearch-Pro";

enum SettingsTab : int {
    kTabSources     = 0,
    kTabMaintenance = 1,
    kTabSearch      = 2,
    kTabGeneral     = 3,
    kTabDiagnostics = 4,
    kTabAbout       = 5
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
    kBtnDrawerCopyPath = 24,
    kBtnSearchPill = 25,
    kBtnSearchHistory = 26,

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
    kBtnSrcAddFolder  = 200,
    kBtnSrcAddFile    = 201,
    kBtnSrcUpdateAll  = 202,
    kBtnSrcOpenBase   = 300, // payload = source index
    kBtnSrcRemoveBase = 301, // payload = source index

    // Maintenance page
    kBtnMaintUpdate  = 400,
    kBtnMaintCompact = 401,
    kBtnMaintVerify  = 402,
    kBtnMaintRepair  = 403,
    kBtnMaintOpenDir = 404,
    kBtnToggleWatch  = 405,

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
    kBtnDiagCopy     = 701,

    // About
    kBtnAboutOpenRepo = 800,
    kBtnAboutCopyRepo = 801
};

struct PendingConfirm {
    int btn_id{-1};
    int payload{-1};
    uint64_t expire_tick_ms{0};

    bool matches(int id, int pl) const noexcept {
        return btn_id == id && payload == pl && GetTickCount64() <= expire_tick_ms;
    }

    void clear() noexcept {
        btn_id = -1;
        payload = -1;
        expire_tick_ms = 0;
    }
};

struct MicroToast {
    std::wstring text;
    uint64_t expire_tick_ms{0};

    bool is_visible() const noexcept {
        return !text.empty() && GetTickCount64() <= expire_tick_ms;
    }
};

struct TooltipState {
    std::wstring text;
    float anchor_x{0.0f};
    float anchor_y{0.0f};
    bool visible{false};

    void clear() noexcept {
        visible = false;
        text.clear();
    }
};

// Shared view state owned by MainWindow and read/updated by modular views.
struct UiState {
    PageMode page_mode{PageMode::Search};
    SettingsTab settings_tab{kTabSources};

    std::wstring current_query;
    std::vector<std::wstring> query_tokens;
    std::wstring active_suggested_query;
    int active_chip{kChipAll};
    GeomFilter geom_filter{GeomFilter::All};
    SortMode sort_mode{SortMode::Relevance};

    bool browse_active{false};
    bool browse_loading{false};
    std::wstring browse_title;
    uint32_t browse_total_available{0};

    // Zero-copy view data: snapshots stay immutable, view_indices references into active snapshot.
    std::shared_ptr<const ResultSnapshot> active_result_snap;
    std::shared_ptr<const BrowseSnapshot> active_browse_snap;
    std::vector<uint32_t> view_indices;
    uint64_t data_generation{0};
    uint64_t expected_search_seq{0};

    int hovered_btn{-1};
    int hovered_payload{-1};
    int pressed_btn{-1};
    int pressed_payload{-1};
    int hovered_row{-1};
    int selected_row{-1};
    bool drawer_open{false};

    bool hotkey_conflict{false};
    PendingConfirm pending_confirm{};
    MicroToast micro_toast{};
    TooltipState tooltip{};

    ScrollbarState dashboard_scroll{};
    ScrollbarState table_scroll{};
    ScrollbarState drawer_scroll{};
    ScrollbarState settings_scroll{};

    float last_table_top{124.0f};
    float last_table_bottom{600.0f};
    float last_table_right{1000.0f};
    float last_drawer_left{1000.0f};
    float last_drawer_top{124.0f};
    float last_drawer_bottom{600.0f};
    float last_settings_left{196.0f};
    float last_settings_top{66.0f};
    float last_settings_bottom{600.0f};

    float anim_phase{0.0f};

    const std::vector<UiAssetRow>* active_rows() const noexcept {
        if (browse_active) {
            return active_browse_snap ? &active_browse_snap->rows : nullptr;
        }
        return active_result_snap ? &active_result_snap->rows : nullptr;
    }

    const UiAssetRow* get_view_row(int idx) const noexcept {
        if (idx < 0 || static_cast<size_t>(idx) >= view_indices.size()) return nullptr;
        const auto* rows = active_rows();
        if (!rows) return nullptr;
        uint32_t raw_idx = view_indices[static_cast<size_t>(idx)];
        return (raw_idx < rows->size()) ? &(*rows)[raw_idx] : nullptr;
    }
};

} // namespace gsnative
