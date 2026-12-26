#include "D2DContext.h"

#include <dwmapi.h>
#include <algorithm>
#include <cmath>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace gsnative {

IDWriteTextLayout* TextLayoutCache::get_or_create(
    IDWriteFactory* dwrite_factory,
    IDWriteTextFormat* fmt,
    const std::wstring& text,
    float max_w,
    float max_h)
{
    if (!dwrite_factory || !fmt || text.empty()) return nullptr;
    CacheKey key{fmt, text};
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        return it->second.Get();
    }
    if (entries_.size() >= kMaxEntries) {
        entries_.clear();
    }
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_factory->CreateTextLayout(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            fmt,
            std::max(1.0f, max_w),
            std::max(1.0f, max_h),
            layout.GetAddressOf()))) {
        return nullptr;
    }
    auto* raw = layout.Get();
    entries_.emplace(std::move(key), std::move(layout));
    return raw;
}

std::wstring D2DContext::resolve_first_installed_font(
    IDWriteFactory* factory,
    const wchar_t* const* candidates,
    size_t count,
    const wchar_t* fallback)
{
    if (!factory) return fallback;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> col;
    if (FAILED(factory->GetSystemFontCollection(col.GetAddressOf(), FALSE)) || !col) {
        return fallback;
    }
    for (size_t i = 0; i < count; ++i) {
        UINT32 idx = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(col->FindFamilyName(candidates[i], &idx, &exists)) && exists) {
            return candidates[i];
        }
    }
    return fallback;
}

bool D2DContext::apply_window_backdrop(
    HWND hwnd,
    bool is_dark,
    bool want_mica,
    COLORREF fallback_caption_rgb)
{
    if (!hwnd) return false;
    BOOL dark = is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    if (want_mica) {
        int backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
        if (SUCCEEDED(DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)))) {
            MARGINS m{-1, -1, -1, -1};
            if (SUCCEEDED(DwmExtendFrameIntoClientArea(hwnd, &m))) {
                return true;
            }
        }
    }

    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &fallback_caption_rgb, sizeof(fallback_caption_rgb));
    return false;
}

bool D2DContext::create_device_independent() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_factory_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwrite_factory_.ReleaseAndGetAddressOf())))) {
        return false;
    }
    CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(wic_factory_.ReleaseAndGetAddressOf()));

    static constexpr const wchar_t* kUiFonts[] = {
        L"Segoe UI Variable Text",
        L"Segoe UI",
        L"Microsoft YaHei UI"
    };
    static constexpr const wchar_t* kMonoFonts[] = {
        L"Cascadia Mono",
        L"Consolas",
        L"Courier New"
    };
    ui_font_family_ = resolve_first_installed_font(dwrite_factory_.Get(), kUiFonts, ARRAYSIZE(kUiFonts), L"Segoe UI");
    mono_font_family_ = resolve_first_installed_font(dwrite_factory_.Get(), kMonoFonts, ARRAYSIZE(kMonoFonts), L"Consolas");

    auto make_fmt = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size, IDWriteTextFormat** out, bool wrap = false) {
        dwrite_factory_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out);
        if (*out) {
            (*out)->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
            if (!wrap) {
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                (*out)->SetTrimming(&trim, nullptr);
            }
        }
    };

    const wchar_t* ui = ui_font_family_.c_str();
    const wchar_t* mono = mono_font_family_.c_str();
    make_fmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, fmt_title_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   13.0f, fmt_body_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, fmt_body_bold_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   12.5f, fmt_body_wrap_.ReleaseAndGetAddressOf(), true);
    make_fmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fmt_small_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fmt_small_wrap_.ReleaseAndGetAddressOf(), true);
    make_fmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 28.0f, fmt_metric_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_MEDIUM,    12.5f, fmt_center_.ReleaseAndGetAddressOf());
    make_fmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.0f, fmt_badge_.ReleaseAndGetAddressOf());
    make_fmt(mono, DWRITE_FONT_WEIGHT_REGULAR,   12.0f, fmt_mono_.ReleaseAndGetAddressOf(), true);

    if (fmt_center_) {
        fmt_center_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_center_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (fmt_badge_) {
        fmt_badge_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_badge_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (fmt_body_) fmt_body_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_body_bold_) fmt_body_bold_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_small_) fmt_small_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (fmt_title_) fmt_title_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return true;
}

bool D2DContext::create_device_resources(HWND hwnd, UINT dpi, bool mica_active) {
    if (rt_) return true;
    if (!d2d_factory_ || !hwnd) return false;

    RECT rc{};
    GetClientRect(hwnd, &rc);
    D2D1_SIZE_U sz = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(d2d_factory_->CreateHwndRenderTarget(rtp, D2D1::HwndRenderTargetProperties(hwnd, sz), rt_.GetAddressOf()))) {
        return false;
    }
    rt_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
    // ClearType produces color fringing over transparent Mica; use Grayscale there.
    rt_->SetTextAntialiasMode(mica_active ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f), brush_.GetAddressOf());
    layout_cache_.clear();
    return true;
}

