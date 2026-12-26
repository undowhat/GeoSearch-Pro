#include "Formatters.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <filesystem>

namespace gsnative {

std::wstring format_bytes(uint64_t bytes) {
    if (bytes == 0) return L"-";
    static constexpr const wchar_t* kUnits[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        ++u;
    }
    wchar_t buf[64]{};
    if (u == 0) std::swprintf(buf, ARRAYSIZE(buf), L"%.0f %s", v, kUnits[u]);
    else std::swprintf(buf, ARRAYSIZE(buf), L"%.1f %s", v, kUnits[u]);
    return buf;
}

std::wstring format_bytes_short(uint64_t bytes) {
    if (bytes == 0) return L"0 B";
    return format_bytes(bytes);
}

std::wstring format_filetime(uint64_t ft) {
    if (ft == 0) return L"-";
    FILETIME f{};
    f.dwLowDateTime = static_cast<DWORD>(ft & 0xFFFFFFFFull);
    f.dwHighDateTime = static_cast<DWORD>((ft >> 32) & 0xFFFFFFFFull);
    FILETIME local_f{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&f, &local_f) || !FileTimeToSystemTime(&local_f, &st)) {
        return L"-";
    }
    wchar_t buf[64]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%04u-%02u-%02u %02u:%02u",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

std::wstring format_count(uint64_t n) {
    if (n >= 1000000ull) {
        wchar_t buf[32]{};
        std::swprintf(buf, ARRAYSIZE(buf), L"%.2fM", static_cast<double>(n) / 1000000.0);
        return buf;
    }
    wchar_t raw[32]{};
    std::swprintf(raw, ARRAYSIZE(raw), L"%llu", static_cast<unsigned long long>(n));
    std::wstring s(raw);
    if (s.size() <= 3) return s;
    std::wstring out;
    out.reserve(s.size() + (s.size() - 1) / 3);
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0) out.push_back(L',');
        out.push_back(s[i]);
    }
    return out;
}

std::wstring format_duration(double sec) {
    wchar_t buf[32]{};
    if (sec < 10.0) std::swprintf(buf, ARRAYSIZE(buf), L"%.2f s", sec);
    else std::swprintf(buf, ARRAYSIZE(buf), L"%.1f s", sec);
    return buf;
}

std::wstring format_signed_delta(int64_t d) {
    wchar_t buf[32]{};
    if (d > 0) std::swprintf(buf, ARRAYSIZE(buf), L"+%lld", static_cast<long long>(d));
    else std::swprintf(buf, ARRAYSIZE(buf), L"%lld", static_cast<long long>(d));
    return buf;
}

std::wstring format_elapsed_clock(uint64_t ms) {
    uint64_t sec = ms / 1000;
    uint64_t min = sec / 60;
    uint64_t rem_s = sec % 60;
    uint64_t tenth = (ms % 1000) / 100;
    wchar_t buf[32]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%02llu:%02llu.%llu",
        static_cast<unsigned long long>(min),
        static_cast<unsigned long long>(rem_s),
        static_cast<unsigned long long>(tenth));
    return buf;
}

std::wstring format_abi_version(uint32_t abi) {
    wchar_t buf[32]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%u.%u.%u",
        (abi >> 16) & 0xFFu, (abi >> 8) & 0xFFu, abi & 0xFFu);
    return buf;
}

std::wstring leaf_name(std::wstring_view path) {
    if (path.empty()) return {};
    std::filesystem::path p(path);
    std::wstring fn = p.filename().wstring();
    return fn.empty() ? std::wstring(path) : fn;
}

std::wstring to_lower_copy(std::wstring_view s) {
    std::wstring out;
    out.resize(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        out[i] = static_cast<wchar_t>(std::towlower(s[i]));
    }
    return out;
}

