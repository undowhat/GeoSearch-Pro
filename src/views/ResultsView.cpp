#include "ResultsView.h"

#include "../app/Formatters.h"
#include "../ui/UiPrimitives.h"

#include <algorithm>
#include <cwchar>

namespace gsnative {

float ResultsView::draw_suggestion_bar(
    D2DContext& ctx,
    const ThemeTokens& theme,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    float table_w,
    float top)
{
    if (state.active_suggested_query.empty()) return top;
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    const float h = 34.0f;
    D2D1_RECT_F sr = D2D1::RectF(kPadX, top + 6.0f, table_w - kPadX, top + 6.0f + h);
    hit_rects.push_back({sr, kBtnSuggestion, 0, true});
    brush->SetColor(state.hovered_btn == kBtnSuggestion ? theme.accent_soft : theme.surface_subtle);
    rt->FillRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
    brush->SetColor(theme.accent);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(sr, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush, 0.8f);
    std::wstring msg = L"您是不是要找： " + state.active_suggested_query + L"    （点击替换搜索）";
    rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), ctx.fmt_body(),
        D2D1::RectF(sr.left + 12.0f, sr.top, sr.right - 12.0f, sr.bottom), brush);
    return top + h + 12.0f;
}

float ResultsView::draw_browse_bar(
    D2DContext& ctx,
    const ThemeTokens& theme,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    float table_w,
    float top)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    const float h = 38.0f;
    D2D1_RECT_F br = D2D1::RectF(kPadX, top + 8.0f, kPadX + 96.0f, top + 8.0f + 28.0f);
    hit_rects.push_back({br, kBtnBrowseBack, 0, true});
    ButtonVisualState vs{};
    vs.hovered = (state.hovered_btn == kBtnBrowseBack);
    vs.pressed = (state.pressed_btn == kBtnBrowseBack);
    draw_rounded_button(rt, brush, theme, br, L"← 返回概览", vs, ctx.fmt_center());

    brush->SetColor(theme.text);
    std::wstring count_str;
    if (state.browse_loading) {
        count_str = L"  ·  加载中...";
    } else if (state.browse_total_available > state.view_indices.size()) {
        count_str = L"  ·  显示前 " + format_count(state.view_indices.size()) +
                    L" / 共 " + format_count(state.browse_total_available) + L" 项";
    } else {
        count_str = L"  ·  共 " + format_count(state.view_indices.size()) + L" 项";
    }
    std::wstring title = state.browse_title + count_str;
    rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), ctx.fmt_body_bold(),
        D2D1::RectF(br.right + 14.0f, top + 6.0f, table_w - kPadX, top + 38.0f), brush);
    return top + h + 4.0f;
}

