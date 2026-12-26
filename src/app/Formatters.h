#pragma once

#include <geosearch/geosearch.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gsnative {

enum class SortMode : int {
    Relevance = 0,
    NameAsc   = 1,
    NameDesc  = 2,
    SizeDesc  = 3,
    SizeAsc   = 4,
    TimeDesc  = 5,
    TimeAsc   = 6
};

enum class AssetLens : int {
    All          = 0,
    Datasets     = 1,
    Containers   = 2,
    GisFiles     = 3,
    Documents    = 4,
    ScriptsOther = 5
};

enum class GeomFilter : int {
    All      = 0,
    Polygon  = 1,
    Polyline = 2,
    Point    = 3,
    Table    = 4
};

struct TextRange {
    uint32_t start{0};
    uint32_t length{0};
};

std::wstring format_bytes(uint64_t bytes);
std::wstring format_bytes_short(uint64_t bytes);
std::wstring format_filetime(uint64_t ft);
std::wstring format_count(uint64_t n);
std::wstring format_duration(double sec);
std::wstring format_signed_delta(int64_t d);
std::wstring format_elapsed_clock(uint64_t ms);
std::wstring format_abi_version(uint32_t abi);
std::wstring leaf_name(std::wstring_view path);

std::wstring to_lower_copy(std::wstring_view s);
std::vector<std::wstring> split_tokens(std::wstring_view query);
std::vector<TextRange> find_highlight_ranges(
    std::wstring_view text,
    const std::vector<std::wstring>& lower_tokens);

const wchar_t* match_field_label(uint32_t f) noexcept;
const wchar_t* sort_mode_label(SortMode m) noexcept;
const wchar_t* geom_name(uint32_t g) noexcept;
const wchar_t* kind_badge_text(
    gs_asset_kind kind,
    gs_container_type container_type,
    uint32_t dataset_geometry) noexcept;

bool row_matches_file_lens(gs_file_class fc, int chip) noexcept;
bool row_matches_geom(gs_asset_kind kind, uint32_t dataset_geometry, GeomFilter gf) noexcept;

} // namespace gsnative
