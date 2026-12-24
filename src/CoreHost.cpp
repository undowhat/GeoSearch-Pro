#include "CoreHost.h"

#include <chrono>
#include <filesystem>

namespace gsnative {

namespace {

std::wstring default_index_path() {
    wchar_t local_app_data[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app_data, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(local_app_data, n) : L".";
    std::filesystem::path dir = std::filesystem::path(base) / L"GeoSearch";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / L"index.gix").wstring();
}

} // namespace

std::string CoreHost::wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), bytes, nullptr, nullptr);
    return out;
}

std::wstring CoreHost::utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    int chars = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (chars <= 0) return {};
    std::wstring out(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), chars);
    return out;
}

CoreHost::CoreHost(HWND notify_hwnd)
    : notify_hwnd_(notify_hwnd)
{
    results_snapshot_.store(std::make_shared<const ResultSnapshot>(), std::memory_order_release);
}

CoreHost::~CoreHost() {
    stop();
}

void CoreHost::start(const std::wstring& initial_index_path) {
    index_path_ = initial_index_path.empty() ? default_index_path() : initial_index_path;
    stop_flag_.store(false, std::memory_order_release);
    worker_ = std::thread([this]() { worker_loop(); });
}

void CoreHost::stop() {
    if (stop_flag_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    if (cancel_token_) {
        gs_cancel_token_cancel(cancel_token_);
    }
    queue_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void CoreHost::submit_search(std::wstring query, uint32_t kind_mask, uint32_t limit, HWND target_hwnd) {
    const uint64_t seq = latest_query_seq_.fetch_add(1, std::memory_order_relaxed) + 1;
    // Immediately cancel any in-flight native query (< 1 ms abort!)
    if (cancel_token_) {
        gs_cancel_token_cancel(cancel_token_);
    }
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        pending_search_ = PendingSearch{seq, std::move(query), kind_mask, limit, target_hwnd ? target_hwnd : notify_hwnd_};
        has_pending_search_ = true;
    }
    queue_cv_.notify_one();
}

void CoreHost::request_dataset_metadata(uint32_t dataset_id) {
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        pending_metadata_id_ = dataset_id;
        has_pending_metadata_ = true;
    }
    queue_cv_.notify_one();
}

void CoreHost::request_build_source(std::wstring folder_path) {
    if (folder_path.empty()) return;
    if (cancel_token_) {
        gs_cancel_token_cancel(cancel_token_);
    }
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        pending_build_folder_ = std::move(folder_path);
        has_pending_build_ = true;
    }
    queue_cv_.notify_one();
}

void CoreHost::request_refresh_dashboard() {
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        pending_dashboard_refresh_ = true;
    }
    queue_cv_.notify_one();
}

void CoreHost::open_engine_internal(const std::wstring& index_path) {
    close_engine_internal();

    if (gs_cancel_token_create(&cancel_token_) != GS_OK) {
        cancel_token_ = nullptr;
    }

    std::string path_u8 = wide_to_utf8(index_path);
    gs_engine_options opts{};
    opts.struct_size = sizeof(gs_engine_options);
    opts.abi_version = GS_ABI_VERSION;
    opts.index_path = path_u8.c_str();
    opts.read_only = GS_FALSE;
    opts.max_results = 1000;

    gs_status st = gs_engine_open(&opts, &engine_);
    if (st != GS_OK || !engine_) {
        std::lock_guard<std::mutex> lk(state_mutex_);
        status_.is_open = false;
        status_.is_ready = false;
        status_.index_path = index_path;
        status_.status_text = L"打开引擎失败：" + utf8_to_wide(gs_status_to_string(st));
        if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_STATUS_READY, 0, 0);
        return;
    }

    gs_asset_search_context_create(engine_, 500, &search_ctx_);
    refresh_dashboard_internal();

    // Start background watcher if index already has sources
    if (gs_source_count(engine_) > 0) {
        gs_watch_start(engine_);
        refresh_dashboard_internal();
    }
}

void CoreHost::close_engine_internal() {
    if (engine_) {
        gs_watch_stop(engine_);
    }
    if (search_ctx_) {
        gs_asset_search_context_free(search_ctx_);
        search_ctx_ = nullptr;
    }
    if (engine_) {
        gs_engine_close(engine_);
        engine_ = nullptr;
    }
    if (cancel_token_) {
        gs_cancel_token_free(cancel_token_);
        cancel_token_ = nullptr;
    }
}