void ResultsView::draw_results_table(
    D2DContext& ctx,
    const ThemeTokens& theme,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    UINT dpi,
    float table_w,
    float top,
    float bottom)
{
    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto* dw = ctx.dwrite_factory();
    const size_t n = state.view_indices.size();
    state.last_table_right = table_w;

    // Progressive responsive column visibility
    const bool show_kind = (table_w >= 430.0f);
    const bool show_size = (table_w >= 540.0f);
    const bool show_time = (table_w >= 680.0f);

    const float col_name_l = kPadX;
    float right_cursor = table_w - kPadX - 10.0f;
    float col_time_l = right_cursor, col_time_r = right_cursor;
    float col_size_l = right_cursor, col_size_r = right_cursor;
    float col_kind_l = right_cursor, col_kind_r = right_cursor;

    if (show_time) {
        col_time_r = right_cursor;
        col_time_l = col_time_r - 122.0f;
        right_cursor = col_time_l - 10.0f;
    }
    if (show_size) {
        col_size_r = right_cursor;
        col_size_l = col_size_r - 78.0f;
        right_cursor = col_size_l - 10.0f;
    }
    if (show_kind) {
        col_kind_r = right_cursor;
        col_kind_l = col_kind_r - 78.0f;
        right_cursor = col_kind_l - 12.0f;
    }
    const float col_name_r = std::max(col_name_l + 140.0f, right_cursor);

    // Clickable bidirectional column headers
    D2D1_RECT_F h_name = D2D1::RectF(col_name_l + 34.0f, top, col_name_r, top + kTableHeaderHeight);
    hit_rects.push_back({h_name, kColSortName, 0, true});
    const bool name_active = (state.sort_mode == SortMode::NameAsc || state.sort_mode == SortMode::NameDesc);
    brush->SetColor((name_active || state.hovered_btn == kColSortName) ? theme.accent : theme.muted);
    const wchar_t* name_hdr = state.sort_mode == SortMode::NameAsc  ? L"名称 / 路径  ↑"
                            : state.sort_mode == SortMode::NameDesc ? L"名称 / 路径  ↓"
                                                                    : L"名称 / 路径";
    rt->DrawTextW(name_hdr, static_cast<UINT32>(std::wcslen(name_hdr)), ctx.fmt_small(), h_name, brush);

    if (show_kind) {
        brush->SetColor(theme.muted);
        rt->DrawTextW(L"类型", 2, ctx.fmt_small(),
            D2D1::RectF(col_kind_l + 6.0f, top, col_kind_r, top + kTableHeaderHeight), brush);
    }
    if (show_size) {
        D2D1_RECT_F h_size = D2D1::RectF(col_size_l, top, col_size_r, top + kTableHeaderHeight);
        hit_rects.push_back({h_size, kColSortSize, 0, true});
        const bool sz_active = (state.sort_mode == SortMode::SizeDesc || state.sort_mode == SortMode::SizeAsc);
        brush->SetColor((sz_active || state.hovered_btn == kColSortSize) ? theme.accent : theme.muted);
        const wchar_t* sz_hdr = state.sort_mode == SortMode::SizeDesc ? L"大小  ↓"
                              : state.sort_mode == SortMode::SizeAsc  ? L"大小  ↑"
                                                                      : L"大小";
        rt->DrawTextW(sz_hdr, static_cast<UINT32>(std::wcslen(sz_hdr)), ctx.fmt_small(), h_size, brush);
    }
    if (show_time) {
        D2D1_RECT_F h_time = D2D1::RectF(col_time_l, top, col_time_r, top + kTableHeaderHeight);
        hit_rects.push_back({h_time, kColSortTime, 0, true});
        const bool tm_active = (state.sort_mode == SortMode::TimeDesc || state.sort_mode == SortMode::TimeAsc);
        brush->SetColor((tm_active || state.hovered_btn == kColSortTime) ? theme.accent : theme.muted);
        const wchar_t* tm_hdr = state.sort_mode == SortMode::TimeDesc ? L"修改时间  ↓"
                              : state.sort_mode == SortMode::TimeAsc  ? L"修改时间  ↑"
                                                                      : L"修改时间";
        rt->DrawTextW(tm_hdr, static_cast<UINT32>(std::wcslen(tm_hdr)), ctx.fmt_small(), h_time, brush);
    }

    brush->SetColor(theme.line);
    rt->DrawLine(D2D1::Point2F(0.0f, top + kTableHeaderHeight), D2D1::Point2F(table_w, top + kTableHeaderHeight), brush, 1.0f);

    float list_top = top + kTableHeaderHeight;
    float list_h = std::max(1.0f, bottom - list_top);
    state.last_table_top = list_top;
    state.last_table_bottom = bottom;

    if (n == 0) {
        state.table_scroll.update_bounds(0.0f, list_h);
        brush->SetColor(theme.muted);
        const wchar_t* msg = state.browse_loading ? L"正在从索引加载资产列表..."
                           : state.browse_active  ? L"该分类下暂无资产记录"
                                                  : L"未找到匹配资产，尝试切换透镜、缩短关键词或使用拼音首字母检索";
        rt->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)), ctx.fmt_center(),
            D2D1::RectF(0.0f, list_top, table_w, bottom), brush);
        return;
    }

    float total_h = static_cast<float>(n) * kRowHeight;
    state.table_scroll.update_bounds(total_h, list_h);

    const float name_text_w = std::max(40.0f, col_name_r - (col_name_l + 34.0f));
    ctx.layout_cache().reset_context(state.data_generation, static_cast<int>(name_text_w / 16.0f), dpi);

    size_t first = static_cast<size_t>(std::max(0.0f, state.table_scroll.scroll_y / kRowHeight));
    size_t last = std::min(n, static_cast<size_t>((state.table_scroll.scroll_y + list_h) / kRowHeight) + 2);

    rt->PushAxisAlignedClip(D2D1::RectF(0.0f, list_top, table_w, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = first; i < last; ++i) {
        const UiAssetRow* row_ptr = state.get_view_row(static_cast<int>(i));
        if (!row_ptr) continue;
        const auto& row = *row_ptr;
        float ry = list_top + static_cast<float>(i) * kRowHeight - state.table_scroll.scroll_y;

        D2D1_RECT_F row_r = D2D1::RectF(10.0f, ry + 2.0f, table_w - 16.0f, ry + kRowHeight - 2.0f);
        if (static_cast<int>(i) == state.selected_row) {
            brush->SetColor(theme.selection);
            rt->FillRoundedRectangle(D2D1::RoundedRect(row_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
        } else if (static_cast<int>(i) == state.hovered_row) {
            brush->SetColor(theme.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(row_r, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
        }

        draw_asset_icon(rt, brush, theme, row, col_name_l + 12.0f, ry + kRowHeight * 0.5f, 24.0f);

        draw_highlighted_text(
            rt, dw, brush, theme,
            row.display_name, state.query_tokens,
            ctx.fmt_body_bold(),
            D2D1::RectF(col_name_l + 34.0f, ry + 6.0f, col_name_r, ry + 25.0f),
            &ctx.layout_cache());

        brush->SetColor(theme.muted);
        const std::wstring& sub = row.full_path.empty() ? row.secondary_name : row.full_path;
        rt->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), ctx.fmt_small(),
            D2D1::RectF(col_name_l + 34.0f, ry + 24.0f, col_name_r, ry + 42.0f), brush);

        if (show_kind) {
            D2D1_RECT_F badge_r = D2D1::RectF(col_kind_l, ry + 14.0f, col_kind_l + 68.0f, ry + 34.0f);
            draw_pill_badge(rt, brush, theme, badge_r,
                kind_badge_text(row.kind, row.container_type, row.dataset_geometry),
                badge_accent_color(theme, row), ctx.fmt_badge());
        }
        if (show_size) {
            brush->SetColor(theme.muted);
            rt->DrawTextW(row.size_text.c_str(), static_cast<UINT32>(row.size_text.size()), ctx.fmt_small(),
                D2D1::RectF(col_size_l, ry, col_size_r, ry + kRowHeight), brush);
        }
        if (show_time) {
            brush->SetColor(theme.muted);
            rt->DrawTextW(row.time_text.c_str(), static_cast<UINT32>(row.time_text.size()), ctx.fmt_small(),
                D2D1::RectF(col_time_l, ry, col_time_r, ry + kRowHeight), brush);
        }
    }
    rt->PopAxisAlignedClip();

    state.table_scroll.draw(rt, brush, theme, table_w - 2.0f, list_top, bottom);
}

void ResultsView::draw_details_drawer(
    D2DContext& ctx,
    const ThemeTokens& theme,
    CoreHost* core,
    UiState& state,
    std::vector<HitRect>& hit_rects,
    float w,
    float top,
    float bottom)
{
    const UiAssetRow* row_ptr = state.drawer_open ? state.get_view_row(state.selected_row) : nullptr;
    if (!row_ptr) return;
    const auto& row = *row_ptr;

    auto* rt = ctx.rt();
    auto* brush = ctx.brush();
    auto* dw = ctx.dwrite_factory();

    const float left = w - kDrawerWidth;
    state.last_drawer_left = left;
    state.last_drawer_top = top;
    state.last_drawer_bottom = bottom;

    brush->SetColor(theme.surface_subtle);
    rt->FillRectangle(D2D1::RectF(left, top, w, bottom), brush);
    brush->SetColor(theme.line);
    rt->DrawLine(D2D1::Point2F(left, top), D2D1::Point2F(left, bottom), brush, 1.0f);

    // Pinned drawer header
    D2D1_RECT_F close_r = D2D1::RectF(w - 36.0f, top + 12.0f, w - 12.0f, top + 36.0f);
    hit_rects.push_back({close_r, kBtnDrawerClose, 0, true});
    if (state.hovered_btn == kBtnDrawerClose) {
        brush->SetColor(theme.hover);
        rt->FillRoundedRectangle(D2D1::RoundedRect(close_r, 5.0f, 5.0f), brush);
    }
    draw_close_x(rt, brush, theme.muted, close_r);

    draw_asset_icon(rt, brush, theme, row, left + 30.0f, top + 30.0f, 30.0f);
    brush->SetColor(theme.text);
    rt->DrawTextW(row.display_name.c_str(), static_cast<UINT32>(row.display_name.size()), ctx.fmt_title(),
        D2D1::RectF(left + 52.0f, top + 14.0f, w - 42.0f, top + 46.0f), brush);

    // Scrollable body between header and pinned bottom action bar
    const float body_top = top + 58.0f;
    const float body_bottom = std::max(body_top + 1.0f, bottom - 60.0f);
    const float body_h = body_bottom - body_top;
    const float text_w = kDrawerWidth - 36.0f;

    struct KvItem { const wchar_t* label; std::wstring value; bool is_wrap; bool is_path; };
    std::vector<KvItem> items;
    items.reserve(9);
    items.push_back({L"资产类型", kind_badge_text(row.kind, row.container_type, row.dataset_geometry), false, false});
    if (!row.secondary_name.empty()) {
        items.push_back({L"物理名称", row.secondary_name, false, false});
    }
    items.push_back({L"大小", row.size_text.empty() ? format_bytes(row.file_size) : row.size_text, false, false});
    items.push_back({L"修改时间", row.time_text.empty() ? format_filetime(row.modified_time) : row.time_text, false, false});

    if (row.kind == GS_ASSET_GIS_DATASET && row.dataset_id != UINT32_MAX && core) {
        auto meta = core->get_dataset_details();
        if (meta.dataset_id == row.dataset_id && meta.loaded) {
            items.push_back({L"几何类型", geom_name(meta.geometry_type), false, false});
            items.push_back({L"要素数量", format_count(meta.feature_count), false, false});
            items.push_back({L"空间参考 (CRS)", meta.spatial_ref.empty() ? L"未定义" : meta.spatial_ref, true, false});
        } else {
            items.push_back({L"空间元数据", L"加载中...", false, false});
        }
    }
    items.push_back({L"位置路径（点击复制）", row.full_path.empty() ? L"-" : row.full_path, true, true});

    float total_h = 8.0f;
    std::vector<float> item_heights;
    item_heights.reserve(items.size());
    for (const auto& it : items) {
        float vh = it.is_wrap ? std::max(20.0f, measure_text_height(dw, ctx.fmt_body_wrap(), it.value, text_w)) : 20.0f;
        float h = 18.0f + vh + 12.0f;
        item_heights.push_back(h);
        total_h += h;
    }

    const bool show_explain = (!state.browse_active && !state.current_query.empty());
    float explain_h = 0.0f;
    std::wstring exp_text = row.explain_text.empty() ? L"精确/前缀匹配" : row.explain_text;
    if (show_explain) {
        float eh = std::max(24.0f, measure_text_height(dw, ctx.fmt_small_wrap(), exp_text, text_w - 16.0f));
        explain_h = 36.0f + eh + 12.0f;
        total_h += explain_h + 10.0f;
    }
    total_h += 10.0f;

    state.drawer_scroll.update_bounds(total_h, body_h);

    rt->PushAxisAlignedClip(D2D1::RectF(left, body_top, w, body_bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    float y = body_top + 6.0f - state.drawer_scroll.scroll_y;
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        float h = item_heights[i];
        if (y + h >= body_top && y <= body_bottom) {
            if (it.is_path && !row.full_path.empty()) {
                D2D1_RECT_F pr = D2D1::RectF(left + 12.0f, y - 2.0f, w - 14.0f, y + h - 6.0f);
                D2D1_RECT_F clipped = D2D1::RectF(pr.left, std::max(pr.top, body_top), pr.right, std::min(pr.bottom, body_bottom));
                if (clipped.bottom > clipped.top) {
                    hit_rects.push_back({clipped, kBtnDrawerCopyPath, 0, true});
                }
                if (state.hovered_btn == kBtnDrawerCopyPath) {
                    brush->SetColor(theme.hover);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(pr, 6.0f, 6.0f), brush);
                }
            }
            brush->SetColor(theme.muted);
            rt->DrawTextW(it.label, static_cast<UINT32>(std::wcslen(it.label)), ctx.fmt_small(),
                D2D1::RectF(left + 18.0f, y, w - 18.0f, y + 16.0f), brush);
            brush->SetColor(it.is_path && state.hovered_btn == kBtnDrawerCopyPath ? theme.accent : theme.text);
            rt->DrawTextW(it.value.c_str(), static_cast<UINT32>(it.value.size()),
                it.is_wrap ? ctx.fmt_body_wrap() : ctx.fmt_body(),
                D2D1::RectF(left + 18.0f, y + 17.0f, w - 18.0f, y + h - 8.0f), brush);
        }
        y += h;
    }

    if (show_explain) {
        D2D1_RECT_F er = D2D1::RectF(left + 14.0f, y, w - 14.0f, y + explain_h);
        if (er.bottom >= body_top && er.top <= body_bottom) {
            brush->SetColor(theme.card);
            rt->FillRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush);
            brush->SetColor(theme.card_border);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(er, ThemeTokens::kRadiusSmall, ThemeTokens::kRadiusSmall), brush, 1.0f);

            std::wstring hdr = std::wstring(L"命中依据 · ") + match_field_label(row.match_field);
            if (row.match_score > 0) hdr += L" (得分 " + std::to_wstring(row.match_score) + L")";
            brush->SetColor(theme.accent);
            rt->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), ctx.fmt_small(),
                D2D1::RectF(er.left + 10.0f, er.top + 8.0f, er.right - 10.0f, er.top + 26.0f), brush);
            brush->SetColor(theme.muted);
            rt->DrawTextW(exp_text.c_str(), static_cast<UINT32>(exp_text.size()), ctx.fmt_small_wrap(),
                D2D1::RectF(er.left + 10.0f, er.top + 28.0f, er.right - 10.0f, er.bottom - 8.0f), brush);
        }
    }
    rt->PopAxisAlignedClip();

    state.drawer_scroll.draw(rt, brush, theme, w - 2.0f, body_top, body_bottom);

    // Pinned footer buttons
    brush->SetColor(theme.line);
    rt->DrawLine(D2D1::Point2F(left, body_bottom), D2D1::Point2F(w, body_bottom), brush, 1.0f);
    float btn_y = bottom - 48.0f;
    D2D1_RECT_F open_r = D2D1::RectF(left + 18.0f, btn_y, left + 146.0f, btn_y + 34.0f);
    D2D1_RECT_F copy_r = D2D1::RectF(left + 156.0f, btn_y, w - 18.0f, btn_y + 34.0f);
    hit_rects.push_back({open_r, kBtnDrawerOpen, 0, true});
    hit_rects.push_back({copy_r, kBtnDrawerCopy, 0, true});
    draw_accent_button(
        rt, brush, theme, open_r,
        row.kind == GS_ASSET_GIS_DATASET ? L"定位文件" : L"打开",
        state.hovered_btn == kBtnDrawerOpen,
        state.pressed_btn == kBtnDrawerOpen,
        false,
        ctx.fmt_center());
    ButtonVisualState copy_vs{};
    copy_vs.hovered = (state.hovered_btn == kBtnDrawerCopy);
    copy_vs.pressed = (state.pressed_btn == kBtnDrawerCopy);
    draw_rounded_button(rt, brush, theme, copy_r, L"复制路径", copy_vs, ctx.fmt_center());
}

} // namespace gsnative
