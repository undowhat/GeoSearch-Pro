#include "DashboardView.h"

#include "../app/Formatters.h"
#include "../ui/UiPrimitives.h"

#include <algorithm>
#include <cwchar>

namespace gsnative {

void DashboardView::render(
    D2DContext& ctx,
    const ThemeTokens& theme,
    const AppSettings& settings,
    CoreHost* core,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    float w,
    float top,
    float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto* dw = ctx.dwrite_factory();
    if (!rt || !brush || !dw) return;

    auto stats = core ? core->get_dashboard_stats() : gs_dashboard_stats{};
    auto st = core ? core->get_status() : EngineUiStatus{};
    const float avail_h = std::max(1.0f, bottom - top);
    // Align left edge strictly to master 24 DIP grid across all window sizes.
    const float x0 = kPadX;
    const float content_w = std::min(std::max(300.0f, w - kPadX * 2.0f), 1392.0f);

    // Empty onboarding hero
    if (stats.num_containers == 0 && stats.num_datasets == 0 && stats.num_files == 0 && !st.is_building) {
        state.dashboard_scroll.update_bounds(0.0f, avail_h);

        float card_w = std::min(content_w, 600.0f);
        float card_h = std::min(avail_h - 32.0f, 326.0f);
        float cx = (w - card_w) * 0.5f;
        float cy = top + std::max(14.0f, (avail_h - card_h) * 0.42f);

        D2D1_RECT_F hr = D2D1::RectF(cx, cy, cx + card_w, cy + card_h);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusLarge, ThemeTokens::kRadiusLarge), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(hr, ThemeTokens::kRadiusLarge, ThemeTokens::kRadiusLarge), brush, 1.0f);

