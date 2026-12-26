#include "CoreHost.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>

namespace gsnative {

namespace {

constexpr uint32_t kMaxBrowseItems = 2000u;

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
    hud_results_snapshot_.store(std::make_shared<const ResultSnapshot>(), std::memory_order_release);
    browse_snapshot_.store(std::make_shared<const BrowseSnapshot>(), std::memory_order_release);

    // Create cancel tokens ONCE before worker starts; never freed while worker may run.
    if (gs_cancel_token_create(&cancel_token_) != GS_OK) cancel_token_ = nullptr;
    if (gs_cancel_token_create(&hud_cancel_token_) != GS_OK) hud_cancel_token_ = nullptr;
    if (gs_cancel_token_create(&build_cancel_token_) != GS_OK) build_cancel_token_ = nullptr;

    status_.abi_version = gs_get_abi_version();
}

CoreHost::~CoreHost() {
    stop();
    if (cancel_token_) {
        gs_cancel_token_free(cancel_token_);
        cancel_token_ = nullptr;
    }
    if (hud_cancel_token_) {
        gs_cancel_token_free(hud_cancel_token_);
        hud_cancel_token_ = nullptr;
    }
    if (build_cancel_token_) {
        gs_cancel_token_free(build_cancel_token_);
        build_cancel_token_ = nullptr;
    }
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
    if (cancel_token_) gs_cancel_token_cancel(cancel_token_);
    if (hud_cancel_token_) gs_cancel_token_cancel(hud_cancel_token_);
    if (build_cancel_token_) gs_cancel_token_cancel(build_cancel_token_);
    queue_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void CoreHost::request_cancel_build() {
    if (build_cancel_token_) {
        gs_cancel_token_cancel(build_cancel_token_);
    }
}

void CoreHost::on_build_progress(uint32_t phase, uint64_t done, uint64_t total, const char* current_path) {
    uint64_t now = GetTickCount64();
    bool is_edge = (phase == GS_PROGRESS_WRITING || phase == GS_PROGRESS_DONE || done == 0 || (total > 0 && done >= total));
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        task_state_.progress_phase = phase;
        task_state_.items_done = done;
        task_state_.items_total = total;
        if (phase == GS_PROGRESS_SCANNING) {
            task_state_.phase_text = L"正在扫描目录与 GIS 容器";
        } else if (phase == GS_PROGRESS_PARSING) {
            task_state_.phase_text = L"正在并行解析空间元数据";
        } else if (phase == GS_PROGRESS_WRITING) {
            task_state_.phase_text = L"正在写入索引快照";
            task_state_.can_cancel = false;
        }
        if (current_path && current_path[0] != '\0') {
            task_state_.current_item = utf8_to_wide(current_path);
        }
    }
    if (notify_hwnd_ && (is_edge || now - last_progress_notify_ms_ >= 40)) {
        last_progress_notify_ms_ = now;
        PostMessageW(notify_hwnd_, WM_APP_TASK_UPDATE, 1, 0);
    }
}

void CoreHost::dismiss_toast() {
    std::lock_guard<std::mutex> lk(state_mutex_);
    task_state_.has_toast = false;
    task_state_.toast_text.clear();
}

void CoreHost::submit_search(
    std::wstring query,
    uint32_t kind_mask,
    uint32_t limit,
    uint32_t flags,
    HWND target_hwnd,
    SearchChannel channel)
{
    if (channel == SearchChannel::Hud) {
        const uint64_t seq = latest_hud_seq_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (hud_cancel_token_) gs_cancel_token_cancel(hud_cancel_token_);
        {
            std::lock_guard<std::mutex> lk(queue_mutex_);
            pending_hud_search_ = PendingSearch{
                seq, channel, std::move(query), kind_mask, limit, flags, target_hwnd ? target_hwnd : notify_hwnd_
            };
            has_pending_hud_search_ = true;
        }
    } else {
        const uint64_t seq = latest_main_seq_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (cancel_token_) gs_cancel_token_cancel(cancel_token_);
        {
            std::lock_guard<std::mutex> lk(queue_mutex_);
            pending_main_search_ = PendingSearch{
                seq, channel, std::move(query), kind_mask, limit, flags, target_hwnd ? target_hwnd : notify_hwnd_
            };
            has_pending_main_search_ = true;
        }
    }
    queue_cv_.notify_one();
}

void CoreHost::enqueue_maint(MaintTask task) {
    size_t q_len = 0;
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        maint_queue_.push_back(std::move(task));
        q_len = maint_queue_.size();
    }
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        task_state_.queued_count = q_len;
    }
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_TASK_UPDATE, 0, 0);
    queue_cv_.notify_one();
}

