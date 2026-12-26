#pragma once

#include <windows.h>
#include <geosearch/geosearch.h>

#include "../app/Formatters.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace gsnative {

inline constexpr UINT WM_APP_RESULTS_READY      = WM_APP + 101;
inline constexpr UINT WM_APP_DASHBOARD_READY    = WM_APP + 102;
inline constexpr UINT WM_APP_STATUS_READY       = WM_APP + 103;
inline constexpr UINT WM_APP_METADATA_READY     = WM_APP + 104;
inline constexpr UINT WM_APP_TRAY_ICON          = WM_APP + 105;
inline constexpr UINT WM_APP_TASK_UPDATE        = WM_APP + 106;
inline constexpr UINT WM_APP_BROWSE_READY       = WM_APP + 107;
inline constexpr UINT WM_APP_EXIT               = WM_APP + 108;
inline constexpr UINT WM_APP_ACTIVATE_EXISTING  = WM_APP + 109;

enum class SearchChannel : int {
    Main = 0,
    Hud  = 1
};

struct UiAssetRow {
    gs_asset_kind kind{GS_ASSET_FILE};
    gs_container_type container_type{GS_CONTAINER_SHAPEFILE};
    uint32_t dataset_geometry{0};
    gs_file_class file_class{GS_FILE_CLASS_UNKNOWN};
    uint32_t match_field{0};
    uint32_t dataset_id{UINT32_MAX};
    uint32_t container_id{UINT32_MAX};
    uint64_t file_size{0};
    uint64_t modified_time{0};
    uint32_t match_score{0};
    std::wstring display_name;
    std::wstring secondary_name;
    std::wstring full_path;
    std::wstring explain_text;
    // Pre-formatted off the UI thread so OnPaint performs zero formatting work.
    std::wstring size_text;
    std::wstring time_text;
};

struct ResultSnapshot {
    uint64_t seq{0};
    std::wstring query;
    std::wstring suggested_query;
    uint32_t total_matched{0};
    uint32_t strong_count{0};
    bool was_fuzzy{false};
    double elapsed_ms{0.0};
    std::vector<UiAssetRow> rows;
};

struct BrowseSnapshot {
    bool is_containers{false};
    GeomFilter geom_filter{GeomFilter::All};
    uint32_t total_available{0};
    std::wstring title;
    std::vector<UiAssetRow> rows;
};

struct DatasetDetailsSnapshot {
    uint32_t dataset_id{UINT32_MAX};
    bool loaded{false};
    gs_geometry_type geometry_type{GS_GEOM_UNKNOWN};
    uint64_t feature_count{0};
    uint64_t created_time{0};
    uint64_t modified_time{0};
    uint64_t file_size_bytes{0};
    std::wstring spatial_ref;
};

struct SourceEntryUi {
    std::wstring path;
    std::wstring display_name;
    bool is_online{false};
    bool is_directory{true};
    bool is_busy{false};
};

struct IndexTaskState {
    bool is_busy{false};
    bool can_cancel{false};
    uint32_t progress_phase{0}; // gs_progress_phase (0=indeterminate, 1=scan, 2=parse, 3=write, 4=done)
    uint64_t items_done{0};
    uint64_t items_total{0};
    std::wstring current_item;
    size_t queued_count{0};
    std::wstring phase_text;
    std::wstring target_path;
    uint64_t start_tick_ms{0};

    // Completion toast
    bool has_toast{false};
    bool toast_is_error{false};
    std::wstring toast_text;
    uint64_t toast_tick_ms{0};
};

struct EngineUiStatus {
    bool is_open{false};
    bool is_ready{false};
    bool is_building{false};
    bool is_watching{false};
    uint32_t abi_version{0};
    uint64_t num_containers{0};
    uint64_t num_datasets{0};
    uint64_t num_files{0};
    uint64_t num_directories{0};
    uint64_t gix_file_size{0};
    uint64_t files_file_size{0};
    uint32_t source_count{0};
    std::wstring index_path;
    std::wstring source_summary;
    std::wstring status_text;
    std::wstring verify_summary;
    std::wstring diagnostics_text;
};

// Pure C ABI consumer running all Core calls strictly off the UI thread.
class CoreHost {
public:
    explicit CoreHost(HWND notify_hwnd);
    ~CoreHost();

    CoreHost(const CoreHost&) = delete;
    CoreHost& operator=(const CoreHost&) = delete;

    void start(const std::wstring& initial_index_path);
    void stop();

