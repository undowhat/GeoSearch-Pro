#include "SettingsView.h"

#include "../app/Formatters.h"
#include "../resource.h"
#include "../ui/UiPrimitives.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>

#ifndef GS_APP_VERSION_MAJOR
#define GS_APP_VERSION_MAJOR 0
#define GS_APP_VERSION_MINOR 8
#define GS_APP_VERSION_PATCH 2
#endif

namespace gsnative {

namespace {
constexpr float kNavWidth = 196.0f;
} // namespace

void SettingsView::render(
    D2DContext& ctx,
    const ThemeTokens& theme,
    const AppSettings& settings,
    CoreHost* core,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    UINT dpi,
    float w,
    float content_top,
    float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    if (!rt || !brush) return;

    // Left navigation rail
    brush->SetColor(theme.surface_subtle);
    rt->FillRectangle(D2D1::RectF(0.0f, kHeaderH, kNavWidth, bottom), brush);
    brush->SetColor(theme.line);
    rt->DrawLine(D2D1::Point2F(0.0f, kHeaderH), D2D1::Point2F(w, kHeaderH), brush, 1.0f);
    rt->DrawLine(D2D1::Point2F(kNavWidth, kHeaderH), D2D1::Point2F(kNavWidth, bottom), brush, 1.0f);

    static constexpr const wchar_t* kTabs[] = {L"索引源管理", L"索引维护", L"搜索与筛选", L"常规与外观", L"诊断信息", L"关于"};
    float ny = kHeaderH + 18.0f;
    for (int i = 0; i < 6; ++i) {
        D2D1_RECT_F tr = D2D1::RectF(12.0f, ny, kNavWidth - 12.0f, ny + 38.0f);
        hit_rects.push_back({tr, kNavBase + i, 0, true});
        bool active = (static_cast<int>(state.settings_tab) == i);
        bool hov = (state.hovered_btn == kNavBase + i);
        if (active) {
            brush->SetColor(theme.accent_soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
            brush->SetColor(theme.accent);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 2.0f, tr.top + 9.0f, tr.left + 5.5f, tr.bottom - 9.0f), 2.0f, 2.0f), brush);
            brush->SetColor(theme.accent);
        } else {
            if (hov) {
                brush->SetColor(theme.hover);
                rt->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
            }
            brush->SetColor(theme.text);
        }
        rt->DrawTextW(kTabs[i], static_cast<UINT32>(std::wcslen(kTabs[i])), active ? ctx.fmt_body_bold() : ctx.fmt_body(),
            D2D1::RectF(tr.left + 16.0f, tr.top, tr.right - 10.0f, tr.bottom), brush);
        ny += 44.0f;
    }

    const float rx = kNavWidth + 28.0f;
    const float rw = std::min(std::max(360.0f, w - kNavWidth - 56.0f), 760.0f);
    state.last_settings_left = kNavWidth;
    state.last_settings_top = content_top;
    state.last_settings_bottom = bottom;

    rt->PushAxisAlignedClip(D2D1::RectF(kNavWidth, content_top, w, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    switch (state.settings_tab) {
        case kTabSources:     draw_sources(ctx, theme, core, state, hit_rects, rx, content_top, rw, bottom); break;
        case kTabMaintenance: draw_maintenance(ctx, theme, core, state, hit_rects, rx, content_top, rw, bottom); break;
        case kTabSearch:      draw_search(ctx, theme, settings, state, hit_rects, rx, content_top, rw, bottom); break;
        case kTabGeneral:     draw_general(ctx, theme, settings, state, hit_rects, rx, content_top, rw, bottom); break;
        case kTabDiagnostics: draw_diagnostics(ctx, theme, core, state, hit_rects, rx, content_top, rw, bottom); break;
        case kTabAbout:       draw_about(ctx, theme, core, state, hit_rects, dpi, rx, content_top, rw, bottom); break;
    }
    rt->PopAxisAlignedClip();

    state.settings_scroll.draw(rt, brush, theme, w - 2.0f, content_top, bottom);
}

void SettingsView::draw_sources(
    D2DContext& ctx, const ThemeTokens& theme, CoreHost* core,
    UiState& state, std::vector<HitRect>& hit_rects,
    float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto srcs = core ? core->get_sources() : std::vector<SourceEntryUi>{};
    const float view_h = std::max(1.0f, bottom - top);
    const float total_h = srcs.empty() ? 220.0f : (82.0f + static_cast<float>(srcs.size()) * 78.0f + 16.0f);
    state.settings_scroll.update_bounds(total_h, view_h);

    float y = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id, int payload) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, payload, true});
        }
    };

    brush->SetColor(theme.text);
    const wchar_t* t = L"数据源管理";
    rt->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), ctx.fmt_title(), D2D1::RectF(x, y, x + 200.0f, y + 30.0f), brush);

    D2D1_RECT_F upd_r  = D2D1::RectF(x + w - 84.0f, y, x + w, y + 32.0f);
    D2D1_RECT_F file_r = D2D1::RectF(upd_r.left - 96.0f, y, upd_r.left - 8.0f, y + 32.0f);
    D2D1_RECT_F dir_r  = D2D1::RectF(file_r.left - 114.0f, y, file_r.left - 8.0f, y + 32.0f);
    push_hit(dir_r,  kBtnSrcAddFolder, 0);
    push_hit(file_r, kBtnSrcAddFile,   0);
    push_hit(upd_r,  kBtnSrcUpdateAll, 0);
    draw_accent_button(rt, brush, theme, dir_r, L"+ 添加文件夹",
        state.hovered_btn == kBtnSrcAddFolder, state.pressed_btn == kBtnSrcAddFolder, false, ctx.fmt_center());
    draw_rounded_button(rt, brush, theme, file_r, L"+ 添加文件",
        {false, state.hovered_btn == kBtnSrcAddFile, state.pressed_btn == kBtnSrcAddFile, false, false}, ctx.fmt_center());
    draw_rounded_button(rt, brush, theme, upd_r, L"全部更新",
        {false, state.hovered_btn == kBtnSrcUpdateAll, state.pressed_btn == kBtnSrcUpdateAll, false, false}, ctx.fmt_center());

    brush->SetColor(theme.muted);
    std::wstring sub = L"已配置 " + std::to_wstring(srcs.size()) + L" 个索引源 · 支持直接将文件夹、.gdb、.shp 或 .mdb 拖入本窗口";
    rt->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), ctx.fmt_small(), D2D1::RectF(x, y + 32.0f, x + w, y + 52.0f), brush);

    float cy = y + 66.0f;
    if (srcs.empty()) {
        D2D1_RECT_F er = D2D1::RectF(x, cy, x + w, cy + 120.0f);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(theme.muted);
        const wchar_t* em = L"暂未添加任何数据源，点击右上角「+ 添加文件夹」或拖入目录开始索引";
        rt->DrawTextW(em, static_cast<UINT32>(std::wcslen(em)), ctx.fmt_center(), er, brush);
        return;
    }

    for (size_t i = 0; i < srcs.size(); ++i) {
        const auto& s = srcs[i];
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 68.0f);
        if (cr.bottom >= top && cr.top <= bottom) {
            brush->SetColor(theme.card);
            rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
            brush->SetColor(theme.card_border);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);

            D2D1_COLOR_F dot = s.is_busy ? theme.accent : (s.is_online ? theme.success : theme.warning);
            brush->SetColor(dot);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cr.left + 20.0f, cr.top + 34.0f), 4.5f, 4.5f), brush);

            const bool confirming = state.pending_confirm.matches(kBtnSrcRemoveBase, static_cast<int>(i));
            const float rm_w = confirming ? 84.0f : 56.0f;
            D2D1_RECT_F rm_r   = D2D1::RectF(cr.right - 14.0f - rm_w, cr.top + 19.0f, cr.right - 14.0f, cr.top + 49.0f);
            D2D1_RECT_F open_r = D2D1::RectF(rm_r.left - 70.0f, cr.top + 19.0f, rm_r.left - 8.0f, cr.top + 49.0f);

            brush->SetColor(theme.text);
            rt->DrawTextW(s.display_name.c_str(), static_cast<UINT32>(s.display_name.size()), ctx.fmt_body_bold(),
                D2D1::RectF(cr.left + 36.0f, cr.top + 12.0f, open_r.left - 12.0f, cr.top + 34.0f), brush);

            std::wstring status_label = s.is_busy ? L"索引中" : (s.is_online ? L"在线" : L"离线/不可访问");
            std::wstring detail = status_label + L"  ·  " + s.path;
            brush->SetColor(theme.muted);
            rt->DrawTextW(detail.c_str(), static_cast<UINT32>(detail.size()), ctx.fmt_small(),
                D2D1::RectF(cr.left + 36.0f, cr.top + 34.0f, open_r.left - 12.0f, cr.top + 56.0f), brush);

            push_hit(open_r, kBtnSrcOpenBase, static_cast<int>(i));
            push_hit(rm_r,   kBtnSrcRemoveBase, static_cast<int>(i));
            draw_rounded_button(rt, brush, theme, open_r, L"定位",
                {false, state.hovered_btn == kBtnSrcOpenBase && state.hovered_payload == static_cast<int>(i),
                 state.pressed_btn == kBtnSrcOpenBase && state.pressed_payload == static_cast<int>(i), false, false},
                ctx.fmt_center());
            draw_rounded_button(rt, brush, theme, rm_r, confirming ? L"确认移除?" : L"移除",
                {false, state.hovered_btn == kBtnSrcRemoveBase && state.hovered_payload == static_cast<int>(i),
                 state.pressed_btn == kBtnSrcRemoveBase && state.pressed_payload == static_cast<int>(i), false, confirming},
                ctx.fmt_center());
        }
        cy += 78.0f;
    }
}