void CoreHost::request_add_source(std::wstring path) {
    if (path.empty()) return;
    if (cancel_token_) gs_cancel_token_cancel(cancel_token_);
    enqueue_maint({MaintOp::AddSource, std::move(path), 0});
}

void CoreHost::request_remove_source(std::wstring path) {
    if (path.empty()) return;
    if (cancel_token_) gs_cancel_token_cancel(cancel_token_);
    enqueue_maint({MaintOp::RemoveSource, std::move(path), 0});
}

void CoreHost::request_update_index()      { enqueue_maint({MaintOp::Update, L"", 0}); }
void CoreHost::request_compact_index()     { enqueue_maint({MaintOp::Compact, L"", 0}); }
void CoreHost::request_verify_index()      { enqueue_maint({MaintOp::Verify, L"", 0}); }
void CoreHost::request_repair_index()      { enqueue_maint({MaintOp::Repair, L"", 0}); }
void CoreHost::request_refresh_dashboard() { enqueue_maint({MaintOp::RefreshDashboard, L"", 0}); }
void CoreHost::request_refresh_diagnostics(){ enqueue_maint({MaintOp::RefreshDiagnostics, L"", 0}); }
void CoreHost::request_set_watching(bool enable) { enqueue_maint({MaintOp::SetWatching, L"", enable ? 1 : 0}); }
void CoreHost::request_browse_containers() { enqueue_maint({MaintOp::BrowseContainers, L"", 0}); }
void CoreHost::request_browse_datasets(GeomFilter geom) { enqueue_maint({MaintOp::BrowseDatasets, L"", static_cast<int>(geom)}); }

void CoreHost::request_poll_stats() {
    if (poll_queued_.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard<std::mutex> lk(queue_mutex_);
    maint_queue_.push_back({MaintOp::PollStats, L"", 0});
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

void CoreHost::set_task_busy(const std::wstring& phase, const std::wstring& target, bool can_cancel) {
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        task_state_.is_busy = true;
        task_state_.can_cancel = can_cancel;
        task_state_.progress_phase = 0;
        task_state_.items_done = 0;
        task_state_.items_total = 0;
        task_state_.current_item.clear();
        task_state_.phase_text = phase;
        task_state_.target_path = target;
        task_state_.start_tick_ms = GetTickCount64();
        status_.is_building = true;
        status_.status_text = phase + (target.empty() ? L"" : (L" · " + leaf_name(target)));
    }
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_TASK_UPDATE, 1, 0);
}

void CoreHost::set_task_done(const std::wstring& toast, bool is_error) {
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        task_state_.is_busy = false;
        task_state_.can_cancel = false;
        task_state_.progress_phase = 0;
        task_state_.items_done = 0;
        task_state_.items_total = 0;
        task_state_.current_item.clear();
        task_state_.phase_text.clear();
        task_state_.target_path.clear();
        task_state_.has_toast = !toast.empty();
        task_state_.toast_is_error = is_error;
        task_state_.toast_text = toast;
        task_state_.toast_tick_ms = GetTickCount64();
        status_.is_building = false;
        if (!status_.is_ready || (dashboard_stats_.num_datasets == 0 && dashboard_stats_.num_files == 0 && status_.source_count == 0)) {
            status_.status_text = L"尚未添加索引源，点击右上角「设置」或直接拖入文件夹";
        } else {
            status_.status_text = status_.is_watching ? L"实时监听中" : L"索引就绪";
        }
    }
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_TASK_UPDATE, 0, 0);
}

void CoreHost::open_engine_internal(const std::wstring& index_path) {
    close_engine_internal();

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
        status_.abi_version = gs_get_abi_version();
        status_.status_text = L"打开引擎失败：" + utf8_to_wide(gs_status_to_string(st));
        if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_STATUS_READY, 0, 0);
        return;
    }

    refresh_sources_internal();
    refresh_dashboard_internal(true);

    if (gs_source_count(engine_) > 0) {
        gs_watch_start(engine_);
        refresh_dashboard_internal(true);
    }
}

void CoreHost::close_engine_internal() {
    if (engine_) {
        gs_watch_stop(engine_);
        gs_engine_close(engine_);
        engine_ = nullptr;
    }
}