        float mid_x = (hr.left + hr.right) * 0.5f;
        float icon_y = hr.top + 58.0f;
        D2D1_COLOR_F halo = theme.accent;
        halo.a = theme.is_dark ? 0.16f : 0.10f;
        brush->SetColor(halo);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mid_x - 30.0f, icon_y - 30.0f, mid_x + 30.0f, icon_y + 30.0f), 16.0f, 16.0f), brush);
        brush->SetColor(theme.accent);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mid_x - 2.0f, icon_y - 2.0f), 11.0f, 11.0f), brush, 2.4f);
        rt->DrawLine(D2D1::Point2F(mid_x + 6.0f, icon_y + 6.0f), D2D1::Point2F(mid_x + 14.0f, icon_y + 14.0f), brush, 2.4f);

        ctx.fmt_title()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(theme.text);
        const wchar_t* hero_t = L"瞬时检索您的地理空间资产";
        rt->DrawTextW(hero_t, static_cast<UINT32>(std::wcslen(hero_t)), ctx.fmt_title(),
            D2D1::RectF(hr.left + 24.0f, icon_y + 42.0f, hr.right - 24.0f, icon_y + 72.0f), brush);
        ctx.fmt_title()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        ctx.fmt_body()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(theme.muted);
        const wchar_t* hero_s = L"支持 FileGDB · PersonalGDB · Shapefile 与工程文档瞬时检索";
        rt->DrawTextW(hero_s, static_cast<UINT32>(std::wcslen(hero_s)), ctx.fmt_body(),
            D2D1::RectF(hr.left + 24.0f, icon_y + 74.0f, hr.right - 24.0f, icon_y + 100.0f), brush);
        ctx.fmt_body()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        D2D1_RECT_F cta_r = D2D1::RectF(mid_x - 108.0f, icon_y + 122.0f, mid_x + 108.0f, icon_y + 162.0f);
        hit_rects.push_back({cta_r, kBtnHeroAddSource, 0, true});
        draw_accent_button(
            rt, brush, theme, cta_r, L"选择数据目录并建立索引",
            state.hovered_btn == kBtnHeroAddSource,
            state.pressed_btn == kBtnHeroAddSource,
            false,
            ctx.fmt_center());

        if (card_h >= 290.0f) {
            const wchar_t* feats[] = {L"支持拖放文件夹", L"多源管理与增量更新", L"USN 实时增量监听"};
            float fx = mid_x - 208.0f;
            float fy = hr.bottom - 52.0f;
            for (int i = 0; i < 3; ++i) {
                D2D1_RECT_F fr = D2D1::RectF(fx, fy, fx + 132.0f, fy + 28.0f);
                brush->SetColor(theme.surface_subtle);
                rt->FillRoundedRectangle(D2D1::RoundedRect(fr, 14.0f, 14.0f), brush);
                brush->SetColor(theme.muted);
                rt->DrawTextW(feats[i], static_cast<UINT32>(std::wcslen(feats[i])), ctx.fmt_center(), fr, brush);
                fx += 142.0f;
            }
        }
        return;
    }

    // Pre-calculate total scrollable height so every section stays reachable on compact/high-DPI screens.
    float total_h = 24.0f + 62.0f + 108.0f + 18.0f;
    if (stats.num_datasets > 0) total_h += 150.0f;
    if (!settings.recent_searches.empty()) {
        // Measure chip wrapping
        float rx = 0.0f;
        int lines = 1;
        const size_t max_hist = std::min<size_t>(settings.recent_searches.size(), AppSettings::kMaxRecentSearches);
        for (size_t i = 0; i < max_hist; ++i) {
            float tw = measure_text_width(dw, ctx.fmt_center(), settings.recent_searches[i], 220.0f);
            float cw = std::clamp(tw + 26.0f, 56.0f, 220.0f);
            if (rx > 0.0f && rx + cw > content_w) {
                ++lines;
                rx = 0.0f;
            }
            rx += cw + 8.0f;
            if (lines >= 2 && rx > content_w) break;
        }
        total_h += 30.0f + static_cast<float>(std::min(lines, 2)) * 38.0f + 16.0f;
    }
    total_h += 24.0f;

    state.dashboard_scroll.update_bounds(total_h, avail_h);

    rt->PushAxisAlignedClip(D2D1::RectF(0.0f, top, w, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    float y = top + 24.0f - state.dashboard_scroll.scroll_y;

    brush->SetColor(theme.text);
    const wchar_t* heading = L"索引资产概览";
    rt->DrawTextW(heading, static_cast<UINT32>(std::wcslen(heading)), ctx.fmt_title(),
        D2D1::RectF(x0, y, x0 + content_w, y + 26.0f), brush);
    brush->SetColor(theme.muted);
    std::wstring sub = L"数据源：" + (st.source_summary.empty() ? L"未配置" : st.source_summary);
    rt->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), ctx.fmt_small(),
        D2D1::RectF(x0, y + 26.0f, x0 + content_w, y + 48.0f), brush);

    y += 62.0f;
    const float gap = 14.0f;
    const float card_w = (content_w - gap * 3.0f) * 0.25f;
    const float card_h = 108.0f;
    const uint64_t table_cnt = stats.geom_counts[GS_GEOM_TABLE];
    const uint64_t spatial_cnt = (stats.num_datasets > table_cnt) ? (stats.num_datasets - table_cnt) : 0;
    struct CardInfo { const wchar_t* label; uint64_t val; std::wstring detail; D2D1_COLOR_F accent; };
    CardInfo cards[4] = {
        {L"GIS 容器", stats.num_containers,
            L"SHP " + std::to_wstring(stats.num_shapefiles) + L" · GDB " + std::to_wstring(stats.num_filegdb) + L" · MDB " + std::to_wstring(stats.num_personalgdb),
            theme.icon_gdb},
        {L"矢量/表数据集", stats.num_datasets,
            L"空间 " + format_count(spatial_cnt) + L" · 属性表 " + format_count(table_cnt),
            theme.icon_shp},
        {L"通用/工程文件", stats.num_files, L"工程 · 影像 · 文档 · 脚本", theme.icon_file},
        {L"目录节点", stats.num_directories,
            L"索引占用 " + format_bytes_short(st.gix_file_size + st.files_file_size),
            theme.icon_dir}
    };
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F cr = D2D1::RectF(x0 + i * (card_w + gap), y, x0 + i * (card_w + gap) + card_w, y + card_h);
        int click_id = (i == 0) ? kDashContainers : (i == 1 ? kDashDatasets : -1);
        if (click_id >= 0 && cr.bottom > top && cr.top < bottom) {
            D2D1_RECT_F clipped = D2D1::RectF(cr.left, std::max(cr.top, top), cr.right, std::min(cr.bottom, bottom));
            hit_rects.push_back({clipped, click_id, 0, true});
        }
        bool hov = (click_id >= 0 && state.hovered_btn == click_id);
        bool prs = (click_id >= 0 && state.pressed_btn == click_id);
        brush->SetColor(prs ? theme.card_pressed : (hov ? theme.card_hover : theme.card));
        rt->FillRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(hov ? theme.accent : theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(cards[i].accent);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cr.left + 16.0f, cr.top + 16.0f, cr.left + 20.0f, cr.top + 32.0f), 2.0f, 2.0f), brush);
        brush->SetColor(theme.muted);
        rt->DrawTextW(cards[i].label, static_cast<UINT32>(std::wcslen(cards[i].label)), ctx.fmt_small(),
            D2D1::RectF(cr.left + 28.0f, cr.top + 14.0f, cr.right - 52.0f, cr.top + 32.0f), brush);
        if (click_id >= 0) {
            brush->SetColor(hov ? theme.accent : theme.placeholder);
            ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            rt->DrawTextW(L"浏览 ›", 4, ctx.fmt_small(),
                D2D1::RectF(cr.right - 58.0f, cr.top + 14.0f, cr.right - 14.0f, cr.top + 32.0f), brush);
            ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        std::wstring val_s = format_count(cards[i].val);
        brush->SetColor(theme.text);
        rt->DrawTextW(val_s.c_str(), static_cast<UINT32>(val_s.size()), ctx.fmt_metric(),
            D2D1::RectF(cr.left + 16.0f, cr.top + 38.0f, cr.right - 14.0f, cr.top + 74.0f), brush);
        brush->SetColor(theme.muted);
        rt->DrawTextW(cards[i].detail.c_str(), static_cast<UINT32>(cards[i].detail.size()), ctx.fmt_small(),
            D2D1::RectF(cr.left + 16.0f, cr.top + 78.0f, cr.right - 14.0f, cr.bottom - 12.0f), brush);
    }

    y += card_h + 18.0f;
    if (stats.num_datasets > 0) {
        D2D1_RECT_F gr = D2D1::RectF(x0, y, x0 + content_w, y + 132.0f);
        brush->SetColor(theme.card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(gr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush);
        brush->SetColor(theme.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(gr, ThemeTokens::kRadiusMedium, ThemeTokens::kRadiusMedium), brush, 1.0f);
        brush->SetColor(theme.text);
        const wchar_t* gh = L"几何类型分布";
        rt->DrawTextW(gh, static_cast<UINT32>(std::wcslen(gh)), ctx.fmt_body_bold(),
            D2D1::RectF(gr.left + 20.0f, gr.top + 16.0f, gr.right - 120.0f, gr.top + 36.0f), brush);
        brush->SetColor(theme.placeholder);
        ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt->DrawTextW(L"点击筛选", 4, ctx.fmt_small(),
            D2D1::RectF(gr.right - 100.0f, gr.top + 16.0f, gr.right - 20.0f, gr.top + 36.0f), brush);
        ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        struct GeomBar { const wchar_t* name; uint64_t count; GeomFilter gf; D2D1_COLOR_F col; };
        GeomBar bars[] = {
            {L"面 (Polygon)",  stats.geom_counts[GS_GEOM_POLYGON], GeomFilter::Polygon, theme.badge_polygon},
            {L"线 (Polyline)", stats.geom_counts[GS_GEOM_POLYLINE], GeomFilter::Polyline, theme.badge_polyline},
            {L"点 (Point)",    stats.geom_counts[GS_GEOM_POINT] + stats.geom_counts[GS_GEOM_MULTIPOINT], GeomFilter::Point, theme.badge_point},
            {L"表 (Table)",    stats.geom_counts[GS_GEOM_TABLE], GeomFilter::Table, theme.badge_table}
        };
        float bw = (content_w - 40.0f - 48.0f) * 0.25f;
        for (int i = 0; i < 4; ++i) {
            float bx = gr.left + 20.0f + i * (bw + 16.0f);
            float by = gr.top + 54.0f;
            D2D1_RECT_F hit_b = D2D1::RectF(bx - 6.0f, by - 6.0f, bx + bw + 6.0f, by + 64.0f);
            if (hit_b.bottom > top && hit_b.top < bottom) {
                D2D1_RECT_F clipped = D2D1::RectF(hit_b.left, std::max(hit_b.top, top), hit_b.right, std::min(hit_b.bottom, bottom));
                hit_rects.push_back({clipped, kDashGeomBase, static_cast<int>(bars[i].gf), true});
            }
            if (state.hovered_btn == kDashGeomBase && state.hovered_payload == static_cast<int>(bars[i].gf)) {
                brush->SetColor(theme.hover);
                rt->FillRoundedRectangle(D2D1::RoundedRect(hit_b, 8.0f, 8.0f), brush);
            }
            float ratio = static_cast<float>(bars[i].count) / static_cast<float>(std::max<uint64_t>(1, stats.num_datasets));
            brush->SetColor(theme.muted);
            rt->DrawTextW(bars[i].name, static_cast<UINT32>(std::wcslen(bars[i].name)), ctx.fmt_small(),
                D2D1::RectF(bx, by, bx + bw, by + 18.0f), brush);
            brush->SetColor(theme.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by + 24.0f, bx + bw, by + 32.0f), 4.0f, 4.0f), brush);
            if (ratio > 0.0f) {
                brush->SetColor(bars[i].col);
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by + 24.0f, bx + std::max(6.0f, bw * ratio), by + 32.0f), 4.0f, 4.0f), brush);
            }
            std::wstring cnt = format_count(bars[i].count);
            brush->SetColor(theme.text);
            rt->DrawTextW(cnt.c_str(), static_cast<UINT32>(cnt.size()), ctx.fmt_body_bold(),
                D2D1::RectF(bx, by + 40.0f, bx + bw, by + 60.0f), brush);
        }
        y += 150.0f;
    }

    if (!settings.recent_searches.empty()) {
        brush->SetColor(theme.muted);
        rt->DrawTextW(L"最近搜索", 4, ctx.fmt_small(), D2D1::RectF(x0, y, x0 + 80.0f, y + 22.0f), brush);
        D2D1_RECT_F clr_r = D2D1::RectF(x0 + content_w - 60.0f, y, x0 + content_w, y + 22.0f);
        if (clr_r.bottom > top && clr_r.top < bottom) {
            hit_rects.push_back({clr_r, kBtnClearHistory, 0, true});
        }
        bool clr_confirm = state.pending_confirm.matches(kBtnClearHistory, 0);
        brush->SetColor(clr_confirm ? theme.danger : (state.hovered_btn == kBtnClearHistory ? theme.accent : theme.placeholder));
        ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        const wchar_t* clr_lbl = clr_confirm ? L"确认清空?" : L"清空历史";
        rt->DrawTextW(clr_lbl, static_cast<UINT32>(std::wcslen(clr_lbl)), ctx.fmt_small(), clr_r, brush);
        ctx.fmt_small()->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        float rx = x0;
        float ry = y + 28.0f;
        int row_num = 1;
        const size_t max_hist = std::min<size_t>(settings.recent_searches.size(), AppSettings::kMaxRecentSearches);
        for (size_t i = 0; i < max_hist; ++i) {
            const auto& q = settings.recent_searches[i];
            float tw = measure_text_width(dw, ctx.fmt_center(), q, 220.0f);
            float chip_w = std::clamp(tw + 26.0f, 56.0f, 220.0f);
            if (rx > x0 && rx + chip_w > x0 + content_w) {
                ++row_num;
                if (row_num > 2) break;
                rx = x0;
                ry += 38.0f;
            }
            D2D1_RECT_F hr = D2D1::RectF(rx, ry, rx + chip_w, ry + 30.0f);
            if (hr.bottom > top && hr.top < bottom) {
                hit_rects.push_back({hr, kRecentBase, static_cast<int>(i), true});
            }
            ButtonVisualState vs{};
            vs.hovered = (state.hovered_btn == kRecentBase && state.hovered_payload == static_cast<int>(i));
            vs.pressed = (state.pressed_btn == kRecentBase && state.pressed_payload == static_cast<int>(i));
            draw_rounded_button(rt, brush, theme, hr, q.c_str(), vs, ctx.fmt_center());
            rx += chip_w + 8.0f;
        }
    }

    rt->PopAxisAlignedClip();
    state.dashboard_scroll.draw(rt, brush, theme, w - 2.0f, top, bottom);
}

} // namespace gsnative
