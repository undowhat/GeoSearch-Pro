#pragma once

#include <windows.h>
#include <geosearch/geosearch.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace gsnative {

inline constexpr UINT WM_APP_RESULTS_READY   = WM_APP + 101;
inline constexpr UINT WM_APP_DASHBOARD_READY = WM_APP + 102;
inline constexpr UINT WM_APP_STATUS_READY    = WM_APP + 103;
inline constexpr UINT WM_APP_METADATA_READY  = WM_APP + 104;
inline constexpr UINT WM_APP_TRAY_ICON       = WM_APP + 105;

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

struct UiAssetRow {
    gs_asset_kind kind{GS_ASSET_FILE};
    gs_container_type container_type{GS_CONTAINER_SHAPEFILE};
    uint32_t dataset_geometry{0};
    gs_file_class file_class{GS_FILE_CLASS_UNKNOWN};
    uint32_t dataset_id{UINT32_MAX};
    uint32_t container_id{UINT32_MAX};
    uint64_t file_size{0};
    uint64_t modified_time{0};
    uint32_t match_score{0};
    std::wstring display_name;
    std::wstring secondary_name;
    std::wstring full_path;
};

struct ResultSnapshot {
    std::wstring query;
    uint32_t total_matched{0};
    uint32_t strong_count{0};
    bool was_fuzzy{false};
    double elapsed_ms{0.0};
    std::vector<UiAssetRow> rows;
};

struct EngineUiStatus {
    bool is_open{false};
    bool is_ready{false};
    bool is_building{false};
    bool is_watching{false};
    uint64_t num_containers{0};
    uint64_t num_datasets{0};
    uint64_t num_files{0};
    uint64_t num_directories{0};
    std::wstring index_path;
    std::wstring source_summary;
    std::wstring status_text;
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
    void submit_search(std::wstring query, uint32_t kind_mask, uint32_t limit = 500, HWND target_hwnd = nullptr);
    void request_build_source(std::wstring folder_path);
    void request_refresh_dashboard();
    void request_dataset_metadata(uint32_t dataset_id);

    // Zero-lock snapshot reads for Direct2D OnPaint
    std::shared_ptr<const ResultSnapshot> get_results() const noexcept {
        return results_snapshot_.load(std::memory_order_acquire);
    }

    DatasetDetailsSnapshot get_dataset_details() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return details_snapshot_;
    }

    gs_dashboard_stats get_dashboard_stats() const noexcept {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return dashboard_stats_;
    }

    EngineUiStatus get_status() const {
        std::lock_guard<std::mutex> lk(state_mutex_);
        return status_;
    }

    static std::string wide_to_utf8(std::wstring_view w);
    static std::wstring utf8_to_wide(std::string_view s);

private:
    enum class TaskKind { None, Search, BuildSource, RefreshDashboard };

    struct PendingSearch {
        uint64_t seq{0};
        std::wstring query;
        uint32_t kind_mask{GS_ASSET_KIND_MASK_ALL};
        uint32_t limit{500};
        HWND target_hwnd{nullptr};
    };

    void worker_loop();
    void open_engine_internal(const std::wstring& index_path);
    void close_engine_internal();
    void run_build_internal(const std::wstring& folder_path);
    void refresh_dashboard_internal();
    void fetch_metadata_internal(uint32_t dataset_id);
    void execute_search_internal(const PendingSearch& req);

    HWND notify_hwnd_{nullptr};
    std::wstring index_path_;

    gs_engine* engine_{nullptr};
    gs_asset_search_context* search_ctx_{nullptr};
    gs_cancel_token* cancel_token_{nullptr};

    std::atomic<uint64_t> latest_query_seq_{0};
    std::atomic<bool> stop_flag_{false};

    mutable std::mutex state_mutex_;
    EngineUiStatus status_{};
    gs_dashboard_stats dashboard_stats_{};
    DatasetDetailsSnapshot details_snapshot_{};
    std::atomic<std::shared_ptr<const ResultSnapshot>> results_snapshot_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    bool has_pending_search_{false};
    PendingSearch pending_search_{};
    bool has_pending_build_{false};
    std::wstring pending_build_folder_;
    bool pending_dashboard_refresh_{false};
    bool has_pending_metadata_{false};
    uint32_t pending_metadata_id_{UINT32_MAX};

    std::thread worker_;
};

} // namespace gsnative