void CoreHost::refresh_sources_internal(const std::wstring& busy_path) {
    if (!engine_) return;
    std::vector<SourceEntryUi> list;
    const uint32_t cnt = gs_source_count(engine_);
    list.reserve(cnt);
    char buf[1024]{};
    for (uint32_t i = 0; i < cnt; ++i) {
        if (gs_source_get(engine_, i, buf, sizeof(buf)) == GS_OK) {
            SourceEntryUi se;
            se.path = utf8_to_wide(buf);
            se.display_name = leaf_name(se.path);
            DWORD attrs = GetFileAttributesW(se.path.c_str());
            se.is_online = (attrs != INVALID_FILE_ATTRIBUTES);
            se.is_directory = se.is_online ? ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) : true;
            se.is_busy = (!busy_path.empty() && _wcsicmp(se.path.c_str(), busy_path.c_str()) == 0);
            list.push_back(std::move(se));
        }
    }
    std::lock_guard<std::mutex> lk(state_mutex_);
    sources_ = std::move(list);
    status_.source_count = cnt;
}

void CoreHost::execute_maint_internal(const MaintTask& task) {
    if (task.op == MaintOp::PollStats) {
        poll_queued_.store(false, std::memory_order_release);
    }
    if (!engine_ && task.op != MaintOp::Repair) return;

    auto get_last_err = [&]() -> std::wstring {
        if (!engine_) return L"";
        char ebuf[512]{};
        if (gs_engine_get_last_error(engine_, ebuf, sizeof(ebuf)) == GS_OK && ebuf[0] != '\0') {
            return utf8_to_wide(ebuf);
        }
        return L"";
    };

    auto t0 = std::chrono::steady_clock::now();
    gs_dashboard_stats before{};
    before.struct_size = sizeof(before);
    if (engine_) gs_engine_get_dashboard_stats(engine_, &before);

    switch (task.op) {
        case MaintOp::AddSource: {
            DWORD attrs = GetFileAttributesW(task.path.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) {
                set_task_done(L"无法访问路径：" + task.path, true);
                return;
            }

            const uint32_t prev_src_cnt = gs_source_count(engine_);
            const bool use_full_build = (prev_src_cnt == 0 ||
                (before.num_datasets == 0 && before.num_files == 0 && before.num_containers == 0));

            set_task_busy(
                use_full_build ? L"正在扫描并解析地理资产与文件" : L"正在增量合并新数据源至索引",
                task.path,
                use_full_build);

            std::string p_u8 = wide_to_utf8(task.path);
            gs_status st_add = gs_source_add(engine_, p_u8.c_str());
            if (st_add != GS_OK) {
                set_task_done(L"添加源失败：" + utf8_to_wide(gs_status_to_string(st_add)), true);
                return;
            }
            refresh_sources_internal(task.path);

            gs_status st = GS_OK;
            if (use_full_build) {
                if (build_cancel_token_) gs_cancel_token_reset(build_cancel_token_);
                gs_build_options bo{};
                bo.struct_size = sizeof(bo);
                bo.abi_version = GS_ABI_VERSION;
                bo.target_path = p_u8.c_str();
                bo.use_mft_enum = GS_FALSE;
                bo.extract_aliases = GS_TRUE;
                auto prog_cb = [](uint32_t phase, uint64_t done, uint64_t total, const char* path, void* ud) {
                    static_cast<CoreHost*>(ud)->on_build_progress(phase, done, total, path);
                };
                st = gs_index_build_v2(engine_, &bo, prog_cb, this, build_cancel_token_);
            } else {
                st = gs_index_update(engine_);
            }

            if (st == GS_CANCELLED) {
                gs_source_remove(engine_, p_u8.c_str());
                refresh_sources_internal();
                refresh_dashboard_internal(true);
                set_task_done(L"已取消索引构建（原有索引已安全保留）", false);
            } else if (st == GS_OK) {
                gs_watch_start(engine_);
                refresh_sources_internal();
                refresh_dashboard_internal(true);

                gs_dashboard_stats after = get_dashboard_stats();
                double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                int64_t dc = static_cast<int64_t>(after.num_containers) - static_cast<int64_t>(before.num_containers);
                int64_t dd = static_cast<int64_t>(after.num_datasets) - static_cast<int64_t>(before.num_datasets);
                int64_t df = static_cast<int64_t>(after.num_files) - static_cast<int64_t>(before.num_files);

                set_task_done(
                    L"已读取「" + leaf_name(task.path) + L"」· 容器 " + format_signed_delta(dc) +
                    L" / 图层 " + format_signed_delta(dd) + L" / 文件 " + format_signed_delta(df) +
                    L" · 用时 " + format_duration(sec),
                    false);
            } else {
                refresh_sources_internal();
                std::wstring err = get_last_err();
                set_task_done(L"索引失败：" + (err.empty() ? utf8_to_wide(gs_status_to_string(st)) : err), true);
            }
            break;
        }
        case MaintOp::RemoveSource: {
            set_task_busy(L"正在移除数据源并同步索引", task.path, false);
            std::string p_u8 = wide_to_utf8(task.path);
            gs_status st_rm = gs_source_remove(engine_, p_u8.c_str());
            if (st_rm != GS_OK) {
                set_task_done(L"移除源失败：" + utf8_to_wide(gs_status_to_string(st_rm)), true);
                return;
            }
            gs_status st = gs_index_update(engine_);
            refresh_sources_internal();
            refresh_dashboard_internal(true);
            double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (st == GS_OK) {
                set_task_done(L"已移除「" + leaf_name(task.path) + L"」并完成索引同步 · 用时 " + format_duration(sec), false);
            } else {
                set_task_done(L"已移除源，但更新索引时出错：" + utf8_to_wide(gs_status_to_string(st)), true);
            }
            break;
        }
        case MaintOp::Update: {
            set_task_busy(L"正在增量更新全部索引源", L"", false);
            gs_status st = gs_index_update(engine_);
            refresh_sources_internal();
            refresh_dashboard_internal(true);
            double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (st == GS_OK) {
                gs_dashboard_stats after = get_dashboard_stats();
                int64_t dd = static_cast<int64_t>(after.num_datasets) - static_cast<int64_t>(before.num_datasets);
                int64_t df = static_cast<int64_t>(after.num_files) - static_cast<int64_t>(before.num_files);
                set_task_done(
                    L"增量更新完成 · 图层 " + format_signed_delta(dd) + L" / 文件 " + format_signed_delta(df) +
                    L" · 用时 " + format_duration(sec),
                    false);
            } else {
                set_task_done(L"更新失败：" + utf8_to_wide(gs_status_to_string(st)), true);
            }
            break;
        }
        case MaintOp::Compact: {
            set_task_busy(L"正在压缩与回收索引碎片", L"", false);
            gs_status st = gs_index_compact(engine_);
            refresh_dashboard_internal(true);
            double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            set_task_done(
                st == GS_OK ? (L"索引压缩优化完成 · 用时 " + format_duration(sec))
                            : (L"索引压缩失败：" + utf8_to_wide(gs_status_to_string(st))),
                st != GS_OK);
            break;
        }
        case MaintOp::Verify: {
            set_task_busy(L"正在执行 CRC 与结构完整性校验", L"", false);
            gs_verify_report vr{};
            vr.struct_size = sizeof(vr);
            gs_status st = gs_index_verify(engine_, &vr);
            wchar_t vbuf[256]{};
            if (st == GS_OK && vr.is_valid) {
                std::swprintf(vbuf, ARRAYSIZE(vbuf), L"校验通过 · 世代 %llu · 容器 %llu / 数据集 %llu · Slot %s",
                    static_cast<unsigned long long>(vr.generation),
                    static_cast<unsigned long long>(vr.checked_containers),
                    static_cast<unsigned long long>(vr.checked_datasets),
                    vr.active_superblock_slot == 0 ? L"A" : L"B");
            } else {
                std::wstring err = vr.error_details[0] ? utf8_to_wide(vr.error_details) : utf8_to_wide(gs_status_to_string(st));
                std::swprintf(vbuf, ARRAYSIZE(vbuf), L"校验异常：%s", err.c_str());
            }
            {
                std::lock_guard<std::mutex> lk(state_mutex_);
                status_.verify_summary = vbuf;
            }
            refresh_dashboard_internal(true);
            set_task_done(vbuf, !(st == GS_OK && vr.is_valid));
            break;
        }
        case MaintOp::Repair: {
            set_task_busy(L"正在离线修复索引文件", index_path_, false);
            close_engine_internal();
            std::wstring repaired = index_path_ + L".repaired";
            std::string in_u8 = wide_to_utf8(index_path_);
            std::string out_u8 = wide_to_utf8(repaired);
            gs_status st = gs_index_repair(in_u8.c_str(), out_u8.c_str());
            bool move_ok = true;
            if (st == GS_OK) {
                move_ok = (MoveFileExW(repaired.c_str(), index_path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE);
            }
            open_engine_internal(index_path_);
            if (st == GS_OK && move_ok) {
                set_task_done(L"索引修复完成并已重新挂载", false);
            } else if (st == GS_OK && !move_ok) {
                set_task_done(L"索引已修复，但替换原文件失败（可能被占用）", true);
            } else {
                set_task_done(L"索引修复失败：" + utf8_to_wide(gs_status_to_string(st)), true);
            }
            break;
        }
        case MaintOp::SetWatching: {
            bool enable = (task.param != 0);
            gs_status st = enable ? gs_watch_start(engine_) : gs_watch_stop(engine_);
            refresh_dashboard_internal(true);
            if (st == GS_OK) {
                set_task_done(enable ? L"已开启实时 USN 监听" : L"已暂停实时监听", false);
            } else {
                set_task_done((enable ? L"开启监听失败：" : L"停止监听失败：") + utf8_to_wide(gs_status_to_string(st)), true);
            }
            break;
        }
        case MaintOp::RefreshDashboard:
            refresh_sources_internal();
            refresh_dashboard_internal(false);
            break;
        case MaintOp::RefreshDiagnostics:
            refresh_sources_internal();
            refresh_dashboard_internal(true);
            break;
        case MaintOp::PollStats:
            refresh_dashboard_internal(false);
            break;
        case MaintOp::BrowseContainers:
            browse_containers_internal();
            break;
        case MaintOp::BrowseDatasets:
            browse_datasets_internal(static_cast<GeomFilter>(task.param));
            break;
    }
}

void CoreHost::browse_containers_internal() {
    if (!engine_) return;
    auto snap = std::make_shared<BrowseSnapshot>();
    snap->is_containers = true;
    snap->title = L"全部 GIS 容器浏览";
    uint32_t cnt = gs_engine_get_container_count(engine_);
    uint32_t cap = std::min<uint32_t>(cnt, kMaxBrowseItems);
    snap->total_available = cnt;
    snap->rows.reserve(cap);
    for (uint32_t i = 0; i < cap; ++i) {
        gs_container_item ci{};
        ci.struct_size = sizeof(ci);
        if (gs_engine_get_container(engine_, i, &ci) == GS_OK) {
            UiAssetRow row;
            row.kind = GS_ASSET_GIS_CONTAINER;
            row.container_type = ci.container_type;
            row.container_id = ci.container_id;
            if (ci.container_path && ci.container_path_len > 0) {
                row.full_path = utf8_to_wide(std::string_view(ci.container_path, ci.container_path_len));
                row.display_name = leaf_name(row.full_path);
            }
            row.secondary_name = std::to_wstring(ci.dataset_count) + L" 个数据集";
            row.dataset_geometry = ci.dataset_count;
            // Single Win32 disk stat call per container (avoids double GetFileAttributes latency).
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (!row.full_path.empty() && GetFileAttributesExW(row.full_path.c_str(), GetFileExInfoStandard, &fad)) {
                row.modified_time = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
            }
            row.size_text = format_bytes(row.file_size);
            row.time_text = format_filetime(row.modified_time);
            snap->rows.push_back(std::move(row));
        }
    }
    browse_snapshot_.store(std::shared_ptr<const BrowseSnapshot>(snap), std::memory_order_release);
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_BROWSE_READY, 0, 0);
}

