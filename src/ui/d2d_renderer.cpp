#include "ui/d2d_renderer.h"

#include <algorithm>
#include <cmath>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace PortPeekUi {

namespace {

uint64_t PackColorKey(const ColorRgba& c) {
    auto b = [](float v) -> uint64_t {
        if (v < 0.0f) return 0;
        if (v > 1.0f) return 255;
        return static_cast<uint64_t>(v * 255.0f + 0.5f);
    };
    return (b(c.r) << 24) | (b(c.g) << 16) | (b(c.b) << 8) | b(c.a);
}

std::wstring ApplyMiddleEllipsis(const std::wstring& s, size_t maxChars) {
    if (s.size() <= maxChars || maxChars < 7) return s;
    const size_t leftLen = (maxChars - 1) / 3;
    const size_t rightLen = maxChars - 1 - leftLen;
    return s.substr(0, leftLen) + L"\u2026" + s.substr(s.size() - rightLen);
}

} // namespace

D2DRenderer::D2DRenderer() = default;

D2DRenderer::~D2DRenderer() {
    DetachHwnd();
}

bool D2DRenderer::InitializeFactories() {
    if (m_factoriesReady) return true;

    D2D1_FACTORY_OPTIONS opts = {};
    HRESULT hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_SINGLE_THREADED,
        __uuidof(ID2D1Factory1),
        &opts,
        reinterpret_cast<void**>(m_d2dFactory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return false;

    hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(m_dwriteFactory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return false;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&m_wicFactory));

    static const wchar_t* const kUiFonts[] = {
        L"Segoe UI Variable Text",
        L"Segoe UI Variable Display",
        L"Segoe UI"
    };
    static const wchar_t* const kMonoFonts[] = {
        L"Cascadia Mono",
        L"Cascadia Code",
        L"Consolas",
        L"Courier New"
    };
    m_uiFontFamily = ResolveFontFamily(kUiFonts, 3, L"Segoe UI");
    m_monoFontFamily = ResolveFontFamily(kMonoFonts, 4, L"Consolas");

    m_factoriesReady = EnsureTextFormats();
    return m_factoriesReady;
}

std::wstring D2DRenderer::ResolveFontFamily(const wchar_t* const* candidates, size_t count, const wchar_t* fallback) {
    if (!m_dwriteFactory) return fallback;
    ComPtr<IDWriteFontCollection> coll;
    if (FAILED(m_dwriteFactory->GetSystemFontCollection(&coll, FALSE)) || !coll) {
        return fallback;
    }
    for (size_t i = 0; i < count; ++i) {
        UINT32 idx = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(coll->FindFamilyName(candidates[i], &idx, &exists)) && exists) {
            return candidates[i];
        }
    }
    return fallback;
}