void CoreHost::run_build_internal(const std::wstring& folder_path) {
    if (!engine_) return;
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        status_.is_building = true;
        status_.status_text = L"正在构建索引：" + folder_path;
    }
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_STATUS_READY, 0, 0);

    std::string folder_u8 = wide_to_utf8(folder_path);
    gs_source_add(engine_, folder_u8.c_str());

    gs_build_options bo{};
    bo.struct_size = sizeof(gs_build_options);
    bo.abi_version = GS_ABI_VERSION;
    bo.target_path = folder_u8.c_str();
    bo.use_mft_enum = GS_TRUE;
    bo.extract_aliases = GS_TRUE;

    gs_status st = gs_index_build(engine_, &bo);
    if (st == GS_OK) {
        gs_watch_start(engine_);
    }

    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        status_.is_building = false;
        if (st != GS_OK) {
            status_.status_text = L"索引构建失败：" + utf8_to_wide(gs_status_to_string(st));
        }
    }
    refresh_dashboard_internal();
}

void CoreHost::refresh_dashboard_internal() {
    if (!engine_) return;

    gs_engine_status es{};
    es.struct_size = sizeof(gs_engine_status);
    gs_status st_es = gs_engine_get_status(engine_, &es);

    gs_dashboard_stats ds{};
    ds.struct_size = sizeof(gs_dashboard_stats);
    gs_status st_ds = gs_engine_get_dashboard_stats(engine_, &ds);

    uint32_t src_cnt = gs_source_count(engine_);
    std::wstring src_summary;
    if (src_cnt > 0) {
        char buf[1024]{};
        if (gs_source_get(engine_, 0, buf, sizeof(buf)) == GS_OK) {
            src_summary = utf8_to_wide(buf);
            if (src_cnt > 1) {
                src_summary += L" 等 " + std::to_wstring(src_cnt) + L" 个源";
            }
        }
    }

    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        status_.is_open = true;
        status_.index_path = index_path_;
        status_.source_summary = std::move(src_summary);
        if (st_es == GS_OK) {
            status_.is_ready = (es.state == 1);
            status_.is_watching = (es.is_watching == GS_TRUE);
            status_.num_containers = es.num_containers;
            status_.num_datasets = es.num_datasets;
            status_.num_files = es.num_files;
            status_.num_directories = es.num_directories;
        }
        if (st_ds == GS_OK) {
            dashboard_stats_ = ds;
        }
        if (!status_.is_building) {
            if (!status_.is_ready || (ds.num_datasets == 0 && ds.num_files == 0 && src_cnt == 0)) {
                status_.status_text = L"尚未添加索引源，点击右上角「添加源」开始秒级检索";
            } else {
                status_.status_text = status_.is_watching ? L"实时监听中" : L"索引就绪";
            }
        }
    }
    if (notify_hwnd_) {
        PostMessageW(notify_hwnd_, WM_APP_DASHBOARD_READY, 0, 0);
        PostMessageW(notify_hwnd_, WM_APP_STATUS_READY, 0, 0);
    }
}

void CoreHost::fetch_metadata_internal(uint32_t dataset_id) {
    if (!engine_ || dataset_id == UINT32_MAX) return;
    gs_dataset_metadata meta{};
    meta.struct_size = sizeof(gs_dataset_metadata);
    DatasetDetailsSnapshot snap{};
    snap.dataset_id = dataset_id;
    if (gs_engine_get_dataset_metadata(engine_, dataset_id, &meta) == GS_OK) {
        snap.loaded = true;
        snap.geometry_type = meta.geometry_type;
        snap.feature_count = meta.feature_count;
        snap.created_time = meta.created_time;
        snap.modified_time = meta.modified_time;
        snap.file_size_bytes = meta.file_size_bytes;
        if (meta.spatial_ref && meta.spatial_ref_len > 0) {
            snap.spatial_ref = utf8_to_wide(std::string_view(meta.spatial_ref, meta.spatial_ref_len));
        }
    }
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        details_snapshot_ = std::move(snap);
    }
    if (notify_hwnd_) {
        PostMessageW(notify_hwnd_, WM_APP_METADATA_READY, static_cast<WPARAM>(dataset_id), 0);
    }
}

