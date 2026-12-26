#pragma once

#include <d2d1.h>
#include <windows.h>

namespace gsnative {

// Refined Fluent 2 Design System Tokens (clean, layered, crisp hierarchy in both Light & Dark)
struct ThemeTokens {
    bool is_dark{false};

    D2D1_COLOR_F surface{};               // Main window canvas (opaque fallback)
    D2D1_COLOR_F surface_mica_tint{};     // Subtle translucent tint over Windows 11 Mica
    D2D1_COLOR_F surface_subtle{};        // Subtle chrome / drawer / status bar
    D2D1_COLOR_F card{};                  // Elevated card / search box fill
    D2D1_COLOR_F card_hover{};            // Hovered card / button fill
    D2D1_COLOR_F card_pressed{};          // Pressed card / button fill
    D2D1_COLOR_F card_border{};           // Delicate hairline border
    D2D1_COLOR_F text{};                  // Primary text
    D2D1_COLOR_F muted{};                 // Secondary / metadata text
    D2D1_COLOR_F placeholder{};           // Search box cue text
    D2D1_COLOR_F disabled_text{};         // Disabled control label
    D2D1_COLOR_F line{};                  // Divider line
    D2D1_COLOR_F accent{};                // Primary Fluent accent
    D2D1_COLOR_F accent_hover{};          // Accent button hover
    D2D1_COLOR_F accent_pressed{};        // Accent button pressed
    D2D1_COLOR_F accent_soft{};           // Highlight / chip selected background
    D2D1_COLOR_F hover{};                 // Row / button hover fill
    D2D1_COLOR_F selection{};             // Row selected fill

    // Semantic status tokens
    D2D1_COLOR_F danger{};
    D2D1_COLOR_F danger_soft{};
    D2D1_COLOR_F success{};
    D2D1_COLOR_F success_soft{};
    D2D1_COLOR_F warning{};
    D2D1_COLOR_F warning_soft{};

    // Overlay scrollbar tokens
    D2D1_COLOR_F scrollbar_thumb{};
    D2D1_COLOR_F scrollbar_thumb_hover{};

    // Semantic GIS icon & badge accents
    D2D1_COLOR_F icon_shp{};
    D2D1_COLOR_F icon_gdb{};
    D2D1_COLOR_F icon_mdb{};
    D2D1_COLOR_F icon_file{};
    D2D1_COLOR_F icon_dir{};

    D2D1_COLOR_F badge_polygon{};
    D2D1_COLOR_F badge_polyline{};
    D2D1_COLOR_F badge_point{};
    D2D1_COLOR_F badge_table{};
    D2D1_COLOR_F badge_doc{};

    static constexpr float kRadiusSmall  = 6.0f;
    static constexpr float kRadiusMedium = 10.0f;
    static constexpr float kRadiusLarge  = 14.0f;

    static constexpr D2D1_COLOR_F rgba(unsigned int hex, float a = 1.0f) noexcept {
        return D2D1_COLOR_F{
            ((hex >> 16) & 0xFFu) / 255.0f,
            ((hex >> 8)  & 0xFFu) / 255.0f,
            ( hex        & 0xFFu) / 255.0f,
            a
        };
    }

    COLORREF edit_bg_colorref() const noexcept {
        return is_dark ? RGB(0x25, 0x28, 0x30) : RGB(0xFF, 0xFF, 0xFF);
    }

    COLORREF edit_text_colorref() const noexcept {
        return is_dark ? RGB(0xF1, 0xF3, 0xF6) : RGB(0x16, 0x18, 0x1D);
    }

    COLORREF caption_colorref() const noexcept {
        return is_dark ? RGB(0x19, 0x1B, 0x1F) : RGB(0xF6, 0xF7, 0xF9);
    }