std::vector<std::wstring> split_tokens(std::wstring_view query) {
    std::vector<std::wstring> tokens;
    std::wstring cur;
    auto flush = [&]() {
        if (cur.empty()) return;
        std::wstring low = to_lower_copy(cur);
        if (std::find(tokens.begin(), tokens.end(), low) == tokens.end()) {
            tokens.push_back(std::move(low));
        }
        cur.clear();
    };
    for (wchar_t c : query) {
        if (c == L' ' || c == L'\t' || c == L'\u3000') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
    return tokens;
}

std::vector<TextRange> find_highlight_ranges(
    std::wstring_view text,
    const std::vector<std::wstring>& lower_tokens)
{
    std::vector<TextRange> raw;
    if (text.empty() || lower_tokens.empty()) return raw;

    std::wstring lower_text = to_lower_copy(text);
    for (const auto& tok : lower_tokens) {
        if (tok.empty()) continue;
        size_t pos = 0;
        while ((pos = lower_text.find(tok, pos)) != std::wstring::npos) {
            raw.push_back(TextRange{
                static_cast<uint32_t>(pos),
                static_cast<uint32_t>(tok.size())
            });
            pos += tok.size();
        }
    }
    if (raw.size() <= 1) return raw;

    std::sort(raw.begin(), raw.end(), [](const TextRange& a, const TextRange& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.length > b.length;
    });

    std::vector<TextRange> merged;
    merged.reserve(raw.size());
    merged.push_back(raw[0]);
    for (size_t i = 1; i < raw.size(); ++i) {
        TextRange& back = merged.back();
        uint32_t back_end = back.start + back.length;
        uint32_t cur_end = raw[i].start + raw[i].length;
        if (raw[i].start <= back_end) {
            if (cur_end > back_end) {
                back.length = cur_end - back.start;
            }
        } else {
            merged.push_back(raw[i]);
        }
    }
    return merged;
}

const wchar_t* match_field_label(uint32_t f) noexcept {
    switch (f) {
        case GS_KEY_PHYSICAL_NAME:    return L"物理名称";
        case GS_KEY_DATASET_ALIAS:    return L"数据集别名";
        case GS_KEY_STANDARD_SYNONYM: return L"行业同义词";
        case GS_KEY_USER_ALIAS:       return L"用户别名";
        default:                      return L"路径 / 文件名";
    }
}

const wchar_t* sort_mode_label(SortMode m) noexcept {
    switch (m) {
        case SortMode::NameAsc:  return L"名称 A→Z";
        case SortMode::NameDesc: return L"名称 Z→A";
        case SortMode::SizeDesc: return L"大小 ↓";
        case SortMode::SizeAsc:  return L"大小 ↑";
        case SortMode::TimeDesc: return L"时间 ↓";
        case SortMode::TimeAsc:  return L"时间 ↑";
        default:                 return L"相关度";
    }
}

const wchar_t* geom_name(uint32_t g) noexcept {
    switch (g) {
        case GS_GEOM_POINT:      return L"点 (Point)";
        case GS_GEOM_POLYLINE:   return L"线 (Polyline)";
        case GS_GEOM_POLYGON:    return L"面 (Polygon)";
        case GS_GEOM_MULTIPOINT: return L"多点 (MultiPoint)";
        case GS_GEOM_MULTIPATCH: return L"多面体 (MultiPatch)";
        case GS_GEOM_TABLE:      return L"属性表 (Table)";
        default:                 return L"未知";
    }
}

const wchar_t* kind_badge_text(
    gs_asset_kind kind,
    gs_container_type container_type,
    uint32_t dataset_geometry) noexcept
{
    if (kind == GS_ASSET_GIS_DATASET) {
        switch (dataset_geometry) {
            case GS_GEOM_POINT:
            case GS_GEOM_MULTIPOINT: return L"点图层";
            case GS_GEOM_POLYLINE:   return L"线图层";
            case GS_GEOM_POLYGON:    return L"面图层";
            case GS_GEOM_MULTIPATCH: return L"多面体";
            case GS_GEOM_TABLE:      return L"属性表";
            default:                 return L"数据集";
        }
    }
    if (kind == GS_ASSET_GIS_CONTAINER) {
        switch (container_type) {
            case GS_CONTAINER_FILEGDB:     return L"FileGDB";
            case GS_CONTAINER_PERSONALGDB: return L"PGeo";
            default:                       return L"Shapefile";
        }
    }
    if (kind == GS_ASSET_DIRECTORY) return L"文件夹";
    return L"文件";
}

bool row_matches_file_lens(gs_file_class fc, int chip) noexcept {
    if (chip == static_cast<int>(AssetLens::GisFiles)) {
        return fc == GS_FILE_CLASS_GIS_PROJECT
            || fc == GS_FILE_CLASS_GIS_LAYER
            || fc == GS_FILE_CLASS_GIS_RASTER
            || fc == GS_FILE_CLASS_GIS_TOOL;
    }
    if (chip == static_cast<int>(AssetLens::Documents)) {
        return fc == GS_FILE_CLASS_DOCUMENT
            || fc == GS_FILE_CLASS_SPREADSHEET
            || fc == GS_FILE_CLASS_ARCHIVE
            || fc == GS_FILE_CLASS_IMAGE;
    }
    if (chip == static_cast<int>(AssetLens::ScriptsOther)) {
        return fc == GS_FILE_CLASS_SCRIPT
            || fc == GS_FILE_CLASS_DIRECTORY
            || fc == GS_FILE_CLASS_GENERAL
            || fc == GS_FILE_CLASS_OTHER
            || fc == GS_FILE_CLASS_UNKNOWN;
    }
    return true;
}

bool row_matches_geom(gs_asset_kind kind, uint32_t dataset_geometry, GeomFilter gf) noexcept {
    if (gf == GeomFilter::All || kind != GS_ASSET_GIS_DATASET) return true;
    switch (gf) {
        case GeomFilter::Polygon:  return dataset_geometry == GS_GEOM_POLYGON;
        case GeomFilter::Polyline: return dataset_geometry == GS_GEOM_POLYLINE;
        case GeomFilter::Point:    return dataset_geometry == GS_GEOM_POINT || dataset_geometry == GS_GEOM_MULTIPOINT;
        case GeomFilter::Table:    return dataset_geometry == GS_GEOM_TABLE;
        default:                   return true;
    }
}

} // namespace gsnative