void CoreHost::browse_datasets_internal(GeomFilter geom) {
    if (!engine_) return;
    auto snap = std::make_shared<BrowseSnapshot>();
    snap->is_containers = false;
    snap->geom_filter = geom;
    switch (geom) {
        case GeomFilter::Polygon:  snap->title = L"面图层 (Polygon) 浏览"; break;
        case GeomFilter::Polyline: snap->title = L"线图层 (Polyline) 浏览"; break;
        case GeomFilter::Point:    snap->title = L"点图层 (Point) 浏览"; break;
        case GeomFilter::Table:    snap->title = L"属性表 (Table) 浏览"; break;
        default:                   snap->title = L"全部矢量/表数据集浏览"; break;
    }

    gs_dashboard_stats ds = get_dashboard_stats();
    switch (geom) {
        case GeomFilter::Polygon:  snap->total_available = static_cast<uint32_t>(std::min<uint64_t>(ds.geom_counts[GS_GEOM_POLYGON], UINT32_MAX)); break;
        case GeomFilter::Polyline: snap->total_available = static_cast<uint32_t>(std::min<uint64_t>(ds.geom_counts[GS_GEOM_POLYLINE], UINT32_MAX)); break;
        case GeomFilter::Point:    snap->total_available = static_cast<uint32_t>(std::min<uint64_t>(ds.geom_counts[GS_GEOM_POINT] + ds.geom_counts[GS_GEOM_MULTIPOINT], UINT32_MAX)); break;
        case GeomFilter::Table:    snap->total_available = static_cast<uint32_t>(std::min<uint64_t>(ds.geom_counts[GS_GEOM_TABLE], UINT32_MAX)); break;
        default:                   snap->total_available = static_cast<uint32_t>(std::min<uint64_t>(ds.num_datasets, UINT32_MAX)); break;
    }

    uint32_t c_cnt = gs_engine_get_container_count(engine_);
    std::vector<std::wstring> container_paths;
    std::vector<gs_container_type> container_types;
    container_paths.resize(c_cnt);
    container_types.resize(c_cnt, GS_CONTAINER_SHAPEFILE);
    for (uint32_t i = 0; i < c_cnt; ++i) {
        gs_container_item ci{};
        ci.struct_size = sizeof(ci);
        if (gs_engine_get_container(engine_, i, &ci) == GS_OK && ci.container_id < c_cnt) {
            if (ci.container_path && ci.container_path_len > 0) {
                container_paths[ci.container_id] = utf8_to_wide(std::string_view(ci.container_path, ci.container_path_len));
            }
            container_types[ci.container_id] = ci.container_type;
        }
    }

    uint32_t d_cnt = gs_engine_get_dataset_count(engine_);
    snap->rows.reserve(std::min<uint32_t>(d_cnt, 1000u));
    for (uint32_t i = 0; i < d_cnt && snap->rows.size() < kMaxBrowseItems; ++i) {
        gs_dataset_item di{};
        di.struct_size = sizeof(di);
        if (gs_engine_get_dataset(engine_, i, &di) != GS_OK) continue;

        gs_dataset_metadata meta{};
        meta.struct_size = sizeof(meta);
        gs_geometry_type g = GS_GEOM_UNKNOWN;
        if (gs_engine_get_dataset_metadata(engine_, di.dataset_id, &meta) == GS_OK) {
            g = meta.geometry_type;
        }
        bool keep = true;
        if (geom == GeomFilter::Polygon)       keep = (g == GS_GEOM_POLYGON);
        else if (geom == GeomFilter::Polyline) keep = (g == GS_GEOM_POLYLINE);
        else if (geom == GeomFilter::Point)    keep = (g == GS_GEOM_POINT || g == GS_GEOM_MULTIPOINT);
        else if (geom == GeomFilter::Table)    keep = (g == GS_GEOM_TABLE);
        if (!keep) continue;

        UiAssetRow row;
        row.kind = GS_ASSET_GIS_DATASET;
        row.dataset_id = di.dataset_id;
        row.container_id = di.container_id;
        row.dataset_geometry = static_cast<uint32_t>(g);
        if (di.container_id < c_cnt) {
            row.container_type = container_types[di.container_id];
            row.full_path = container_paths[di.container_id];
        }
        std::wstring phys = (di.physical_name && di.physical_name_len > 0)
            ? utf8_to_wide(std::string_view(di.physical_name, di.physical_name_len)) : L"";
        std::wstring alias = (di.dataset_alias && di.dataset_alias_len > 0)
            ? utf8_to_wide(std::string_view(di.dataset_alias, di.dataset_alias_len)) : L"";
        row.display_name = alias.empty() ? phys : alias;
        row.secondary_name = phys;
        row.file_size = meta.file_size_bytes;
        row.modified_time = meta.modified_time;
        row.size_text = format_bytes(row.file_size);
        row.time_text = format_filetime(row.modified_time);
        snap->rows.push_back(std::move(row));
    }
    if (snap->total_available < static_cast<uint32_t>(snap->rows.size())) {
        snap->total_available = static_cast<uint32_t>(snap->rows.size());
    }
    browse_snapshot_.store(std::shared_ptr<const BrowseSnapshot>(snap), std::memory_order_release);
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_BROWSE_READY, 0, 0);
}