void SettingsView::draw_maintenance(
    D2DContext& ctx, const ThemeTokens& theme, CoreHost* core,
    UiState& state, std::vector<HitRect>& hit_rects,
    float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto st = core ? core->get_status() : EngineUiStatus{};
    const float view_h = std::max(1.0f, bottom - top);
    const bool has_verify = !st.verify_summary.empty();
    const float total_h = 58.0f + 5.0f * 78.0f + (has_verify ? 56.0f : 0.0f) + 86.0f;
    state.settings_scroll.update_bounds(total_h, view_h);

    float cy = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, 0, true});
        }
    };

    brush->SetColor(theme.text);
    const wchar_t* t = L"索引维护与修复";
    rt->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), ctx.fmt_title(), D2D1::RectF(x, cy, x + w, cy + 30.0f), brush);
    cy += 44.0f;

    // Live USN watcher toggle card
    {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 62.0f);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(theme.text);
        rt->DrawTextW(L"实时文件系统监听 (USN)", 16, ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 10.0f, cr.right - 80.0f, cr.top + 30.0f), brush);
        brush->SetColor(st.is_watching ? theme.success : theme.muted);
        const wchar_t* wdesc = st.is_watching ? L"运行中 · 自动捕捉新增/重命名/删除变更" : L"已暂停 · 仅手动更新时同步变更";
        rt->DrawTextW(wdesc, static_cast<UINT32>(std::wcslen(wdesc)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 32.0f, cr.right - 80.0f, cr.top + 52.0f), brush);
        push_hit(cr, kBtnToggleWatch);
        draw_toggle_switch(rt, brush, theme, D2D1::RectF(cr.right - 62.0f, cr.top + 20.0f, cr.right - 18.0f, cr.top + 42.0f), st.is_watching, false);
        cy += 72.0f;
    }

    struct MaintCard { int id; const wchar_t* title; const wchar_t* desc; const wchar_t* btn; };
    MaintCard cards[] = {
        {kBtnMaintUpdate,  L"增量更新索引",   L"扫描所有已配置数据源的变更并同步至索引",       L"立即更新"},
        {kBtnMaintCompact, L"压缩优化索引",   L"清理废弃段与碎片，降低磁盘占用与加载耗时",     L"开始压缩"},
        {kBtnMaintVerify,  L"完整性校验",     L"核对双 Superblock、Manifest 及 CRC32c 校验链", L"执行校验"},
        {kBtnMaintRepair,  L"离线修复索引",   L"遇到异常断电或损坏时重建可用索引副本",         L"尝试修复"}
    };
    for (const auto& c : cards) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 68.0f);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(theme.text);
        rt->DrawTextW(c.title, static_cast<UINT32>(std::wcslen(c.title)), ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 12.0f, cr.right - 126.0f, cr.top + 34.0f), brush);
        brush->SetColor(theme.muted);
        rt->DrawTextW(c.desc, static_cast<UINT32>(std::wcslen(c.desc)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 34.0f, cr.right - 126.0f, cr.top + 56.0f), brush);

        const bool confirming = (c.id == kBtnMaintRepair && state.pending_confirm.matches(kBtnMaintRepair, 0));
        D2D1_RECT_F br = D2D1::RectF(cr.right - 108.0f, cr.top + 18.0f, cr.right - 16.0f, cr.top + 50.0f);
        push_hit(br, c.id);
        draw_rounded_button(rt, brush, theme, br, confirming ? L"确认修复?" : c.btn,
            {false, state.hovered_btn == c.id, state.pressed_btn == c.id, false, confirming}, ctx.fmt_center());
        cy += 78.0f;
    }

    if (has_verify) {
        D2D1_RECT_F vr = D2D1::RectF(x, cy, x + w, cy + 44.0f);
        const bool is_err = (st.verify_summary.find(L"异常") != std::wstring::npos);
        brush->SetColor(is_err ? theme.danger_soft : theme.success_soft);
        rt->FillRoundedRectangle(D2D1::RoundedRect(vr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
        brush->SetColor(is_err ? theme.danger : theme.success);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(vr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush, 0.8f);
        rt->DrawTextW(st.verify_summary.c_str(), static_cast<UINT32>(st.verify_summary.size()), ctx.fmt_small(),
            D2D1::RectF(vr.left + 14.0f, vr.top, vr.right - 14.0f, vr.bottom), brush);
        cy += 54.0f;
    }

    D2D1_RECT_F pr = D2D1::RectF(x, cy + 4.0f, x + w, cy + 72.0f);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(pr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(pr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
    brush->SetColor(theme.muted);
    rt->DrawTextW(L"索引存储路径", 6, ctx.fmt_small(), D2D1::RectF(pr.left + 18.0f, pr.top + 12.0f, pr.right - 126.0f, pr.top + 30.0f), brush);
    brush->SetColor(theme.text);
    rt->DrawTextW(st.index_path.c_str(), static_cast<UINT32>(st.index_path.size()), ctx.fmt_body(),
        D2D1::RectF(pr.left + 18.0f, pr.top + 32.0f, pr.right - 126.0f, pr.top + 54.0f), brush);
    D2D1_RECT_F od = D2D1::RectF(pr.right - 108.0f, pr.top + 18.0f, pr.right - 16.0f, pr.top + 50.0f);
    push_hit(od, kBtnMaintOpenDir);
    draw_rounded_button(rt, brush, theme, od, L"打开目录",
        {false, state.hovered_btn == kBtnMaintOpenDir, state.pressed_btn == kBtnMaintOpenDir, false, false}, ctx.fmt_center());
}

void SettingsView::draw_search(
    D2DContext& ctx, const ThemeTokens& theme, const AppSettings& settings,
    UiState& state, std::vector<HitRect>& hit_rects,
    float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    const float view_h = std::max(1.0f, bottom - top);
    const float total_h = 54.0f + 5.0f * 66.0f + 72.0f + 98.0f + 20.0f;
    state.settings_scroll.update_bounds(total_h, view_h);

    float cy = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id, int payload) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, payload, true});
        }
    };

    brush->SetColor(theme.text);
    const wchar_t* t = L"搜索与智能能力";
    rt->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), ctx.fmt_title(), D2D1::RectF(x, cy, x + w, cy + 30.0f), brush);
    cy += 44.0f;

    struct ToggleRow { int id; const wchar_t* title; const wchar_t* desc; bool on; bool disabled; };
    const bool smart_off = !settings.smart_search;
    ToggleRow rows[] = {
        {kToggleSmart,    L"智能搜索总开关",         L"开启词典扩展、中文拼音及模糊纠错增强能力",       settings.smart_search, false},
        {kToggleDict,     L"领域词典同义词扩展",     L"自动关联国土/测绘标准简称与别名（如 图斑 ↔ DLTB）", settings.dict_expansion, smart_off},
        {kTogglePinyin,   L"中文拼音检索",           L"支持全拼与拼音首字母定位中文图层和文件",         settings.pinyin_search, smart_off},
        {kToggleFuzzy,    L"拼写容错与模糊恢复",     L"命中过少时启用带硬预算的编辑距离纠错",           settings.fuzzy_recovery, smart_off},
        {kToggleSidecars, L"显示 Shapefile 伴随文件", L"在搜索结果中展示 .dbf / .shx / .prj 等内部文件",  settings.show_internal_components, false}
    };
    for (const auto& r : rows) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 58.0f);
        brush->SetColor(r.disabled ? theme.surface_subtle : theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(r.disabled ? theme.line : theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(r.disabled ? theme.disabled_text : theme.text);
        rt->DrawTextW(r.title, static_cast<UINT32>(std::wcslen(r.title)), ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 8.0f, cr.right - 80.0f, cr.top + 28.0f), brush);
        brush->SetColor(r.disabled ? theme.disabled_text : theme.muted);
        rt->DrawTextW(r.desc, static_cast<UINT32>(std::wcslen(r.desc)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 29.0f, cr.right - 80.0f, cr.top + 49.0f), brush);

        if (!r.disabled) {
            push_hit(cr, r.id, 0);
        }
        draw_toggle_switch(rt, brush, theme, D2D1::RectF(cr.right - 62.0f, cr.top + 18.0f, cr.right - 18.0f, cr.top + 40.0f), r.on, r.disabled);
        cy += 66.0f;
    }

    // Default search scope (lens) selector
    D2D1_RECT_F sr = D2D1::RectF(x, cy + 4.0f, x + w, cy + 92.0f);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(L"启动默认搜索透镜", 8, ctx.fmt_body_bold(), D2D1::RectF(sr.left + 18.0f, sr.top + 10.0f, sr.right - 18.0f, sr.top + 32.0f), brush);
    struct ScopeOpt { int id; const wchar_t* label; float width; };
    ScopeOpt scopes[] = {
        {kChipAll,        L"全部",      56.0f},
        {kChipDatasets,   L"矢量图层",  74.0f},
        {kChipContainers, L"GIS 容器",  74.0f},
        {kChipGisFiles,   L"工程/影像", 80.0f},
        {kChipDocs,       L"文档/表格", 80.0f},
        {kChipOther,      L"脚本/其他", 80.0f}
    };
    float sx = sr.left + 18.0f;
    float sy = sr.top + 44.0f;
    for (const auto& sc : scopes) {
        if (sx + sc.width > sr.right - 18.0f) {
            sx = sr.left + 18.0f;
            sy += 34.0f;
        }
        D2D1_RECT_F br = D2D1::RectF(sx, sy, sx + sc.width, sy + 30.0f);
        push_hit(br, kDefaultScopeOpt, sc.id);
        draw_rounded_button(rt, brush, theme, br, sc.label,
            {settings.default_chip == sc.id,
             state.hovered_btn == kDefaultScopeOpt && state.hovered_payload == sc.id,
             state.pressed_btn == kDefaultScopeOpt && state.pressed_payload == sc.id,
             false, false},
            ctx.fmt_center());
        sx += sc.width + 8.0f;
    }
    cy += 102.0f;

    // Result limit selector
    D2D1_RECT_F lr = D2D1::RectF(x, cy, x + w, cy + 58.0f);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(lr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(lr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(L"单次返回上限", 6, ctx.fmt_body_bold(), D2D1::RectF(lr.left + 18.0f, lr.top, lr.left + 180.0f, lr.bottom), brush);
    int limits[] = {100, 250, 500, 1000};
    float bx = lr.right - 18.0f - (4 * 66.0f + 3 * 8.0f);
    for (int lim : limits) {
        D2D1_RECT_F br = D2D1::RectF(bx, lr.top + 14.0f, bx + 66.0f, lr.top + 44.0f);
        push_hit(br, kLimitOption, lim);
        wchar_t lbl[16]{};
        std::swprintf(lbl, ARRAYSIZE(lbl), L"%d", lim);
        draw_rounded_button(rt, brush, theme, br, lbl,
            {settings.result_limit == static_cast<uint32_t>(lim),
             state.hovered_btn == kLimitOption && state.hovered_payload == lim,
             state.pressed_btn == kLimitOption && state.pressed_payload == lim,
             false, false},
            ctx.fmt_center());
        bx += 74.0f;
    }
}

void SettingsView::draw_general(
    D2DContext& ctx, const ThemeTokens& theme, const AppSettings& settings,
    UiState& state, std::vector<HitRect>& hit_rects,
    float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    const float view_h = std::max(1.0f, bottom - top);
    const float total_h = 54.0f + 72.0f + 68.0f * 2.0f + (state.hotkey_conflict ? 96.0f : 72.0f) + 20.0f;
    state.settings_scroll.update_bounds(total_h, view_h);

    float cy = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id, int payload) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, payload, true});
        }
    };

    brush->SetColor(theme.text);
    const wchar_t* t = L"常规与外观";
    rt->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), ctx.fmt_title(), D2D1::RectF(x, cy, x + w, cy + 30.0f), brush);
    cy += 44.0f;

    // Theme selector
    D2D1_RECT_F tr = D2D1::RectF(x, cy, x + w, cy + 62.0f);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(tr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(L"界面主题", 4, ctx.fmt_body_bold(), D2D1::RectF(tr.left + 18.0f, tr.top, tr.left + 180.0f, tr.bottom), brush);
    struct ThemeOpt { ThemeMode mode; const wchar_t* label; };
    ThemeOpt topts[] = {{ThemeMode::System, L"跟随系统"}, {ThemeMode::Light, L"浅色"}, {ThemeMode::Dark, L"深色"}};
    float tx = tr.right - 18.0f - (3 * 76.0f + 2 * 8.0f);
    for (const auto& o : topts) {
        D2D1_RECT_F br = D2D1::RectF(tx, tr.top + 16.0f, tx + 76.0f, tr.top + 46.0f);
        push_hit(br, kThemeOpt, static_cast<int>(o.mode));
        draw_rounded_button(rt, brush, theme, br, o.label,
            {settings.theme_mode == o.mode,
             state.hovered_btn == kThemeOpt && state.hovered_payload == static_cast<int>(o.mode),
             state.pressed_btn == kThemeOpt && state.pressed_payload == static_cast<int>(o.mode),
             false, false},
            ctx.fmt_center());
        tx += 84.0f;
    }
    cy += 72.0f;

    struct GenToggle { int id; const wchar_t* title; const wchar_t* desc; bool on; };
    GenToggle gts[] = {
        {kToggleTray,      L"关闭时最小化到系统托盘", L"后台保持实时监听并支持快捷键秒唤起", settings.close_to_tray},
        {kToggleAutostart, L"开机自动启动",           L"随 Windows 登录静默就绪",             settings.startup_with_windows}
    };
    for (const auto& g : gts) {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + 58.0f);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(theme.text);
        rt->DrawTextW(g.title, static_cast<UINT32>(std::wcslen(g.title)), ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 8.0f, cr.right - 80.0f, cr.top + 28.0f), brush);
        brush->SetColor(theme.muted);
        rt->DrawTextW(g.desc, static_cast<UINT32>(std::wcslen(g.desc)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 18.0f, cr.top + 29.0f, cr.right - 80.0f, cr.top + 49.0f), brush);
        push_hit(cr, g.id, 0);
        draw_toggle_switch(rt, brush, theme, D2D1::RectF(cr.right - 62.0f, cr.top + 18.0f, cr.right - 18.0f, cr.top + 40.0f), g.on, false);
        cy += 68.0f;
    }

    // Hotkey selector with live conflict indicator
    const float hk_h = state.hotkey_conflict ? 82.0f : 62.0f;
    D2D1_RECT_F hr = D2D1::RectF(x, cy, x + w, cy + hk_h);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(state.hotkey_conflict ? theme.warning : theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(L"全局快速搜索快捷键", 9, ctx.fmt_body_bold(),
        D2D1::RectF(hr.left + 18.0f, hr.top + 10.0f, hr.left + 200.0f, hr.top + 46.0f), brush);
    if (state.hotkey_conflict) {
        brush->SetColor(theme.warning);
        const wchar_t* warn = L"⚠ 当前快捷键已被其他应用占用，请切换其他组合";
        rt->DrawTextW(warn, static_cast<UINT32>(std::wcslen(warn)), ctx.fmt_small(),
            D2D1::RectF(hr.left + 18.0f, hr.top + 50.0f, hr.right - 18.0f, hr.bottom - 10.0f), brush);
    }
    struct HkOpt { HotkeyMode mode; const wchar_t* label; };
    HkOpt hopts[] = {{HotkeyMode::CtrlShiftF, L"Ctrl+Shift+F"}, {HotkeyMode::AltSpace, L"Alt+Space"}};
    float hx = hr.right - 18.0f - (2 * 104.0f + 8.0f);
    for (const auto& o : hopts) {
        D2D1_RECT_F br = D2D1::RectF(hx, hr.top + 16.0f, hx + 104.0f, hr.top + 46.0f);
        push_hit(br, kHotkeyOpt, static_cast<int>(o.mode));
        draw_rounded_button(rt, brush, theme, br, o.label,
            {settings.hotkey_mode == o.mode,
             state.hovered_btn == kHotkeyOpt && state.hovered_payload == static_cast<int>(o.mode),
             state.pressed_btn == kHotkeyOpt && state.pressed_payload == static_cast<int>(o.mode),
             false, false},
            ctx.fmt_center());
        hx += 112.0f;
    }
}