void D2DContext::discard_device_resources() {
    layout_cache_.clear();
    donation_qr_bitmap_.Reset();
    app_icon_bitmap_.Reset();
    cached_bitmap_dpi_ = 0;
    qr_load_attempted_ = false;
    icon_load_attempted_ = false;
    brush_.Reset();
    rt_.Reset();
}

void D2DContext::resize(UINT width, UINT height) {
    if (rt_) {
        rt_->Resize(D2D1::SizeU(std::max<UINT>(1, width), std::max<UINT>(1, height)));
    }
}

void D2DContext::set_dpi(UINT dpi) {
    if (rt_) {
        rt_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
    }
    if (dpi != cached_bitmap_dpi_) {
        donation_qr_bitmap_.Reset();
        app_icon_bitmap_.Reset();
        cached_bitmap_dpi_ = 0;
        qr_load_attempted_ = false;
        icon_load_attempted_ = false;
    }
    layout_cache_.clear();
}

ID2D1Bitmap* D2DContext::get_donation_qr_bitmap(int res_id, UINT dpi, float target_dip) {
    if (cached_bitmap_dpi_ != 0 && dpi != cached_bitmap_dpi_) {
        donation_qr_bitmap_.Reset();
        app_icon_bitmap_.Reset();
        qr_load_attempted_ = false;
        icon_load_attempted_ = false;
    }
    if (donation_qr_bitmap_) return donation_qr_bitmap_.Get();
    if (qr_load_attempted_ || !rt_ || !wic_factory_) return nullptr;
    qr_load_attempted_ = true;
    cached_bitmap_dpi_ = (dpi > 0) ? dpi : 96;

    HMODULE hmod = GetModuleHandleW(nullptr);
    HRSRC hres = FindResourceW(hmod, MAKEINTRESOURCEW(res_id), RT_RCDATA);
    if (!hres) return nullptr;
    DWORD size = SizeofResource(hmod, hres);
    HGLOBAL hglob = LoadResource(hmod, hres);
    if (!hglob || size == 0) return nullptr;
    const void* raw = LockResource(hglob);
    if (!raw) return nullptr;

    Microsoft::WRL::ComPtr<IWICStream> stream;
    if (FAILED(wic_factory_->CreateStream(stream.GetAddressOf()))) return nullptr;
    if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(static_cast<const BYTE*>(raw)), size))) return nullptr;

    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic_factory_->CreateDecoderFromStream(
            stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf()))) {
        return nullptr;
    }
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return nullptr;

    UINT src_w = 0, src_h = 0;
    frame->GetSize(&src_w, &src_h);
    const UINT target_px = std::max<UINT>(64, static_cast<UINT>(std::lround(target_dip * (static_cast<float>(cached_bitmap_dpi_) / 96.0f))));
    Microsoft::WRL::ComPtr<IWICBitmapSource> source = frame;
    if (src_w > target_px && src_h > target_px) {
        Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wic_factory_->CreateBitmapScaler(scaler.GetAddressOf())) &&
            SUCCEEDED(scaler->Initialize(frame.Get(), target_px, target_px, WICBitmapInterpolationModeFant))) {
            source = scaler;
        }
    }

    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic_factory_->CreateFormatConverter(converter.GetAddressOf()))) return nullptr;
    if (FAILED(converter->Initialize(
            source.Get(),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }

    if (FAILED(rt_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, donation_qr_bitmap_.GetAddressOf()))) {
        return nullptr;
    }
    return donation_qr_bitmap_.Get();
}

ID2D1Bitmap* D2DContext::get_app_icon_bitmap(int res_id, UINT dpi, float target_dip) {
    if (cached_bitmap_dpi_ != 0 && dpi != cached_bitmap_dpi_) {
        donation_qr_bitmap_.Reset();
        app_icon_bitmap_.Reset();
        qr_load_attempted_ = false;
        icon_load_attempted_ = false;
    }
    if (app_icon_bitmap_) return app_icon_bitmap_.Get();
    if (icon_load_attempted_ || !rt_ || !wic_factory_) return nullptr;
    icon_load_attempted_ = true;
    cached_bitmap_dpi_ = (dpi > 0) ? dpi : 96;

    const int px = std::max<int>(16, static_cast<int>(std::lround(target_dip * (static_cast<float>(cached_bitmap_dpi_) / 96.0f))));
    HICON hicon = static_cast<HICON>(LoadImageW(
        GetModuleHandleW(nullptr),
        MAKEINTRESOURCEW(res_id),
        IMAGE_ICON,
        px,
        px,
        LR_DEFAULTCOLOR));
    if (!hicon) return nullptr;

    Microsoft::WRL::ComPtr<IWICBitmap> wic_bmp;
    HRESULT hr = wic_factory_->CreateBitmapFromHICON(hicon, wic_bmp.GetAddressOf());
    DestroyIcon(hicon);
    if (FAILED(hr)) return nullptr;

    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic_factory_->CreateFormatConverter(converter.GetAddressOf()))) return nullptr;
    if (FAILED(converter->Initialize(
            wic_bmp.Get(),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }

    if (FAILED(rt_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, app_icon_bitmap_.GetAddressOf()))) {
        return nullptr;
    }
    return app_icon_bitmap_.Get();
}

} // namespace gsnative
