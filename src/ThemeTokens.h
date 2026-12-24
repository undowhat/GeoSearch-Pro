#pragma once

#include <d2d1.h>
#include <windows.h>

namespace gsnative {

// Refined Fluent 2 Design System Tokens (clean, layered, crisp hierarchy in both Light & Dark)
struct ThemeTokens {
    bool is_dark{false};

    D2D1_COLOR_F surface{};        // Main window canvas
    D2D1_COLOR_F surface_subtle{}; // Subtle chrome / drawer / status bar
    D2D1_COLOR_F card{};           // Elevated card / search box fill
    D2D1_COLOR_F card_border{};    // Delicate hairline border
    D2D1_COLOR_F text{};           // Primary text
    D2D1_COLOR_F muted{};          // Secondary / metadata text
    D2D1_COLOR_F placeholder{};    // Search box cue text
    D2D1_COLOR_F line{};           // Divider line
    D2D1_COLOR_F accent{};         // Primary Fluent accent
    D2D1_COLOR_F accent_hover{};   // Accent button hover
    D2D1_COLOR_F accent_soft{};    // Highlight / chip selected background
    D2D1_COLOR_F hover{};          // Row / button hover fill
    D2D1_COLOR_F selection{};      // Row selected fill

    // Semantic GIS icon accents
    D2D1_COLOR_F icon_shp{};
    D2D1_COLOR_F icon_gdb{};
    D2D1_COLOR_F icon_mdb{};
    D2D1_COLOR_F icon_file{};
    D2D1_COLOR_F icon_dir{};

    static constexpr float kRadiusSmall  = 6.0f;
    static constexpr float kRadiusMedium = 10.0f;
    static constexpr float kRadiusLarge  = 14.0f;

    static constexpr D2D1_COLOR_F rgba(unsigned int hex, float a = 1.0f) noexcept {
        return D2D1_COLOR_F{
            ((hex >> 16) & 0xFF) / 255.0f,
            ((hex >> 8)  & 0xFF) / 255.0f,
            ( hex        & 0xFF) / 255.0f,
            a
        };
    }

    static ThemeTokens light() noexcept {
        ThemeTokens t{};
        t.is_dark        = false;
        t.surface        = rgba(0xF6F7F9, 1.00f);
        t.surface_subtle = rgba(0xEFF1F5, 1.00f);
        t.card           = rgba(0xFFFFFF, 1.00f);
        t.card_border    = rgba(0x0F172A, 0.08f);
        t.text           = rgba(0x16181D, 1.00f);
        t.muted          = rgba(0x5E6673, 1.00f);
        t.placeholder    = rgba(0x8A92A0, 1.00f);
        t.line           = rgba(0x0F172A, 0.065f);
        t.accent         = rgba(0x0067C0, 1.00f);
        t.accent_hover   = rgba(0x005BA9, 1.00f);
        t.accent_soft    = rgba(0x0067C0, 0.11f);
        t.hover          = rgba(0x0F172A, 0.04f);
        t.selection      = rgba(0x0067C0, 0.13f);
        t.icon_shp       = rgba(0x0F7B6C, 1.00f);
        t.icon_gdb       = rgba(0x0067C0, 1.00f);
        t.icon_mdb       = rgba(0xB4620A, 1.00f);
        t.icon_file      = rgba(0x5A6473, 1.00f);
        t.icon_dir       = rgba(0xD49A2A, 1.00f);
        return t;
    }

    static ThemeTokens dark() noexcept {
        ThemeTokens t{};
        t.is_dark        = true;
        t.surface        = rgba(0x191B1F, 1.00f);
        t.surface_subtle = rgba(0x202328, 1.00f);
        t.card           = rgba(0x252830, 1.00f);
        t.card_border    = rgba(0xFFFFFF, 0.08f);
        t.text           = rgba(0xF1F3F6, 1.00f);
        t.muted          = rgba(0x98A1AE, 1.00f);
        t.placeholder    = rgba(0x6E7785, 1.00f);
        t.line           = rgba(0xFFFFFF, 0.065f);
        t.accent         = rgba(0x4CC2FF, 1.00f);
        t.accent_hover   = rgba(0x66CBFF, 1.00f);
        t.accent_soft    = rgba(0x4CC2FF, 0.16f);
        t.hover          = rgba(0xFFFFFF, 0.055f);
        t.selection      = rgba(0x4CC2FF, 0.20f);
        t.icon_shp       = rgba(0x3DD6B8, 1.00f);
        t.icon_gdb       = rgba(0x60B5FF, 1.00f);
        t.icon_mdb       = rgba(0xF0A854, 1.00f);
        t.icon_file      = rgba(0x9CA3AF, 1.00f);
        t.icon_dir       = rgba(0xF2C94C, 1.00f);
        return t;
    }

    static bool is_system_dark_mode() noexcept {
        DWORD value = 1;
        DWORD size = sizeof(value);
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme",
                RRF_RT_REG_DWORD,
                nullptr,
                &value,
                &size) == ERROR_SUCCESS) {
            return value == 0;
        }
        return false;
    }

    static ThemeTokens from_system() noexcept {
        return is_system_dark_mode() ? dark() : light();
    }
};

} // namespace gsnative
