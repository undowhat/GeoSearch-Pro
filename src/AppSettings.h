#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace gsnative {

enum class ThemeMode : int {
    System = 0,
    Light  = 1,
    Dark   = 2
};

enum class HotkeyMode : int {
    CtrlShiftF = 0,
    AltSpace   = 1
};

// Lightweight persistent settings backed by Windows native INI APIs (0 bytes third-party JSON overhead).
struct AppSettings {
    ThemeMode theme_mode{ThemeMode::System};
    bool close_to_tray{true};
    bool startup_with_windows{false};
    HotkeyMode hotkey_mode{HotkeyMode::CtrlShiftF};

    int default_chip{0}; // 0=All, 1=Datasets, 2=Containers, 3=GisFiles, 4=Docs, 5=ScriptsOther
    uint32_t result_limit{500};
    bool smart_search{true};
    bool dict_expansion{true};
    bool pinyin_search{true};
    bool fuzzy_recovery{true};
    bool show_internal_components{false};

    std::vector<std::wstring> recent_searches;

    static std::wstring settings_file_path();
    void load();
    void save() const;
    void add_recent_search(const std::wstring& query);

    static bool is_autostart_enabled();
    static bool set_autostart_enabled(bool enabled);

    uint32_t build_search_flags() const noexcept;
};

} // namespace gsnative