void CoreHost::refresh_dashboard_internal(bool build_diagnostics) {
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

    const uint32_t abi = gs_get_abi_version();
    std::wstring diag_text;
    if (build_diagnostics) {
        gs_search_diagnostics sd{};
        sd.struct_size = sizeof(sd);
        gs_engine_get_search_diagnostics(engine_, &sd);
        wchar_t dbuf[1024]{};
        std::swprintf(dbuf, ARRAYSIZE(dbuf),
            L"Core ABI 版本: %s (0x%08X)\r\n"
            L"引擎状态: %s | 实时监听: %s\r\n"
            L"索引路径: %s\r\n"
            L"索引体积: GIX %s | Files %s\r\n"
            L"已注册数据源: %u 个\r\n"
            L"资产规模: %llu 容器 / %llu 数据集 / %llu 文件 / %llu 目录\r\n"
            L"智能词典: v%s (%u 概念 / %u 词条)\r\n"
            L"拼音衍生键: %u 条 | 模糊纠错: %s",
            format_abi_version(abi).c_str(), abi,
            es.state == 1 ? L"Ready" : L"Other",
            es.is_watching ? L"运行中" : L"已暂停",
            index_path_.c_str(),
            format_bytes_short(es.gix_file_size).c_str(),
            format_bytes_short(es.files_file_size).c_str(),
            src_cnt,
            static_cast<unsigned long long>(ds.num_containers),
            static_cast<unsigned long long>(ds.num_datasets),
            static_cast<unsigned long long>(ds.num_files),
            static_cast<unsigned long long>(ds.num_directories),
            utf8_to_wide(sd.dictionary_version).c_str(),
            sd.dictionary_concept_count,
            sd.dictionary_term_count,
            sd.pinyin_key_count,
            sd.fuzzy_enabled ? L"启用" : L"禁用");
        diag_text = dbuf;
    }

    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        status_.is_open = true;
        status_.abi_version = abi;
        status_.index_path = index_path_;
        status_.source_count = src_cnt;
        status_.source_summary = std::move(src_summary);
        if (st_es == GS_OK) {
            status_.is_ready = (es.state == 1);
            status_.is_watching = (es.is_watching == GS_TRUE);
            status_.num_containers = es.num_containers;
            status_.num_datasets = es.num_datasets;
            status_.num_files = es.num_files;
            status_.num_directories = es.num_directories;
            status_.gix_file_size = es.gix_file_size;
            status_.files_file_size = es.files_file_size;
        }
        if (st_ds == GS_OK) {
            dashboard_stats_ = ds;
        }
        if (!diag_text.empty()) {
            status_.diagnostics_text = std::move(diag_text);
        }
        if (!status_.is_building) {
            if (!status_.is_ready || (ds.num_datasets == 0 && ds.num_files == 0 && src_cnt == 0)) {
                status_.status_text = L"尚未添加索引源，点击右上角「设置」或直接拖入文件夹";
            } else {
                status_.status_text = status_.is_watching ? L"实时监听中" : L"索引就绪（监听已暂停）";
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
    if (notify_hwnd_) PostMessageW(notify_hwnd_, WM_APP_METADATA_READY, static_cast<WPARAM>(dataset_id), 0);
}

void CoreHost::execute_search_internal(const PendingSearch& req) {
    if (!engine_) return;
    HWND target = req.target_hwnd ? req.target_hwnd : notify_hwnd_;
    const bool is_hud = (req.channel == SearchChannel::Hud);
    auto& latest_seq = is_hud ? latest_hud_seq_ : latest_main_seq_;
    auto& snap_slot = is_hud ? hud_results_snapshot_ : results_snapshot_;
    gs_cancel_token* token = is_hud ? hud_cancel_token_ : cancel_token_;

    if (req.query.empty()) {
        auto empty_snap = std::make_shared<ResultSnapshot>();
        empty_snap->seq = req.seq;
        snap_slot.store(std::shared_ptr<const ResultSnapshot>(empty_snap), std::memory_order_release);
        if (target) PostMessageW(target, WM_APP_RESULTS_READY, static_cast<WPARAM>(req.seq), static_cast<LPARAM>(req.channel));
        return;
    }

    if (req.seq < latest_seq.load(std::memory_order_relaxed)) return;
    if (token) gs_cancel_token_reset(token);

    std::string q_u8 = wide_to_utf8(req.query);
    gs_asset_search_options opts{};
    opts.struct_size = sizeof(gs_asset_search_options);
    opts.asset_kind_mask = req.kind_mask;
    opts.limit = req.limit;
    opts.flags = req.flags;

    auto t0 = std::chrono::steady_clock::now();
    gs_asset_results* res = nullptr;
    gs_status st = gs_asset_search_v2(engine_, q_u8.data(), q_u8.size(), &opts, token, &res);
    auto t1 = std::chrono::steady_clock::now();

    if (st == GS_CANCELLED || req.seq < latest_seq.load(std::memory_order_relaxed)) {
        gs_asset_results_free(res);
        return;
    }

    auto snap = std::make_shared<ResultSnapshot>();
    snap->seq = req.seq;
    snap->query = req.query;
    snap->elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    if (st == GS_OK && res) {
        const uint32_t count = gs_asset_results_count(res);
        snap->total_matched = gs_asset_results_total_count(res);
        snap->strong_count = gs_asset_results_strong_count(res);
        snap->was_fuzzy = (gs_asset_results_was_fuzzy(res) == GS_TRUE);
        if (const char* sugg = gs_asset_results_get_suggested_query(res); sugg && sugg[0] != '\0') {
            snap->suggested_query = utf8_to_wide(sugg);
        }
        snap->rows.reserve(count);

        char ebuf[256]{};
        for (uint32_t i = 0; i < count; ++i) {
            gs_asset_item it{};
            it.struct_size = sizeof(gs_asset_item);
            if (gs_asset_results_get(res, i, &it) == GS_OK) {
                UiAssetRow row;
                row.kind = it.asset_kind;
                row.container_type = it.container_type;
                row.dataset_geometry = it.dataset_geometry;
                row.file_class = it.file_class;
                row.match_field = it.match_field;
                row.dataset_id = it.dataset_id;
                row.container_id = it.container_id;
                row.file_size = it.file_size;
                row.modified_time = it.modified_time;
                row.match_score = it.match_score;
                if (it.display_name && it.display_name_len > 0)
                    row.display_name = utf8_to_wide(std::string_view(it.display_name, it.display_name_len));
                if (it.secondary_name && it.secondary_name_len > 0)
                    row.secondary_name = utf8_to_wide(std::string_view(it.secondary_name, it.secondary_name_len));
                if (it.full_path && it.full_path_len > 0)
                    row.full_path = utf8_to_wide(std::string_view(it.full_path, it.full_path_len));
                if (!is_hud && gs_asset_results_get_explain(res, i, ebuf, sizeof(ebuf)) == GS_OK && ebuf[0] != '\0') {
                    row.explain_text = utf8_to_wide(ebuf);
                }
                row.size_text = format_bytes(row.file_size);
                row.time_text = format_filetime(row.modified_time);
                snap->rows.push_back(std::move(row));
            }
        }
        gs_asset_results_free(res);
    }

    if (req.seq < latest_seq.load(std::memory_order_relaxed)) return;
    snap_slot.store(std::shared_ptr<const ResultSnapshot>(snap), std::memory_order_release);
    if (target) PostMessageW(target, WM_APP_RESULTS_READY, static_cast<WPARAM>(req.seq), static_cast<LPARAM>(req.channel));
}

void CoreHost::worker_loop() {
    open_engine_internal(index_path_);

    while (!stop_flag_.load(std::memory_order_acquire)) {
        bool do_maint = false;
        MaintTask mt{};
        size_t q_rem = 0;
        bool do_metadata = false;
        uint32_t meta_id = UINT32_MAX;
        bool do_search = false;
        PendingSearch search_req{};

        {
            std::unique_lock<std::mutex> lk(queue_mutex_);
            queue_cv_.wait(lk, [this]() {
                return stop_flag_.load(std::memory_order_acquire)
                    || !maint_queue_.empty()
                    || has_pending_metadata_
                    || has_pending_hud_search_
                    || has_pending_main_search_;
            });

            if (stop_flag_.load(std::memory_order_acquire)) break;

            if (!maint_queue_.empty()) {
                do_maint = true;
                mt = std::move(maint_queue_.front());
                maint_queue_.pop_front();
                q_rem = maint_queue_.size();
            } else if (has_pending_metadata_) {
                do_metadata = true;
                meta_id = pending_metadata_id_;
                has_pending_metadata_ = false;
            } else if (has_pending_hud_search_) {
                do_search = true;
                search_req = std::move(pending_hud_search_);
                has_pending_hud_search_ = false;
            } else if (has_pending_main_search_) {
                do_search = true;
                search_req = std::move(pending_main_search_);
                has_pending_main_search_ = false;
            }
        }

        if (do_maint) {
            {
                std::lock_guard<std::mutex> lk(state_mutex_);
                task_state_.queued_count = q_rem;
            }
            execute_maint_internal(mt);
        } else if (do_metadata) {
            fetch_metadata_internal(meta_id);
        } else if (do_search) {
            execute_search_internal(search_req);
        }
    }

    close_engine_internal();
}

} // namespace gsnative
