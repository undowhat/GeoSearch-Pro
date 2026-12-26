#include "AppSettings.h"

#include <geosearch/geosearch.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace gsnative {

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"GeoSearchNative";

int read_int(const wchar_t* file, const wchar_t* sec, const wchar_t* key, int def) {
    return static_cast<int>(GetPrivateProfileIntW(sec, key, def, file));
}

void write_int(const wchar_t* file, const wchar_t* sec, const wchar_t* key, int val) {
    wchar_t buf[32]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%d", val);
    WritePrivateProfileStringW(sec, key, buf, file);
}

std::wstring read_str(const wchar_t* file, const wchar_t* sec, const wchar_t* key) {
    wchar_t buf[1024]{};
    GetPrivateProfileStringW(sec, key, L"", buf, ARRAYSIZE(buf), file);
    return buf;
}

std::wstring strip_quotes(std::wstring s) {
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

} // namespace

std::wstring AppSettings::settings_file_path() {
    wchar_t base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    std::filesystem::path dir = (n > 0 && n < MAX_PATH)
        ? (std::filesystem::path(std::wstring(base, n)) / L"GeoSearch")
        : std::filesystem::path(L".");
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / L"settings.ini").wstring();
}

void AppSettings::load() {
    load_from(settings_file_path());
    startup_with_windows = is_autostart_enabled();
}

void AppSettings::save() const {
    save_to(settings_file_path());
}

void AppSettings::load_from(const std::wstring& path) {
    const wchar_t* f = path.c_str();

    theme_mode = static_cast<ThemeMode>(std::clamp(read_int(f, L"General", L"ThemeMode", 0), 0, 2));
    close_to_tray = read_int(f, L"General", L"CloseToTray", 1) != 0;
    hotkey_mode = static_cast<HotkeyMode>(std::clamp(read_int(f, L"General", L"HotkeyMode", 0), 0, 1));

    default_chip = std::clamp(read_int(f, L"Search", L"DefaultChip", 0), 0, 5);
    int lim = read_int(f, L"Search", L"ResultLimit", 500);
    if (lim < 50 || lim > 1000) lim = 500;
    result_limit = static_cast<uint32_t>(lim);
    smart_search = read_int(f, L"Search", L"SmartSearch", 1) != 0;
    dict_expansion = read_int(f, L"Search", L"DictExpansion", 1) != 0;
    pinyin_search = read_int(f, L"Search", L"PinyinSearch", 1) != 0;
    fuzzy_recovery = read_int(f, L"Search", L"FuzzyRecovery", 1) != 0;
    show_internal_components = read_int(f, L"Search", L"ShowInternalComponents", 0) != 0;

    win_x = read_int(f, L"Window", L"X", CW_USEDEFAULT);
    win_y = read_int(f, L"Window", L"Y", CW_USEDEFAULT);
    win_w = std::max(0, read_int(f, L"Window", L"Width", 0));
    win_h = std::max(0, read_int(f, L"Window", L"Height", 0));
    win_maximized = read_int(f, L"Window", L"Maximized", 0) != 0;

    recent_searches.clear();
    int count = std::clamp(read_int(f, L"History", L"Count", 0), 0, static_cast<int>(kMaxRecentSearches));
    for (int i = 0; i < count; ++i) {
        wchar_t key[32]{};
        std::swprintf(key, ARRAYSIZE(key), L"Item%d", i);
        std::wstring s = read_str(f, L"History", key);
        if (!s.empty()) recent_searches.push_back(std::move(s));
    }
}

