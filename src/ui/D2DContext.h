#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace gsnative {

// Caches IDWriteTextLayout objects for visible list rows so scrolling & hover
// avoid reconstructing DirectWrite shaping/layout on every repaint.
class TextLayoutCache {
public:
    static constexpr size_t kMaxEntries = 128;

    void clear() noexcept {
        entries_.clear();
    }

    void reset_context(uint64_t generation, int width_bucket, UINT dpi) {
        if (generation != generation_ || width_bucket != width_bucket_ || dpi != dpi_) {
            entries_.clear();
            generation_ = generation;
            width_bucket_ = width_bucket;
            dpi_ = dpi;
        }
    }

    IDWriteTextLayout* get_or_create(
        IDWriteFactory* dwrite_factory,
        IDWriteTextFormat* fmt,
        const std::wstring& text,
        float max_w,
        float max_h);

private:
    struct CacheKey {
        const IDWriteTextFormat* fmt{nullptr};
        std::wstring text;
        bool operator==(const CacheKey& o) const noexcept {
            return fmt == o.fmt && text == o.text;
        }
    };
    struct CacheKeyHash {
        size_t operator()(const CacheKey& k) const noexcept {
            size_t h1 = std::hash<const void*>{}(k.fmt);
            size_t h2 = std::hash<std::wstring>{}(k.text);
            return h1 ^ (h2 + 0x9e3779b9u + (h1 << 6) + (h1 >> 2));
        }
    };

    uint64_t generation_{0};
    int width_bucket_{0};
    UINT dpi_{96};
    std::unordered_map<CacheKey, Microsoft::WRL::ComPtr<IDWriteTextLayout>, CacheKeyHash> entries_;
};

// Manages Direct2D/DirectWrite factories, resolved Win10/Win11 font families,
// shared text formats, HWND render target, and Windows 11 Mica backdrop detection.
class D2DContext {
public:
    bool create_device_independent();
    bool create_device_resources(HWND hwnd, UINT dpi, bool mica_active);
    void discard_device_resources();
    void resize(UINT width, UINT height);
    void set_dpi(UINT dpi);

    // Applies immersive dark mode, rounded corners, and optional Windows 11 Mica backdrop.
    // Returns true if true Mica system backdrop was enabled and extended into client area.
    static bool apply_window_backdrop(
        HWND hwnd,
        bool is_dark,
        bool want_mica,
        COLORREF fallback_caption_rgb);

    static std::wstring resolve_first_installed_font(
        IDWriteFactory* factory,
        const wchar_t* const* candidates,
        size_t count,
        const wchar_t* fallback);

    ID2D1Factory* d2d_factory() const noexcept { return d2d_factory_.Get(); }
    IDWriteFactory* dwrite_factory() const noexcept { return dwrite_factory_.Get(); }
    ID2D1HwndRenderTarget* rt() const noexcept { return rt_.Get(); }
    ID2D1SolidColorBrush* brush() const noexcept { return brush_.Get(); }

    IDWriteTextFormat* fmt_title() const noexcept { return fmt_title_.Get(); }
    IDWriteTextFormat* fmt_body() const noexcept { return fmt_body_.Get(); }
    IDWriteTextFormat* fmt_body_bold() const noexcept { return fmt_body_bold_.Get(); }
    IDWriteTextFormat* fmt_body_wrap() const noexcept { return fmt_body_wrap_.Get(); }
    IDWriteTextFormat* fmt_small() const noexcept { return fmt_small_.Get(); }
    IDWriteTextFormat* fmt_small_wrap() const noexcept { return fmt_small_wrap_.Get(); }
    IDWriteTextFormat* fmt_metric() const noexcept { return fmt_metric_.Get(); }
    IDWriteTextFormat* fmt_center() const noexcept { return fmt_center_.Get(); }
    IDWriteTextFormat* fmt_badge() const noexcept { return fmt_badge_.Get(); }
    IDWriteTextFormat* fmt_mono() const noexcept { return fmt_mono_.Get(); }

    const std::wstring& ui_font_family() const noexcept { return ui_font_family_; }
    const std::wstring& mono_font_family() const noexcept { return mono_font_family_; }

    TextLayoutCache& layout_cache() noexcept { return layout_cache_; }

    // Lazy device-dependent bitmaps (decoded via WIC, auto-released on discard/DPI change).
    ID2D1Bitmap* get_donation_qr_bitmap(int res_id, UINT dpi, float target_dip = 200.0f);
    ID2D1Bitmap* get_app_icon_bitmap(int res_id, UINT dpi, float target_dip = 48.0f);

private:
    std::wstring ui_font_family_{L"Segoe UI"};
    std::wstring mono_font_family_{L"Consolas"};

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_factory_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_factory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> donation_qr_bitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> app_icon_bitmap_;
    UINT cached_bitmap_dpi_{0};
    bool qr_load_attempted_{false};
    bool icon_load_attempted_{false};

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_bold_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_body_wrap_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_small_wrap_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_metric_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_center_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_badge_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_mono_;

    TextLayoutCache layout_cache_;
};

} // namespace gsnative
