#include "../src/app/AppSettings.h"
#include "../src/app/Formatters.h"

#include <windows.h>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, msg);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_formatters() {
    CHECK(gsnative::format_bytes(0) == L"-");
    CHECK(gsnative::format_bytes(512) == L"512 B");
    CHECK(gsnative::format_bytes(1024) == L"1.0 KB");
    CHECK(gsnative::format_bytes(1024ull * 1024ull * 2ull) == L"2.0 MB");
    CHECK(gsnative::format_bytes_short(0) == L"0 B");

    CHECK(gsnative::format_count(0) == L"0");
    CHECK(gsnative::format_count(999) == L"999");
    CHECK(gsnative::format_count(1000) == L"1,000");
    CHECK(gsnative::format_count(1234567) == L"1.23M");

    CHECK(gsnative::format_signed_delta(5) == L"+5");
    CHECK(gsnative::format_signed_delta(0) == L"0");
    CHECK(gsnative::format_signed_delta(-3) == L"-3");

    CHECK(gsnative::format_elapsed_clock(65300) == L"01:05.3");
    CHECK(gsnative::format_abi_version(GS_ABI_VERSION) == L"0.8.2");
    CHECK(gsnative::leaf_name(L"E:\\Geo\\Data\\parcels.gdb") == L"parcels.gdb");
}

void test_tokens_and_highlights() {
    auto toks = gsnative::split_tokens(L"  DLTB   dltb\u3000图斑  ");
    CHECK(toks.size() == 2);
    CHECK(toks[0] == L"dltb");
    CHECK(toks[1] == L"图斑");

    // Overlapping tokens must merge cleanly without double-painting.
    auto ov_toks = gsnative::split_tokens(L"land landuse");
    auto ranges = gsnative::find_highlight_ranges(L"My_LandUse_2025", ov_toks);
    CHECK(ranges.size() == 1);
    CHECK(ranges[0].start == 3);
    CHECK(ranges[0].length == 7);

    auto multi_toks = gsnative::split_tokens(L"dl 2025");
    auto mr = gsnative::find_highlight_ranges(L"DLTB_2025_DL", multi_toks);
    CHECK(mr.size() == 3);
    CHECK(mr[0].start == 0 && mr[0].length == 2);
    CHECK(mr[1].start == 5 && mr[1].length == 4);
    CHECK(mr[2].start == 10 && mr[2].length == 2);
}

void test_filters_and_badges() {
    CHECK(gsnative::row_matches_file_lens(GS_FILE_CLASS_GIS_PROJECT, static_cast<int>(gsnative::AssetLens::GisFiles)));
    CHECK(!gsnative::row_matches_file_lens(GS_FILE_CLASS_DOCUMENT, static_cast<int>(gsnative::AssetLens::GisFiles)));
    CHECK(gsnative::row_matches_file_lens(GS_FILE_CLASS_DOCUMENT, static_cast<int>(gsnative::AssetLens::Documents)));
    CHECK(gsnative::row_matches_file_lens(GS_FILE_CLASS_SCRIPT, static_cast<int>(gsnative::AssetLens::ScriptsOther)));

    CHECK(gsnative::row_matches_geom(GS_ASSET_GIS_DATASET, GS_GEOM_POLYGON, gsnative::GeomFilter::Polygon));
    CHECK(!gsnative::row_matches_geom(GS_ASSET_GIS_DATASET, GS_GEOM_POLYLINE, gsnative::GeomFilter::Polygon));
    CHECK(gsnative::row_matches_geom(GS_ASSET_GIS_DATASET, GS_GEOM_MULTIPOINT, gsnative::GeomFilter::Point));
    CHECK(gsnative::row_matches_geom(GS_ASSET_GIS_DATASET, GS_GEOM_TABLE, gsnative::GeomFilter::Table));
    CHECK(!gsnative::row_matches_geom(GS_ASSET_GIS_DATASET, GS_GEOM_POLYGON, gsnative::GeomFilter::Table));

    CHECK(std::wstring(gsnative::kind_badge_text(GS_ASSET_GIS_DATASET, GS_CONTAINER_FILEGDB, GS_GEOM_POLYGON)) == L"面图层");
    CHECK(std::wstring(gsnative::kind_badge_text(GS_ASSET_GIS_DATASET, GS_CONTAINER_FILEGDB, GS_GEOM_TABLE)) == L"属性表");
    CHECK(std::wstring(gsnative::kind_badge_text(GS_ASSET_GIS_CONTAINER, GS_CONTAINER_FILEGDB, 0)) == L"FileGDB");
    CHECK(std::wstring(gsnative::kind_badge_text(GS_ASSET_DIRECTORY, GS_CONTAINER_SHAPEFILE, 0)) == L"文件夹");
}