void AppSettings::save_to(const std::wstring& path) const {
    std::error_code ec;
    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);

    const wchar_t* f = path.c_str();

    write_int(f, L"General", L"ThemeMode", static_cast<int>(theme_mode));
    write_int(f, L"General", L"CloseToTray", close_to_tray ? 1 : 0);
    write_int(f, L"General", L"HotkeyMode", static_cast<int>(hotkey_mode));

    write_int(f, L"Search", L"DefaultChip", default_chip);
    write_int(f, L"Search", L"ResultLimit", static_cast<int>(result_limit));
    write_int(f, L"Search", L"SmartSearch", smart_search ? 1 : 0);
    write_int(f, L"Search", L"DictExpansion", dict_expansion ? 1 : 0);
    write_int(f, L"Search", L"PinyinSearch", pinyin_search ? 1 : 0);
    write_int(f, L"Search", L"FuzzyRecovery", fuzzy_recovery ? 1 : 0);
    write_int(f, L"Search", L"ShowInternalComponents", show_internal_components ? 1 : 0);

    if (win_w > 0 && win_h > 0) {
        write_int(f, L"Window", L"X", win_x);
        write_int(f, L"Window", L"Y", win_y);
        write_int(f, L"Window", L"Width", win_w);
        write_int(f, L"Window", L"Height", win_h);
        write_int(f, L"Window", L"Maximized", win_maximized ? 1 : 0);
    }

    const size_t count = std::min(recent_searches.size(), kMaxRecentSearches);
    write_int(f, L"History", L"Count", static_cast<int>(count));
    for (size_t i = 0; i < count; ++i) {
        wchar_t key[32]{};
        std::swprintf(key, ARRAYSIZE(key), L"Item%u", static_cast<unsigned>(i));
        WritePrivateProfileStringW(L"History", key, recent_searches[i].c_str(), f);
    }
    // Clear trailing stale keys so deleted/cleared history never lingers on disk.
    for (size_t i = count; i < kMaxRecentSearches; ++i) {
        wchar_t key[32]{};
        std::swprintf(key, ARRAYSIZE(key), L"Item%u", static_cast<unsigned>(i));
        WritePrivateProfileStringW(L"History", key, nullptr, f);
    }
    // Clean up legacy buggy key produced by older wsprintfW("%zu") versions.
    WritePrivateProfileStringW(L"History", L"Itemzu", nullptr, f);
}

void AppSettings::add_recent_search(const std::wstring& query) {
    size_t start = 0;
    size_t end = query.size();
    auto is_ws = [](wchar_t c) noexcept {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'\u3000';
    };
    while (start < end && is_ws(query[start])) ++start;
    while (end > start && is_ws(query[end - 1])) --end;
    if (end - start < 2) return;

    std::wstring trimmed = query.substr(start, end - start);
    recent_searches.erase(
        std::remove_if(recent_searches.begin(), recent_searches.end(),
            [&](const std::wstring& s) { return _wcsicmp(s.c_str(), trimmed.c_str()) == 0; }),
        recent_searches.end());
    recent_searches.insert(recent_searches.begin(), std::move(trimmed));
    if (recent_searches.size() > kMaxRecentSearches) {
        recent_searches.resize(kMaxRecentSearches);
    }
}

bool AppSettings::remove_recent_search(size_t index) {
    if (index >= recent_searches.size()) return false;
    recent_searches.erase(recent_searches.begin() + static_cast<ptrdiff_t>(index));
    return true;
}

void AppSettings::clear_recent_searches() {
    recent_searches.clear();
}

bool AppSettings::is_autostart_enabled() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t exe_path[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    std::wstring reg_exe = strip_quotes(buf);
    return _wcsicmp(reg_exe.c_str(), exe_path) == 0;
}

bool AppSettings::set_autostart_enabled(bool enabled) {
    HKEY hkey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enabled) {
        wchar_t exe_path[MAX_PATH]{};
        DWORD n = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            std::wstring cmd = L"\"" + std::wstring(exe_path, n) + L"\"";
            ok = RegSetValueExW(hkey, kRunValueName, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(cmd.c_str()),
                static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
        }
    } else {
        LSTATUS st = RegDeleteValueW(hkey, kRunValueName);
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hkey);
    return ok;
}

uint32_t AppSettings::build_search_flags() const noexcept {
    uint32_t flags = 0;
    if (show_internal_components) flags |= GS_ASSET_SEARCH_FLAG_SHOW_INTERNAL_COMPONENTS;
    if (!smart_search) {
        flags |= GS_ASSET_SEARCH_FLAG_SMART_DISABLED;
    } else {
        if (!dict_expansion) flags |= GS_ASSET_SEARCH_FLAG_DICT_DISABLED;
        if (!pinyin_search)  flags |= GS_ASSET_SEARCH_FLAG_PINYIN_DISABLED;
        if (!fuzzy_recovery) flags |= GS_ASSET_SEARCH_FLAG_FUZZY_DISABLED;
    }
    return flags;
}

} // namespace gsnative