bool D2DRenderer::EnsureTextFormats() {
    if (!m_dwriteFactory) return false;
    m_textFormats.clear();
    m_trimSigns.clear();

    auto make = [&](TextRole role, const std::wstring& family, float sizeDip, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> fmt;
        HRESULT hr = m_dwriteFactory->CreateTextFormat(
            family.c_str(),
            nullptr,
            weight,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            sizeDip,
            L"",
            &fmt);
        if (SUCCEEDED(hr) && fmt) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            m_textFormats[static_cast<int>(role)] = fmt;
            ComPtr<IDWriteInlineObject> sign;
            if (SUCCEEDED(m_dwriteFactory->CreateEllipsisTrimmingSign(fmt.Get(), &sign)) && sign) {
                m_trimSigns[static_cast<int>(role)] = sign;
            }
        }
    };

    make(TextRole::AppTitle,             m_uiFontFamily,   TypeScale::AppTitle,    DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(TextRole::SectionHeading,       m_uiFontFamily,   TypeScale::SectionHead, DWRITE_FONT_WEIGHT_MEDIUM);
    make(TextRole::ServiceTitle,         m_uiFontFamily,   TypeScale::ServiceName, DWRITE_FONT_WEIGHT_MEDIUM);
    make(TextRole::ServiceTitleSemibold, m_uiFontFamily,   TypeScale::ServiceName, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(TextRole::Body,                 m_uiFontFamily,   TypeScale::Body,        DWRITE_FONT_WEIGHT_NORMAL);
    make(TextRole::BodySemibold,         m_uiFontFamily,   TypeScale::Body,        DWRITE_FONT_WEIGHT_SEMI_BOLD);
    make(TextRole::Secondary,            m_uiFontFamily,   TypeScale::Secondary,   DWRITE_FONT_WEIGHT_NORMAL);
    make(TextRole::Keycap,               m_monoFontFamily, TypeScale::Keycap,      DWRITE_FONT_WEIGHT_MEDIUM);
    make(TextRole::PortMono,             m_monoFontFamily, TypeScale::PortMono,    DWRITE_FONT_WEIGHT_MEDIUM);
    make(TextRole::MonoSmall,            m_monoFontFamily, TypeScale::MonoSmall,   DWRITE_FONT_WEIGHT_NORMAL);

    // Create default ellipsis trimming sign bound to Body format.
    if (auto it = m_textFormats.find(static_cast<int>(TextRole::Body)); it != m_textFormats.end()) {
        m_ellipsisTrim.Reset();
        m_dwriteFactory->CreateEllipsisTrimmingSign(it->second.Get(), &m_ellipsisTrim);
    }

    return !m_textFormats.empty();
}

bool D2DRenderer::CreateHwndTarget(UINT widthPx, UINT heightPx) {
    if (!m_d2dFactory || !m_hWnd) return false;
    ClearTargetCaches();
    m_hwndTarget.Reset();

    const D2D1_SIZE_U size = D2D1::SizeU(std::max(1u, widthPx), std::max(1u, heightPx));
    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        m_forceSoftware ? D2D1_RENDER_TARGET_TYPE_SOFTWARE : D2D1_RENDER_TARGET_TYPE_HARDWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(m_dpi),
        static_cast<float>(m_dpi),
        D2D1_RENDER_TARGET_USAGE_NONE,
        D2D1_FEATURE_LEVEL_DEFAULT);

    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        m_hWnd, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY);

    HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(rtProps, hwndProps, &m_hwndTarget);
    if (SUCCEEDED(hr) && m_hwndTarget) {
        m_isHardware = !m_forceSoftware;
    } else if (!m_forceSoftware) {
        // Explicit software fallback if hardware Direct3D is unavailable.
        rtProps.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        hr = m_d2dFactory->CreateHwndRenderTarget(rtProps, hwndProps, &m_hwndTarget);
        m_isHardware = false;
    }
    if (FAILED(hr) || !m_hwndTarget) return false;

    m_hwndTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    m_hwndTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_hwndTarget->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    m_pixelWidth = size.width;
    m_pixelHeight = size.height;
    return true;
}

bool D2DRenderer::AttachHwnd(HWND hWnd, UINT dpi) {
    if (!InitializeFactories()) return false;
    m_hWnd = hWnd;
    m_dpi = dpi > 0 ? dpi : 96;

    RECT rc{};
    GetClientRect(hWnd, &rc);
    const UINT w = static_cast<UINT>(std::max(1L, rc.right - rc.left));
    const UINT h = static_cast<UINT>(std::max(1L, rc.bottom - rc.top));
    return CreateHwndTarget(w, h);
}

void D2DRenderer::DetachHwnd() {
    ClearTargetCaches();
    m_hwndTarget.Reset();
    m_hWnd = nullptr;
    m_pixelWidth = 0;
    m_pixelHeight = 0;
}

void D2DRenderer::Resize(UINT pixelWidth, UINT pixelHeight, UINT dpi) {
    const UINT safeW = std::max(1u, pixelWidth);
    const UINT safeH = std::max(1u, pixelHeight);
    const UINT safeDpi = dpi > 0 ? dpi : 96;
    m_dpi = safeDpi;

    if (!m_hwndTarget) {
        if (m_hWnd) CreateHwndTarget(safeW, safeH);
        return;
    }
    m_hwndTarget->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    if (safeW != m_pixelWidth || safeH != m_pixelHeight) {
        if (SUCCEEDED(m_hwndTarget->Resize(D2D1::SizeU(safeW, safeH)))) {
            m_pixelWidth = safeW;
            m_pixelHeight = safeH;
        }
    }
}

void D2DRenderer::ClearTargetCaches() {
    m_brushCache.clear();
    m_brushCacheOwner = nullptr;
}

