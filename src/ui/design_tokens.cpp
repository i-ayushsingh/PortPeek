#include "ui/design_tokens.h"

#include <algorithm>
#include <cmath>

namespace PortPeekUi {

namespace {

float LinearizeChannel(float c) {
    c = std::max(0.0f, std::min(1.0f, c));
    return (c <= 0.03928f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float RelativeLuminance(const ColorRgba& c) {
    return 0.2126f * LinearizeChannel(c.r)
         + 0.7152f * LinearizeChannel(c.g)
         + 0.0722f * LinearizeChannel(c.b);
}

} // namespace

ColorPalette GetDarkPalette() {
    ColorPalette p;
    p.isDark = true;
    p.isHighContrast = false;
    p.background     = ColorRgba::Hex(0x101011);
    p.surface        = ColorRgba::Hex(0x19191B);
    p.hover          = ColorRgba::Hex(0x232325);
    p.selection      = ColorRgba::Hex(0x29292C);
    p.pressed        = ColorRgba::Hex(0x303034);
    p.border         = ColorRgba::Hex(0x303033);
    p.borderStrong   = ColorRgba::Hex(0x52525B);
    p.divider        = ColorRgba::Hex(0x262629);
    p.textPrimary    = ColorRgba::Hex(0xF4F4F5);
    p.textSecondary  = ColorRgba::Hex(0xA1A1AA);
    p.textMuted      = ColorRgba::Hex(0x7C7C85);
    p.healthy        = ColorRgba::Hex(0x65C98B);
    p.warning        = ColorRgba::Hex(0xE5B567);
    p.destructive    = ColorRgba::Hex(0xF87171);
    p.destructiveBg  = ColorRgba::Hex(0xF87171, 0.14f);
    p.focusRing      = ColorRgba::Hex(0x71717A);
    p.scrollbarThumb = ColorRgba::Hex(0x52525B, 0.65f);
    p.toggleOffTrack = ColorRgba::Hex(0x2E2E32);
    p.toggleOnTrack  = ColorRgba::Hex(0x65C98B);
    p.toggleKnob     = ColorRgba::Hex(0xF4F4F5);
    return p;
}

ColorPalette GetLightPalette() {
    ColorPalette p;
    p.isDark = false;
    p.isHighContrast = false;
    p.background     = ColorRgba::Hex(0xFAFAFA);
    p.surface        = ColorRgba::Hex(0xFFFFFF);
    p.hover          = ColorRgba::Hex(0xF0F0F1);
    p.selection      = ColorRgba::Hex(0xE8E8EA);
    p.pressed        = ColorRgba::Hex(0xDEDEE1);
    p.border         = ColorRgba::Hex(0xDADADD);
    p.borderStrong   = ColorRgba::Hex(0xA1A1AA);
    p.divider        = ColorRgba::Hex(0xE4E4E7);
    p.textPrimary    = ColorRgba::Hex(0x18181B);
    p.textSecondary  = ColorRgba::Hex(0x606068);
    p.textMuted      = ColorRgba::Hex(0x71717A);
    p.healthy        = ColorRgba::Hex(0x16803C);
    p.warning        = ColorRgba::Hex(0x996000);
    p.destructive    = ColorRgba::Hex(0xC83232);
    p.destructiveBg  = ColorRgba::Hex(0xC83232, 0.10f);
    p.focusRing      = ColorRgba::Hex(0x52525B);
    p.scrollbarThumb = ColorRgba::Hex(0xA1A1AA, 0.65f);
    p.toggleOffTrack = ColorRgba::Hex(0xD4D4D8);
    p.toggleOnTrack  = ColorRgba::Hex(0x16803C);
    p.toggleKnob     = ColorRgba::Hex(0xFFFFFF);
    return p;
}

ColorPalette GetHighContrastPalette() {
    ColorPalette p;
    p.isHighContrast = true;
    const COLORREF winBg = GetSysColor(COLOR_WINDOW);
    const COLORREF winFg = GetSysColor(COLOR_WINDOWTEXT);
    const COLORREF hiBg  = GetSysColor(COLOR_HIGHLIGHT);
    const COLORREF hiFg  = GetSysColor(COLOR_HIGHLIGHTTEXT);
    const COLORREF btnFace = GetSysColor(COLOR_BTNFACE);
    const COLORREF grayText = GetSysColor(COLOR_GRAYTEXT);
    const COLORREF hot = GetSysColor(COLOR_HOTLIGHT);

    p.background     = ColorRgba::FromColorRef(winBg);
    p.surface        = ColorRgba::FromColorRef(btnFace);
    p.hover          = ColorRgba::FromColorRef(hiBg, 0.35f);
    p.selection      = ColorRgba::FromColorRef(hiBg);
    p.pressed        = ColorRgba::FromColorRef(hiBg);
    p.border         = ColorRgba::FromColorRef(winFg);
    p.borderStrong   = ColorRgba::FromColorRef(hot);
    p.divider        = ColorRgba::FromColorRef(winFg);
    p.textPrimary    = ColorRgba::FromColorRef(winFg);
    p.textSecondary  = ColorRgba::FromColorRef(winFg);
    p.textMuted      = ColorRgba::FromColorRef(grayText);
    p.healthy        = ColorRgba::FromColorRef(hot);
    p.warning        = ColorRgba::FromColorRef(hot);
    p.destructive    = ColorRgba::FromColorRef(hot);
    p.destructiveBg  = ColorRgba::FromColorRef(btnFace);
    p.focusRing      = ColorRgba::FromColorRef(hot);
    p.scrollbarThumb = ColorRgba::FromColorRef(winFg);
    p.toggleOffTrack = ColorRgba::FromColorRef(btnFace);
    p.toggleOnTrack  = ColorRgba::FromColorRef(hiBg);
    p.toggleKnob     = ColorRgba::FromColorRef(hiFg);

    const float lum = RelativeLuminance(p.background);
    p.isDark = (lum < 0.4f);
    return p;
}

ColorPalette GetOledBlackPalette() {
    ColorPalette p = GetDarkPalette();
    p.isDark         = true;
    p.isHighContrast = false;
    p.background     = ColorRgba::Hex(0x090909);
    p.surface        = ColorRgba::Hex(0x101010);
    p.hover          = ColorRgba::Hex(0x181818);
    p.selection      = ColorRgba::Hex(0x222222);
    p.pressed        = ColorRgba::Hex(0x2A2A2E);
    p.border         = ColorRgba::Hex(0x252525);
    p.borderStrong   = ColorRgba::Hex(0x45454A);
    p.divider        = ColorRgba::Hex(0x1D1D1F);
    p.textPrimary    = ColorRgba::Hex(0xF5F5F5);
    p.textSecondary  = ColorRgba::Hex(0xA3A3A3);
    p.textMuted      = ColorRgba::Hex(0x787880);
    p.toggleOffTrack = ColorRgba::Hex(0x262629);
    return p;
}

void ApplyAccentToPalette(ColorPalette& pal, std::uint32_t accentRgb) {
    if (pal.isHighContrast) return;
    const ColorRgba acc = ColorRgba::Hex(accentRgb & 0xFFFFFF);
    // Restrained usage: active toggles, focus indicators, and strong selection borders only.
    pal.toggleOnTrack = acc;
    pal.focusRing     = acc;
    pal.borderStrong  = acc;
}

ColorPalette ResolvePaletteEx(PortPeekCore::ThemeModeEx mode,
                              bool osDark,
                              bool highContrast,
                              PortPeekCore::AccentPreset accent,
                              std::uint32_t customAccentRgb) {
    if (highContrast) return GetHighContrastPalette();
    ColorPalette pal;
    switch (mode) {
    case PortPeekCore::ThemeModeEx::OledBlack: pal = GetOledBlackPalette(); break;
    case PortPeekCore::ThemeModeEx::Dark:      pal = GetDarkPalette(); break;
    case PortPeekCore::ThemeModeEx::Light:     pal = GetLightPalette(); break;
    case PortPeekCore::ThemeModeEx::FollowWindows:
    default:
        pal = osDark ? GetDarkPalette() : GetLightPalette();
        break;
    }
    if (accent != PortPeekCore::AccentPreset::Default) {
        std::uint32_t rgb = PortPeekCore::AccentPresetRgb(accent, customAccentRgb);
        if (accent == PortPeekCore::AccentPreset::WindowsAccent) {
            DWORD colorization = 0;
            BOOL opaque = FALSE;
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
                DWORD sz = sizeof(colorization), type = 0;
                if (RegQueryValueExW(hKey, L"AccentColor", nullptr, &type, reinterpret_cast<LPBYTE>(&colorization), &sz) == ERROR_SUCCESS && type == REG_DWORD) {
                    // DWM AccentColor is ABGR
                    const BYTE r = static_cast<BYTE>(colorization & 0xFF);
                    const BYTE g = static_cast<BYTE>((colorization >> 8) & 0xFF);
                    const BYTE b = static_cast<BYTE>((colorization >> 16) & 0xFF);
                    rgb = (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(b);
                }
                RegCloseKey(hKey);
            }
            (void)opaque;
        }
        ApplyAccentToPalette(pal, rgb);
    }
    return pal;
}

DensityMetrics GetDensityMetrics(PortPeekCore::DensityMode mode) {
    DensityMetrics m;
    if (mode == PortPeekCore::DensityMode::Compact) {
        m.serviceRowHeight = 46.0f;
        m.actionRowHeight  = 34.0f;
        m.metaRowHeight    = 24.0f;
        m.sectionHeight    = 22.0f;
        m.outerPad         = 12.0f;
    }
    return m;
}

ColorPalette ResolvePalette(bool useDark, bool highContrast) {
    if (highContrast) return GetHighContrastPalette();
    return useDark ? GetDarkPalette() : GetLightPalette();
}

bool IsSystemHighContrastActive() {
    HIGHCONTRASTW hc = { sizeof(hc) };
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
        return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }
    return false;
}

bool IsSystemReducedMotionActive() {
    BOOL animationsEnabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animationsEnabled, 0)) {
        return !animationsEnabled;
    }
    return false;
}

float ComputeContrastRatio(const ColorRgba& fg, const ColorRgba& bg) {
    const float l1 = RelativeLuminance(fg);
    const float l2 = RelativeLuminance(bg);
    const float hi = std::max(l1, l2);
    const float lo = std::min(l1, l2);
    return (hi + 0.05f) / (lo + 0.05f);
}

} // namespace PortPeekUi