void CoreHost::execute_search_internal(const PendingSearch& req) {
    if (!engine_) return;
    HWND target = req.target_hwnd ? req.target_hwnd : notify_hwnd_;

    // Empty query clears results cleanly without hitting native search
    if (req.query.empty()) {
        auto empty_snap = std::make_shared<ResultSnapshot>();
        results_snapshot_.store(std::shared_ptr<const ResultSnapshot>(empty_snap), std::memory_order_release);
        if (target) PostMessageW(target, WM_APP_RESULTS_READY, static_cast<WPARAM>(req.seq), 0);
        return;
    }

    if (req.seq < latest_query_seq_.load(std::memory_order_relaxed)) {
        return; // Already superseded
    }

    if (cancel_token_) {
        gs_cancel_token_reset(cancel_token_);
    }

    std::string q_u8 = wide_to_utf8(req.query);
    gs_asset_search_options opts{};
    opts.struct_size = sizeof(gs_asset_search_options);
    opts.asset_kind_mask = req.kind_mask;
    opts.limit = req.limit;
    opts.flags = 0;

    auto t0 = std::chrono::steady_clock::now();
    gs_asset_results* res = nullptr;
    gs_status st = gs_asset_search_v2(engine_, q_u8.data(), q_u8.size(), &opts, cancel_token_, &res);
    auto t1 = std::chrono::steady_clock::now();

    if (st == GS_CANCELLED || req.seq < latest_query_seq_.load(std::memory_order_relaxed)) {
        gs_asset_results_free(res);
        return;
    }

    auto snap = std::make_shared<ResultSnapshot>();
    snap->query = req.query;
    snap->elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    if (st == GS_OK && res) {
        const uint32_t count = gs_asset_results_count(res);
        snap->total_matched = gs_asset_results_total_count(res);
        snap->strong_count = gs_asset_results_strong_count(res);
        snap->was_fuzzy = (gs_asset_results_was_fuzzy(res) == GS_TRUE);
        snap->rows.reserve(count);

        for (uint32_t i = 0; i < count; ++i) {
            gs_asset_item it{};
            it.struct_size = sizeof(gs_asset_item);
            if (gs_asset_results_get(res, i, &it) == GS_OK) {
                UiAssetRow row;
                row.kind = it.asset_kind;
                row.container_type = it.container_type;
                row.dataset_geometry = it.dataset_geometry;
                row.file_class = it.file_class;
                row.dataset_id = it.dataset_id;
                row.container_id = it.container_id;
                row.file_size = it.file_size;
                row.modified_time = it.modified_time;
                row.match_score = it.match_score;
                if (it.display_name && it.display_name_len > 0) {
                    row.display_name = utf8_to_wide(std::string_view(it.display_name, it.display_name_len));
                }
                if (it.secondary_name && it.secondary_name_len > 0) {
                    row.secondary_name = utf8_to_wide(std::string_view(it.secondary_name, it.secondary_name_len));
                }
                if (it.full_path && it.full_path_len > 0) {
                    row.full_path = utf8_to_wide(std::string_view(it.full_path, it.full_path_len));
                }
                snap->rows.push_back(std::move(row));
            }
        }
        gs_asset_results_free(res);
    }

    if (req.seq < latest_query_seq_.load(std::memory_order_relaxed)) {
        return;
    }

    results_snapshot_.store(std::shared_ptr<const ResultSnapshot>(snap), std::memory_order_release);
    if (target) {
        PostMessageW(target, WM_APP_RESULTS_READY, static_cast<WPARAM>(req.seq), 0);
    }
}

void CoreHost::worker_loop() {
    open_engine_internal(index_path_);

    while (!stop_flag_.load(std::memory_order_acquire)) {
        bool do_build = false;
        std::wstring build_folder;
        bool do_dashboard = false;
        bool do_metadata = false;
        uint32_t meta_id = UINT32_MAX;
        bool do_search = false;
        PendingSearch search_req{};

        {
            std::unique_lock<std::mutex> lk(queue_mutex_);
            queue_cv_.wait(lk, [this]() {
                return stop_flag_.load(std::memory_order_acquire)
                    || has_pending_build_
                    || pending_dashboard_refresh_
                    || has_pending_metadata_
                    || has_pending_search_;
            });

            if (stop_flag_.load(std::memory_order_acquire)) break;

            if (has_pending_build_) {
                do_build = true;
                build_folder = std::move(pending_build_folder_);
                has_pending_build_ = false;
            } else if (pending_dashboard_refresh_) {
                do_dashboard = true;
                pending_dashboard_refresh_ = false;
            } else if (has_pending_metadata_) {
                do_metadata = true;
                meta_id = pending_metadata_id_;
                has_pending_metadata_ = false;
            } else if (has_pending_search_) {
                do_search = true;
                search_req = std::move(pending_search_);
                has_pending_search_ = false;
            }
        }

        if (do_build) {
            run_build_internal(build_folder);
        } else if (do_dashboard) {
            refresh_dashboard_internal();
        } else if (do_metadata) {
            fetch_metadata_internal(meta_id);
        } else if (do_search) {
            execute_search_internal(search_req);
        }
    }

    close_engine_internal();
}

} // namespace gsnative