ID2D1RenderTarget* D2DRenderer::BeginFrame(const ColorRgba& clearColor) {
    if (!m_hWnd) return nullptr;
    if (!m_hwndTarget) {
        RECT rc{};
        GetClientRect(m_hWnd, &rc);
        if (!CreateHwndTarget(
                static_cast<UINT>(std::max(1L, rc.right - rc.left)),
                static_cast<UINT>(std::max(1L, rc.bottom - rc.top)))) {
            return nullptr;
        }
    }
    m_hwndTarget->BeginDraw();
    m_hwndTarget->Clear(clearColor.ToD2D());
    return m_hwndTarget.Get();
}

bool D2DRenderer::EndFrame() {
    if (!m_hwndTarget) return false;
    HRESULT hr = m_hwndTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        ClearTargetCaches();
        m_hwndTarget.Reset();
        return false;
    }
    return SUCCEEDED(hr);
}

bool D2DRenderer::RenderToPng(
    UINT widthDip,
    UINT heightDip,
    UINT dpi,
    const ColorRgba& clearColor,
    const std::wstring& outputPath,
    const std::function<void(D2DRenderer&, ID2D1RenderTarget*)>& drawFn) {
    if (!InitializeFactories() || !m_wicFactory || !m_d2dFactory) return false;

    const UINT safeDpi = dpi > 0 ? dpi : 96;
    const float scale = static_cast<float>(safeDpi) / 96.0f;
    const UINT pxW = std::max(1u, static_cast<UINT>(std::lround(widthDip * scale)));
    const UINT pxH = std::max(1u, static_cast<UINT>(std::lround(heightDip * scale)));

    ComPtr<IWICBitmap> wicBmp;
    HRESULT hr = m_wicFactory->CreateBitmap(
        pxW, pxH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &wicBmp);
    if (FAILED(hr) || !wicBmp) return false;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(safeDpi),
        static_cast<float>(safeDpi));

    ComPtr<ID2D1RenderTarget> target;
    hr = m_d2dFactory->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &target);
    if (FAILED(hr) || !target) return false;

    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // Save/restore brush cache owner so HWND cache isn't corrupted.
    auto savedCache = std::move(m_brushCache);
    ID2D1RenderTarget* savedOwner = m_brushCacheOwner;
    m_brushCache.clear();
    m_brushCacheOwner = target.Get();

    target->BeginDraw();
    target->Clear(clearColor.ToD2D());
    drawFn(*this, target.Get());
    hr = target->EndDraw();

    m_brushCache.clear();
    m_brushCache = std::move(savedCache);
    m_brushCacheOwner = savedOwner;

    if (FAILED(hr)) return false;

    ComPtr<IWICStream> stream;
    if (FAILED(m_wicFactory->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(outputPath.c_str(), GENERIC_WRITE))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(m_wicFactory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;
    if (FAILED(frame->SetSize(pxW, pxH))) return false;
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppPBGRA;
    if (FAILED(frame->SetPixelFormat(&pf))) return false;
    if (FAILED(frame->WriteSource(wicBmp.Get(), nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    if (FAILED(encoder->Commit())) return false;
    return true;
}

IDWriteTextFormat* D2DRenderer::GetTextFormat(TextRole role) {
    auto it = m_textFormats.find(static_cast<int>(role));
    if (it != m_textFormats.end()) return it->second.Get();
    auto fallback = m_textFormats.find(static_cast<int>(TextRole::Body));
    return fallback != m_textFormats.end() ? fallback->second.Get() : nullptr;
}

ID2D1SolidColorBrush* D2DRenderer::GetBrush(ID2D1RenderTarget* rt, const ColorRgba& color) {
    if (!rt) return nullptr;
    if (m_brushCacheOwner != rt) {
        m_brushCache.clear();
        m_brushCacheOwner = rt;
    }
    const uint64_t key = PackColorKey(color);
    auto it = m_brushCache.find(key);
    if (it != m_brushCache.end()) return it->second.Get();

    if (m_brushCache.size() > 32) {
        m_brushCache.clear();
    }
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color.ToD2D(), &brush)) || !brush) return nullptr;
    ID2D1SolidColorBrush* raw = brush.Get();
    m_brushCache.emplace(key, std::move(brush));
    return raw;
}

D2D1_SIZE_F D2DRenderer::MeasureText(const std::wstring& text, TextRole role, float maxWidth, float maxHeight, bool wordWrap) {
    if (text.empty() || !m_dwriteFactory) return { 0.0f, 0.0f };
    IDWriteTextFormat* fmt = GetTextFormat(role);
    if (!fmt) return { 0.0f, 0.0f };

    ComPtr<IDWriteTextLayout> layout;
    HRESULT hr = m_dwriteFactory->CreateTextLayout(
        text.c_str(), static_cast<UINT32>(text.size()), fmt,
        std::max(1.0f, maxWidth), std::max(1.0f, maxHeight), &layout);
    if (FAILED(hr) || !layout) return { 0.0f, 0.0f };

    layout->SetWordWrapping(wordWrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return { 0.0f, 0.0f };
    return { metrics.widthIncludingTrailingWhitespace, metrics.height };
}

void D2DRenderer::DrawTextEllipsis(
    ID2D1RenderTarget* rt,
    const std::wstring& text,
    TextRole role,
    const D2D1_RECT_F& rect,
    const ColorRgba& color,
    DWRITE_TEXT_ALIGNMENT hAlign,
    DWRITE_PARAGRAPH_ALIGNMENT vAlign,
    bool middleEllipsis,
    bool wordWrap) {
    if (!rt || text.empty() || !m_dwriteFactory) return;
    const float w = rect.right - rect.left;
    const float h = rect.bottom - rect.top;
    if (w <= 1.0f || h <= 1.0f) return;

    IDWriteTextFormat* fmt = GetTextFormat(role);
    ID2D1SolidColorBrush* brush = GetBrush(rt, color);
    if (!fmt || !brush) return;

    std::wstring renderText = text;
    if (middleEllipsis && !wordWrap) {
        // Estimate average glyph width to trim long filesystem paths cleanly.
        const D2D1_SIZE_F full = MeasureText(text, role, 4096.0f, h, false);
        if (full.width > w && text.size() > 10) {
            const float avgChar = full.width / static_cast<float>(text.size());
            const size_t approxFit = static_cast<size_t>(std::max(8.0f, w / std::max(4.0f, avgChar)));
            renderText = ApplyMiddleEllipsis(text, approxFit);
        }
    }

    ComPtr<IDWriteTextLayout> layout;
    HRESULT hr = m_dwriteFactory->CreateTextLayout(
        renderText.c_str(), static_cast<UINT32>(renderText.size()), fmt,
        w, h, &layout);
    if (FAILED(hr) || !layout) return;

    layout->SetTextAlignment(hAlign);
    layout->SetParagraphAlignment(vAlign);
    layout->SetWordWrapping(wordWrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!wordWrap) {
        DWRITE_TRIMMING trim{};
        trim.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
        IDWriteInlineObject* sign = m_ellipsisTrim.Get();
        if (auto it = m_trimSigns.find(static_cast<int>(role)); it != m_trimSigns.end() && it->second) {
            sign = it->second.Get();
        }
        layout->SetTrimming(&trim, sign);
    }

    rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

HFONT D2DRenderer::CreateMatchingGdiFont(TextRole role, UINT dpi) const {
    float dipSize = TypeScale::Body;
    int weight = FW_NORMAL;
    const wchar_t* family = m_uiFontFamily.empty() ? L"Segoe UI" : m_uiFontFamily.c_str();
    switch (role) {
    case TextRole::AppTitle:   dipSize = TypeScale::AppTitle; weight = FW_SEMIBOLD; break;
    case TextRole::ServiceTitle: dipSize = TypeScale::ServiceName; weight = FW_MEDIUM; break;
    case TextRole::Secondary:  dipSize = TypeScale::Secondary; break;
    case TextRole::Keycap:     dipSize = TypeScale::Keycap; family = m_monoFontFamily.c_str(); break;
    case TextRole::PortMono:   dipSize = TypeScale::PortMono; family = m_monoFontFamily.c_str(); break;
    case TextRole::Body:
    default:                   dipSize = TypeScale::Body; break;
    }
    const int pxHeight = -static_cast<int>(std::lround(dipSize * (static_cast<float>(dpi) / 96.0f)));
    return CreateFontW(
        pxHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
}

} // namespace PortPeekUi