    // Non-blocking UI thread APIs
    void submit_search(
        std::wstring query,
        uint32_t kind_mask,
        uint32_t limit = 500,
        uint32_t flags = 0,
        HWND target_hwnd = nullptr,
        SearchChannel channel = SearchChannel::Main);
    void request_add_source(std::wstring path);
    void request_remove_source(std::wstring path);
    void request_update_index();
    void request_compact_index();
    void request_verify_index();
    void request_repair_index();
    void request_refresh_dashboard();
    void request_refresh_diagnostics();
    void request_poll_stats();
    void request_set_watching(bool enable);
    void request_dataset_metadata(uint32_t dataset_id);
    void request_browse_containers();
    void request_browse_datasets(GeomFilter geom);
    void request_cancel_build();
    void dismiss_toast();

    // Zero-lock / fast snapshot reads for Direct2D OnPaint
    std::shared_ptr<const ResultSnapshot> get_results() const noexcept {
        return results_snapshot_.load(std::memory_order_acquire);
    }

    std::shared_ptr<const ResultSnapshot> get_hud_results() const noexcept {
        return hud_results_snapshot_.load(std::memory_order_acquire);
    }

    std::shared_ptr<const BrowseSnapshot> get_browse_snapshot() const noexcept {
        return browse_snapshot_.load(std::memory_order_acquire);
    }

    gs_dashboard_stats get_dashboard_stats() const noexcept {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return dashboard_stats_;
    }

    DatasetDetailsSnapshot get_dataset_details() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return details_snapshot_;
    }

    EngineUiStatus get_status() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return status_;
    }

    std::vector<SourceEntryUi> get_sources() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return sources_;
    }

    IndexTaskState get_task_state() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return task_state_;
    }

    static std::string wide_to_utf8(std::wstring_view w);
    static std::wstring utf8_to_wide(std::string_view s);

private:
    enum class MaintOp {
        AddSource,
        RemoveSource,
        Update,
        Compact,
        Verify,
        Repair,
        RefreshDashboard,
        RefreshDiagnostics,
        PollStats,
        SetWatching,
        BrowseContainers,
        BrowseDatasets
    };

    struct MaintTask {
        MaintOp op{MaintOp::Update};
        std::wstring path;
        int param{0};
    };

    struct PendingSearch {
        uint64_t seq{0};
        SearchChannel channel{SearchChannel::Main};
        std::wstring query;
        uint32_t kind_mask{GS_ASSET_KIND_MASK_ALL};
        uint32_t limit{500};
        uint32_t flags{0};
        HWND target_hwnd{nullptr};
    };

    void worker_loop();
    void enqueue_maint(MaintTask task);
    void open_engine_internal(const std::wstring& index_path);
    void close_engine_internal();
    void execute_maint_internal(const MaintTask& task);
    void refresh_dashboard_internal(bool build_diagnostics);
    void refresh_sources_internal(const std::wstring& busy_path = L"");
    void fetch_metadata_internal(uint32_t dataset_id);
    void browse_containers_internal();
    void browse_datasets_internal(GeomFilter geom);
    void execute_search_internal(const PendingSearch& req);
    void set_task_busy(const std::wstring& phase, const std::wstring& target, bool can_cancel = false);
    void set_task_done(const std::wstring& toast, bool is_error);
    void on_build_progress(uint32_t phase, uint64_t done, uint64_t total, const char* current_path);

    HWND notify_hwnd_{nullptr};
    std::wstring index_path_;

    gs_engine* engine_{nullptr};
    // Lifetime-pinned across the entire worker thread lifetime (never freed during Repair).
    // Safe to cancel from UI thread concurrently while worker executes or sleeps.
    gs_cancel_token* cancel_token_{nullptr};
    gs_cancel_token* hud_cancel_token_{nullptr};
    gs_cancel_token* build_cancel_token_{nullptr};
    uint64_t last_progress_notify_ms_{0};

    std::atomic<uint64_t> latest_main_seq_{0};
    std::atomic<uint64_t> latest_hud_seq_{0};
    std::atomic<bool> stop_flag_{false};
    std::atomic<bool> poll_queued_{false};

    mutable std::mutex state_mutex_;
    EngineUiStatus status_{};
    gs_dashboard_stats dashboard_stats_{};
    DatasetDetailsSnapshot details_snapshot_{};
    std::vector<SourceEntryUi> sources_;
    IndexTaskState task_state_{};
    std::atomic<std::shared_ptr<const ResultSnapshot>> results_snapshot_;
    std::atomic<std::shared_ptr<const ResultSnapshot>> hud_results_snapshot_;
    std::atomic<std::shared_ptr<const BrowseSnapshot>> browse_snapshot_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    bool has_pending_main_search_{false};
    PendingSearch pending_main_search_{};
    bool has_pending_hud_search_{false};
    PendingSearch pending_hud_search_{};
    std::deque<MaintTask> maint_queue_;
    bool has_pending_metadata_{false};
    uint32_t pending_metadata_id_{UINT32_MAX};
    std::thread worker_;
};

} // namespace gsnative