void test_settings_round_trip() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    std::filesystem::path ini_path = std::filesystem::path(tmp) / L"gs_native_unit_test_settings.ini";
    std::error_code ec;
    std::filesystem::remove(ini_path, ec);

    // Seed a legacy buggy Itemzu key to verify save_to cleans it up.
    WritePrivateProfileStringW(L"History", L"Itemzu", L"stale_bug_entry", ini_path.c_str());

    gsnative::AppSettings s;
    s.theme_mode = gsnative::ThemeMode::Dark;
    s.close_to_tray = false;
    s.hotkey_mode = gsnative::HotkeyMode::AltSpace;
    s.default_chip = 2;
    s.result_limit = 250;
    s.smart_search = true;
    s.dict_expansion = false;
    s.pinyin_search = true;
    s.fuzzy_recovery = false;
    s.show_internal_components = true;
    s.win_x = 120;
    s.win_y = 80;
    s.win_w = 1280;
    s.win_h = 800;
    s.win_maximized = true;

    // Add 24 items including CJK + ASCII + whitespace + duplicates -> must keep 20 unique MRU items.
    for (int i = 0; i < 24; ++i) {
        s.add_recent_search(L"图斑查询_" + std::to_wstring(i));
    }
    s.add_recent_search(L"  DLTB\u3000");
    s.add_recent_search(L"dltb"); // duplicate case-insensitive -> moves to front without duplicating
    s.add_recent_search(L" a ");  // trimmed length < 2 ignored

    CHECK(s.recent_searches.size() == 20);
    CHECK(s.recent_searches[0] == L"dltb");
    CHECK(s.recent_searches[1] == L"图斑查询_23");

    const uint32_t expected_flags =
        GS_ASSET_SEARCH_FLAG_SHOW_INTERNAL_COMPONENTS |
        GS_ASSET_SEARCH_FLAG_DICT_DISABLED |
        GS_ASSET_SEARCH_FLAG_FUZZY_DISABLED;
    CHECK(s.build_search_flags() == expected_flags);

    s.save_to(ini_path.wstring());

    // Confirm legacy buggy Itemzu key was removed.
    wchar_t legacy_buf[64]{};
    GetPrivateProfileStringW(L"History", L"Itemzu", L"", legacy_buf, ARRAYSIZE(legacy_buf), ini_path.c_str());
    CHECK(legacy_buf[0] == L'\0');

    gsnative::AppSettings loaded;
    loaded.load_from(ini_path.wstring());

    CHECK(loaded.theme_mode == gsnative::ThemeMode::Dark);
    CHECK(loaded.close_to_tray == false);
    CHECK(loaded.hotkey_mode == gsnative::HotkeyMode::AltSpace);
    CHECK(loaded.default_chip == 2);
    CHECK(loaded.result_limit == 250);
    CHECK(loaded.dict_expansion == false);
    CHECK(loaded.pinyin_search == true);
    CHECK(loaded.fuzzy_recovery == false);
    CHECK(loaded.show_internal_components == true);
    CHECK(loaded.win_x == 120 && loaded.win_y == 80 && loaded.win_w == 1280 && loaded.win_h == 800);
    CHECK(loaded.win_maximized == true);
    CHECK(loaded.recent_searches.size() == 20);
    CHECK(loaded.recent_searches[0] == L"dltb");
    CHECK(loaded.recent_searches[1] == L"图斑查询_23");
    CHECK(loaded.recent_searches[19] == L"图斑查询_5");

    // Single-item removal must persist cleanly.
    CHECK(loaded.remove_recent_search(1));
    CHECK(!loaded.remove_recent_search(999));
    loaded.save_to(ini_path.wstring());
    gsnative::AppSettings after_del;
    after_del.load_from(ini_path.wstring());
    CHECK(after_del.recent_searches.size() == 19);
    CHECK(after_del.recent_searches[0] == L"dltb");
    CHECK(after_del.recent_searches[1] == L"图斑查询_22");

    // Clearing history must wipe stale trailing Item* keys.
    after_del.clear_recent_searches();
    after_del.save_to(ini_path.wstring());
    gsnative::AppSettings after_clear;
    after_clear.load_from(ini_path.wstring());
    CHECK(after_clear.recent_searches.empty());

    std::filesystem::remove(ini_path, ec);
}

} // namespace

int main() {
    test_formatters();
    test_tokens_and_highlights();
    test_filters_and_badges();
    test_settings_round_trip();

    if (g_failures == 0) {
        std::printf("All GeoSearchNative unit tests passed.\n");
        return 0;
    }
    std::fprintf(stderr, "%d test check(s) failed.\n", g_failures);
    return 1;
}
