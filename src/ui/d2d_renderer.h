#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <string>
#include <unordered_map>
#include <functional>

#include "ui/design_tokens.h"

namespace PortPeekUi {

enum class TextRole {
    AppTitle,
    SectionHeading,
    ServiceTitle,
    Body,
    Secondary,
    Keycap,
    PortMono,
    MonoSmall,
    BodySemibold,
    ServiceTitleSemibold
};

class D2DRenderer {
public:
    D2DRenderer();
    ~D2DRenderer();

    D2DRenderer(const D2DRenderer&) = delete;
    D2DRenderer& operator=(const D2DRenderer&) = delete;

    // Initializes Direct2D 1.1 + DirectWrite + WIC factories (idempotent).
    bool InitializeFactories();

    // Attaches or rebinds the renderer to a target HWND.
    bool AttachHwnd(HWND hWnd, UINT dpi);
    void DetachHwnd();

    // Resizes the swap/render target for physical pixel size & monitor DPI.
    void Resize(UINT pixelWidth, UINT pixelHeight, UINT dpi);

    // Returns true if using hardware acceleration; false if software fallback.
    bool IsHardwareAccelerated() const { return m_isHardware; }
    void SetForceSoftware(bool force) { m_forceSoftware = force; }
    UINT Dpi() const { return m_dpi; }
    float Scale() const { return static_cast<float>(m_dpi) / 96.0f; }

    // Begin/End frame on the attached HWND with device-loss recovery.
    // Returns nullptr if target needs retry on next paint.
    ID2D1RenderTarget* BeginFrame(const ColorRgba& clearColor);
    // Returns false if D2DERR_RECREATE_TARGET occurred (target is automatically reset).
    bool EndFrame();

    // Renders a scene callback onto an offscreen WIC bitmap and writes a PNG.
    // Uses the exact same Direct2D 1.1 + DirectWrite drawing pipeline.
    bool RenderToPng(
        UINT widthDip,
        UINT heightDip,
        UINT dpi,
        const ColorRgba& clearColor,
        const std::wstring& outputPath,
        const std::function<void(D2DRenderer&, ID2D1RenderTarget*)>& drawFn);

    // Shared factory & typography accessors.
    ID2D1Factory1* Factory() const { return m_d2dFactory.Get(); }
    IDWriteFactory* WriteFactory() const { return m_dwriteFactory.Get(); }
    IDWriteTextFormat* GetTextFormat(TextRole role);

    // Creates/updates a cached solid brush matching the given color.
    ID2D1SolidColorBrush* GetBrush(ID2D1RenderTarget* rt, const ColorRgba& color);

    // Text measurement helpers (DIPs).
    D2D1_SIZE_F MeasureText(const std::wstring& text, TextRole role, float maxWidth = 4096.0f, float maxHeight = 4096.0f, bool wordWrap = false);
    void DrawTextEllipsis(
        ID2D1RenderTarget* rt,
        const std::wstring& text,
        TextRole role,
        const D2D1_RECT_F& rect,
        const ColorRgba& color,
        DWRITE_TEXT_ALIGNMENT hAlign = DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT vAlign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
        bool middleEllipsis = false,
        bool wordWrap = false);

    // Clears cached brushes tied to a destroyed render target.
    void ClearTargetCaches();

    // Creates a GDI font handle matching the logical role for child Win32 controls (e.g., Search EDIT).
    HFONT CreateMatchingGdiFont(TextRole role, UINT dpi) const;

    const std::wstring& UiFontFamily() const { return m_uiFontFamily; }
    const std::wstring& MonoFontFamily() const { return m_monoFontFamily; }

private:
    bool EnsureTextFormats();
    bool CreateHwndTarget(UINT widthPx, UINT heightPx);
    std::wstring ResolveFontFamily(const wchar_t* const* candidates, size_t count, const wchar_t* fallback);

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wicFactory;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_hwndTarget;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> m_ellipsisTrim;

    HWND m_hWnd = nullptr;
    UINT m_dpi = 96;
    UINT m_pixelWidth = 0;
    UINT m_pixelHeight = 0;
    bool m_isHardware = false;
    bool m_forceSoftware = false;
    bool m_factoriesReady = false;

    std::wstring m_uiFontFamily;
    std::wstring m_monoFontFamily;
    std::unordered_map<int, Microsoft::WRL::ComPtr<IDWriteTextFormat>> m_textFormats;
    std::unordered_map<int, Microsoft::WRL::ComPtr<IDWriteInlineObject>> m_trimSigns;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> m_brushCache;
    ID2D1RenderTarget* m_brushCacheOwner = nullptr;
};

} // namespace PortPeekUi
