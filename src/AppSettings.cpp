#include "AppSettings.h"

#include <geosearch/geosearch.h>
#include <algorithm>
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
    wsprintfW(buf, L"%d", val);
    WritePrivateProfileStringW(sec, key, buf, file);
}

std::wstring read_str(const wchar_t* file, const wchar_t* sec, const wchar_t* key) {
    wchar_t buf[1024]{};
    GetPrivateProfileStringW(sec, key, L"", buf, ARRAYSIZE(buf), file);
    return buf;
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
    std::wstring path = settings_file_path();
    const wchar_t* f = path.c_str();

    theme_mode = static_cast<ThemeMode>(std::clamp(read_int(f, L"General", L"ThemeMode", 0), 0, 2));
    close_to_tray = read_int(f, L"General", L"CloseToTray", 1) != 0;
    hotkey_mode = static_cast<HotkeyMode>(std::clamp(read_int(f, L"General", L"HotkeyMode", 0), 0, 1));
    startup_with_windows = is_autostart_enabled();

    default_chip = std::clamp(read_int(f, L"Search", L"DefaultChip", 0), 0, 3);
    int lim = read_int(f, L"Search", L"ResultLimit", 500);
    if (lim < 50 || lim > 1000) lim = 500;
    result_limit = static_cast<uint32_t>(lim);
    smart_search = read_int(f, L"Search", L"SmartSearch", 1) != 0;
    dict_expansion = read_int(f, L"Search", L"DictExpansion", 1) != 0;
    pinyin_search = read_int(f, L"Search", L"PinyinSearch", 1) != 0;
    fuzzy_recovery = read_int(f, L"Search", L"FuzzyRecovery", 1) != 0;
    show_internal_components = read_int(f, L"Search", L"ShowInternalComponents", 0) != 0;

    recent_searches.clear();
    int count = std::clamp(read_int(f, L"History", L"Count", 0), 0, 10);
    for (int i = 0; i < count; ++i) {
        wchar_t key[32]{};
        wsprintfW(key, L"Item%d", i);
        std::wstring s = read_str(f, L"History", key);
        if (!s.empty()) recent_searches.push_back(std::move(s));
    }
}

void AppSettings::save() const {
    std::wstring path = settings_file_path();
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

    write_int(f, L"History", L"Count", static_cast<int>(std::min<size_t>(recent_searches.size(), 10)));
    for (size_t i = 0; i < std::min<size_t>(recent_searches.size(), 10); ++i) {
        wchar_t key[32]{};
        wsprintfW(key, L"Item%zu", i);
        WritePrivateProfileStringW(L"History", key, recent_searches[i].c_str(), f);
    }
}

void AppSettings::add_recent_search(const std::wstring& query) {
    if (query.size() < 2) return;
    recent_searches.erase(
        std::remove_if(recent_searches.begin(), recent_searches.end(),
            [&](const std::wstring& s) { return _wcsicmp(s.c_str(), query.c_str()) == 0; }),
        recent_searches.end());
    recent_searches.insert(recent_searches.begin(), query);
    if (recent_searches.size() > 10) recent_searches.resize(10);
}

bool AppSettings::is_autostart_enabled() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD sz = sizeof(buf);
    return RegGetValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName, RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS;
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