void SettingsView::draw_diagnostics(
    D2DContext& ctx, const ThemeTokens& theme, CoreHost* core,
    UiState& state, std::vector<HitRect>& hit_rects,
    float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto* dw = ctx.dwrite_factory();
    auto st = core ? core->get_status() : EngineUiStatus{};
    std::wstring report = st.diagnostics_text.empty() ? L"正在收集诊断信息..." : st.diagnostics_text;

    const float view_h = std::max(1.0f, bottom - top);
    const float text_h = measure_text_height(dw, ctx.fmt_mono(), report, w - 36.0f);
    const float box_h = std::max(200.0f, text_h + 36.0f);
    const float total_h = 58.0f + box_h + 24.0f;
    state.settings_scroll.update_bounds(total_h, view_h);

    float cy = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, 0, true});
        }
    };

    brush->SetColor(theme.text);
    const wchar_t* t = L"诊断信息";
    rt->DrawTextW(t, static_cast<UINT32>(std::wcslen(t)), ctx.fmt_title(), D2D1::RectF(x, cy, x + 200.0f, cy + 30.0f), brush);

    D2D1_RECT_F cp_r = D2D1::RectF(x + w - 104.0f, cy, x + w, cy + 32.0f);
    D2D1_RECT_F rf_r = D2D1::RectF(cp_r.left - 80.0f, cy, cp_r.left - 8.0f, cy + 32.0f);
    push_hit(rf_r, kBtnDiagRefresh);
    push_hit(cp_r, kBtnDiagCopy);
    draw_rounded_button(rt, brush, theme, rf_r, L"刷新",
        {false, state.hovered_btn == kBtnDiagRefresh, state.pressed_btn == kBtnDiagRefresh, false, false}, ctx.fmt_center());
    draw_accent_button(rt, brush, theme, cp_r, L"复制报告",
        state.hovered_btn == kBtnDiagCopy, state.pressed_btn == kBtnDiagCopy, false, ctx.fmt_center());

    D2D1_RECT_F dr = D2D1::RectF(x, cy + 48.0f, x + w, cy + 48.0f + box_h);
    brush->SetColor(theme.card);
    rt->FillRoundedRectangle(D2D1::RoundedRect(dr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
    brush->SetColor(theme.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(dr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);

    brush->SetColor(theme.text);
    rt->DrawTextW(report.c_str(), static_cast<UINT32>(report.size()), ctx.fmt_mono(),
        D2D1::RectF(dr.left + 18.0f, dr.top + 16.0f, dr.right - 18.0f, dr.bottom - 16.0f), brush);
}

void SettingsView::draw_about(
    D2DContext& ctx, const ThemeTokens& theme, CoreHost* core,
    UiState& state, std::vector<HitRect>& hit_rects,
    UINT dpi, float x, float top, float w, float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto* dw = ctx.dwrite_factory();
    auto st = core ? core->get_status() : EngineUiStatus{};

    const float view_h = std::max(1.0f, bottom - top);
    const float app_card_h = 108.0f;
    const float repo_card_h = 92.0f;
    const float qr_card_h = 240.0f;
    const float total_h = 10.0f + 44.0f + app_card_h + 12.0f + repo_card_h + 12.0f + qr_card_h + 24.0f;
    state.settings_scroll.update_bounds(total_h, view_h);

    float cy = top + 10.0f - state.settings_scroll.scroll_y;
    auto push_hit = [&](const D2D1_RECT_F& r, int id) {
        if (r.bottom > top && r.top < bottom) {
            D2D1_RECT_F cl = D2D1::RectF(r.left, std::max(r.top, top), r.right, std::min(r.bottom, bottom));
            hit_rects.push_back({cl, id, 0, true});
        }
    };

    // Heading
    brush->SetColor(theme.text);
    const wchar_t* heading = L"关于 Geo Search";
    rt->DrawTextW(heading, static_cast<UINT32>(std::wcslen(heading)), ctx.fmt_title(),
        D2D1::RectF(x, cy, x + w, cy + 30.0f), brush);
    cy += 44.0f;

    // ── Card 1: App identity & version info ──
    {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + app_card_h);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);

        const float icon_sz = 52.0f;
        D2D1_RECT_F icon_r = D2D1::RectF(cr.left + 20.0f, cr.top + (app_card_h - icon_sz) * 0.5f,
            cr.left + 20.0f + icon_sz, cr.top + (app_card_h + icon_sz) * 0.5f);
        if (ID2D1Bitmap* icon_bmp = ctx.get_app_icon_bitmap(IDI_APP_ICON, dpi, icon_sz)) {
            rt->DrawBitmap(icon_bmp, icon_r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else {
            brush->SetColor(theme.accent_soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(icon_r, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
            brush->SetColor(theme.accent);
            rt->DrawTextW(L"GS", 2, ctx.fmt_title(), icon_r, brush);
        }

        const float tx = icon_r.right + 18.0f;
        const float tr_right = cr.right - 20.0f;

        wchar_t ver_buf[48]{};
        std::swprintf(ver_buf, ARRAYSIZE(ver_buf), L"v%d.%d.%d",
            GS_APP_VERSION_MAJOR, GS_APP_VERSION_MINOR, GS_APP_VERSION_PATCH);

        brush->SetColor(theme.text);
        const wchar_t* app_name = L"Geo Search";
        float name_w = measure_text_width(dw, ctx.fmt_title(), app_name, 200.0f);
        rt->DrawTextW(app_name, static_cast<UINT32>(std::wcslen(app_name)), ctx.fmt_title(),
            D2D1::RectF(tx, cr.top + 18.0f, tr_right, cr.top + 44.0f), brush);

        float pill_w = std::max(54.0f, measure_text_width(dw, ctx.fmt_badge(), ver_buf, 120.0f) + 18.0f);
        float pill_x = tx + name_w + 10.0f;
        if (pill_x + pill_w <= tr_right) {
            draw_pill_badge(rt, brush, theme, D2D1::RectF(pill_x, cr.top + 22.0f, pill_x + pill_w, cr.top + 41.0f),
                ver_buf, theme.accent, ctx.fmt_badge());
        }

        brush->SetColor(theme.muted);
        const wchar_t* tagline = L"高性能本地 GIS 数据桌面检索客户端";
        rt->DrawTextW(tagline, static_cast<UINT32>(std::wcslen(tagline)), ctx.fmt_small(),
            D2D1::RectF(tx, cr.top + 47.0f, tr_right, cr.top + 66.0f), brush);

        std::wstring abi_str = (st.abi_version > 0) ? (L"v" + format_abi_version(st.abi_version)) : L"—";
        std::wstring meta = L"客户端版本 " + std::wstring(ver_buf) + L"  ·  引擎 ABI " + abi_str + L"  ·  Windows x64 (Direct2D)";
        rt->DrawTextW(meta.c_str(), static_cast<UINT32>(meta.size()), ctx.fmt_small(),
            D2D1::RectF(tx, cr.top + 69.0f, tr_right, cr.top + 90.0f), brush);

        cy += app_card_h + 12.0f;
    }

    // ── Card 2: GitHub repository ──
    {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + repo_card_h);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);

        D2D1_RECT_F open_r = D2D1::RectF(cr.right - 20.0f - 84.0f, cr.top + (repo_card_h - 32.0f) * 0.5f,
            cr.right - 20.0f, cr.top + (repo_card_h + 32.0f) * 0.5f);
        D2D1_RECT_F copy_r = D2D1::RectF(open_r.left - 8.0f - 80.0f, open_r.top, open_r.left - 8.0f, open_r.bottom);
        push_hit(copy_r, kBtnAboutCopyRepo);
        push_hit(open_r, kBtnAboutOpenRepo);

        const float text_r = copy_r.left - 16.0f;
        brush->SetColor(theme.text);
        const wchar_t* rtitle = L"GitHub 开源仓库";
        rt->DrawTextW(rtitle, static_cast<UINT32>(std::wcslen(rtitle)), ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 20.0f, cr.top + 14.0f, text_r, cr.top + 36.0f), brush);

        brush->SetColor(theme.accent);
        rt->DrawTextW(kAppRepoUrl, static_cast<UINT32>(std::wcslen(kAppRepoUrl)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 20.0f, cr.top + 37.0f, text_r, cr.top + 56.0f), brush);

        brush->SetColor(theme.muted);
        const wchar_t* rnote = L"查看源码、更新动态与反馈问题 · 欢迎 Star 支持";
        rt->DrawTextW(rnote, static_cast<UINT32>(std::wcslen(rnote)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 20.0f, cr.top + 58.0f, text_r, cr.top + 78.0f), brush);

        draw_rounded_button(rt, brush, theme, copy_r, L"复制链接",
            {false, state.hovered_btn == kBtnAboutCopyRepo, state.pressed_btn == kBtnAboutCopyRepo, false, false}, ctx.fmt_center());
        draw_accent_button(rt, brush, theme, open_r, L"打开仓库",
            state.hovered_btn == kBtnAboutOpenRepo, state.pressed_btn == kBtnAboutOpenRepo, false, ctx.fmt_center());

        cy += repo_card_h + 12.0f;
    }

    // ── Card 3: Appreciation QR code ──
    {
        D2D1_RECT_F cr = D2D1::RectF(x, cy, x + w, cy + qr_card_h);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);

        const float qr_frame = 200.0f;
        const float qr_pad = 4.0f;
        D2D1_RECT_F frame_r = D2D1::RectF(
            cr.right - 20.0f - qr_frame,
            cr.top + (qr_card_h - qr_frame) * 0.5f,
            cr.right - 20.0f,
            cr.top + (qr_card_h + qr_frame) * 0.5f);
        D2D1_RECT_F img_r = D2D1::RectF(
            frame_r.left + qr_pad,
            frame_r.top + qr_pad,
            frame_r.right - qr_pad,
            frame_r.bottom - qr_pad);

        // Always keep a crisp white frame behind the QR code so it stays scannable in Dark Mode.
        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(frame_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(frame_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush, 1.0f);

        const float img_dip = qr_frame - qr_pad * 2.0f;
        if (ID2D1Bitmap* qr_bmp = ctx.get_donation_qr_bitmap(IDR_DONATION_QR, dpi, img_dip)) {
            rt->DrawBitmap(qr_bmp, img_r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else {
            brush->SetColor(ThemeTokens::rgba(0x5E6673, 1.0f));
            const wchar_t* miss = L"赞赏码图片未加载";
            rt->DrawTextW(miss, static_cast<UINT32>(std::wcslen(miss)), ctx.fmt_center(), frame_r, brush);
        }

        const float text_r = frame_r.left - 24.0f;
        brush->SetColor(theme.text);
        const wchar_t* stitle = L"赞赏支持";
        rt->DrawTextW(stitle, static_cast<UINT32>(std::wcslen(stitle)), ctx.fmt_body_bold(),
            D2D1::RectF(cr.left + 20.0f, cr.top + 32.0f, text_r, cr.top + 56.0f), brush);

        brush->SetColor(theme.muted);
        const wchar_t* sdesc = L"如果 Geo Search 对你的日常 GIS 数据检索有所帮助，欢迎使用微信扫描右侧赞赏码，支持作者持续维护与迭代。";
        rt->DrawTextW(sdesc, static_cast<UINT32>(std::wcslen(sdesc)), ctx.fmt_body_wrap(),
            D2D1::RectF(cr.left + 20.0f, cr.top + 66.0f, text_r, cr.bottom - 52.0f), brush);

        const wchar_t* sfoot = L"感谢每一份鼓励与支持  ·  Sonder 的赞赏码";
        rt->DrawTextW(sfoot, static_cast<UINT32>(std::wcslen(sfoot)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 20.0f, cr.bottom - 42.0f, text_r, cr.bottom - 20.0f), brush);
    }
}

} // namespace gsnative