    static ThemeTokens light() noexcept {
        ThemeTokens t{};
        t.is_dark               = false;
        t.surface               = rgba(0xF6F7F9, 1.00f);
        t.surface_mica_tint     = rgba(0xF6F7F9, 0.72f);
        t.surface_subtle        = rgba(0xEFF1F5, 0.90f);
        t.card                  = rgba(0xFFFFFF, 1.00f);
        t.card_hover            = rgba(0xF2F4F8, 1.00f);
        t.card_pressed          = rgba(0xE6EAF0, 1.00f);
        t.card_border           = rgba(0x0F172A, 0.085f);
        t.text                  = rgba(0x16181D, 1.00f);
        t.muted                 = rgba(0x5E6673, 1.00f);
        t.placeholder           = rgba(0x8A92A0, 1.00f);
        t.disabled_text         = rgba(0xA4AAB6, 1.00f);
        t.line                  = rgba(0x0F172A, 0.075f);
        t.accent                = rgba(0x0067C0, 1.00f);
        t.accent_hover          = rgba(0x005BA9, 1.00f);
        t.accent_pressed        = rgba(0x004E91, 1.00f);
        t.accent_soft           = rgba(0x0067C0, 0.11f);
        t.hover                 = rgba(0x0F172A, 0.045f);
        t.selection             = rgba(0x0067C0, 0.13f);

        t.danger                = rgba(0xC42B1C, 1.00f);
        t.danger_soft           = rgba(0xC42B1C, 0.11f);
        t.success               = rgba(0x0F7B6C, 1.00f);
        t.success_soft          = rgba(0x0F7B6C, 0.11f);
        t.warning               = rgba(0xB45309, 1.00f);
        t.warning_soft          = rgba(0xD97706, 0.12f);

        t.scrollbar_thumb       = rgba(0x0F172A, 0.24f);
        t.scrollbar_thumb_hover = rgba(0x0F172A, 0.44f);

        t.icon_shp              = rgba(0x0F7B6C, 1.00f);
        t.icon_gdb              = rgba(0x0067C0, 1.00f);
        t.icon_mdb              = rgba(0xB4620A, 1.00f);
        t.icon_file             = rgba(0x5A6473, 1.00f);
        t.icon_dir              = rgba(0xD49A2A, 1.00f);

        t.badge_polygon         = rgba(0x0F7B6C, 1.00f);
        t.badge_polyline        = rgba(0x0284C7, 1.00f);
        t.badge_point           = rgba(0xD97706, 1.00f);
        t.badge_table           = rgba(0x6D28D9, 1.00f);
        t.badge_doc             = rgba(0x475569, 1.00f);
        return t;
    }

    static ThemeTokens dark() noexcept {
        ThemeTokens t{};
        t.is_dark               = true;
        t.surface               = rgba(0x191B1F, 1.00f);
        t.surface_mica_tint     = rgba(0x191B1F, 0.68f);
        t.surface_subtle        = rgba(0x202328, 0.88f);
        t.card                  = rgba(0x252830, 1.00f);
        t.card_hover            = rgba(0x2D313B, 1.00f);
        t.card_pressed          = rgba(0x20232A, 1.00f);
        t.card_border           = rgba(0xFFFFFF, 0.085f);
        t.text                  = rgba(0xF1F3F6, 1.00f);
        t.muted                 = rgba(0x98A1AE, 1.00f);
        t.placeholder           = rgba(0x6E7785, 1.00f);
        t.disabled_text         = rgba(0x555D6B, 1.00f);
        t.line                  = rgba(0xFFFFFF, 0.075f);
        t.accent                = rgba(0x4CC2FF, 1.00f);
        t.accent_hover          = rgba(0x66CBFF, 1.00f);
        t.accent_pressed        = rgba(0x36B3F5, 1.00f);
        t.accent_soft           = rgba(0x4CC2FF, 0.17f);
        t.hover                 = rgba(0xFFFFFF, 0.06f);
        t.selection             = rgba(0x4CC2FF, 0.21f);

        t.danger                = rgba(0xFF7B72, 1.00f);
        t.danger_soft           = rgba(0xF85149, 0.20f);
        t.success               = rgba(0x3DD6B8, 1.00f);
        t.success_soft          = rgba(0x3DD6B8, 0.18f);
        t.warning               = rgba(0xFBBF24, 1.00f);
        t.warning_soft          = rgba(0xF59E0B, 0.20f);

        t.scrollbar_thumb       = rgba(0xFFFFFF, 0.22f);
        t.scrollbar_thumb_hover = rgba(0xFFFFFF, 0.42f);

        t.icon_shp              = rgba(0x3DD6B8, 1.00f);
        t.icon_gdb              = rgba(0x60B5FF, 1.00f);
        t.icon_mdb              = rgba(0xF0A854, 1.00f);
        t.icon_file             = rgba(0x9CA3AF, 1.00f);
        t.icon_dir              = rgba(0xF2C94C, 1.00f);

        t.badge_polygon         = rgba(0x3DD6B8, 1.00f);
        t.badge_polyline        = rgba(0x56CCF2, 1.00f);
        t.badge_point           = rgba(0xFBBF24, 1.00f);
        t.badge_table           = rgba(0xB794F4, 1.00f);
        t.badge_doc             = rgba(0xA3ADBC, 1.00f);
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
