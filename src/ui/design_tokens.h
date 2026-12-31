#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1.h>
#include <cstdint>
#include "core/user_preferences.h"

namespace PortPeekUi {

struct ColorRgba {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    D2D1_COLOR_F ToD2D(float alphaMul = 1.0f) const {
        return D2D1::ColorF(r, g, b, a * alphaMul);
    }

    COLORREF ToColorRef() const {
        auto byte = [](float v) -> BYTE {
            if (v < 0.0f) return 0;
            if (v > 1.0f) return 255;
            return static_cast<BYTE>(v * 255.0f + 0.5f);
        };
        return RGB(byte(r), byte(g), byte(b));
    }

    static ColorRgba Hex(uint32_t rgb, float alpha = 1.0f) {
        return {
            static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f,
            alpha
        };
    }

    static ColorRgba FromColorRef(COLORREF c, float alpha = 1.0f) {
        return {
            static_cast<float>(GetRValue(c)) / 255.0f,
            static_cast<float>(GetGValue(c)) / 255.0f,
            static_cast<float>(GetBValue(c)) / 255.0f,
            alpha
        };
    }
};

struct ColorPalette {
    bool isDark = true;
    bool isHighContrast = false;

    ColorRgba background;      // Primary flyout background
    ColorRgba surface;         // Elevated surface (search, keycaps, cards)
    ColorRgba hover;           // Row/button hover fill
    ColorRgba selection;       // Active selection fill
    ColorRgba pressed;         // Pressed fill
    ColorRgba border;          // Subtle hairline border
    ColorRgba borderStrong;    // Focus / input focus ring border
    ColorRgba divider;         // Horizontal divider
    ColorRgba textPrimary;     // Primary text
    ColorRgba textSecondary;   // Secondary metadata / labels
    ColorRgba textMuted;       // Tertiary / placeholder / disabled hints
    ColorRgba healthy;         // Verified / healthy status
    ColorRgba warning;         // Warning / inferred / stale
    ColorRgba destructive;     // Error / destructive stop action
    ColorRgba destructiveBg;   // Subtle destructive hover/panel tint
    ColorRgba focusRing;       // Visible keyboard focus indicator
    ColorRgba scrollbarThumb;  // Subtle scrollbar thumb
    ColorRgba toggleOffTrack;  // Toggle switch off background
    ColorRgba toggleOnTrack;   // Toggle switch on background
    ColorRgba toggleKnob;      // Toggle switch knob
};

// Centralized spacing & geometry tokens (in logical DIPs).
namespace Metrics {
    constexpr float Space4  = 4.0f;
    constexpr float Space6  = 6.0f;
    constexpr float Space8  = 8.0f;
    constexpr float Space12 = 12.0f;
    constexpr float Space16 = 16.0f;
    constexpr float Space20 = 20.0f;
    constexpr float Space24 = 24.0f;

    constexpr float FlyoutWidth       = 416.0f;
    constexpr float OuterPad          = 14.0f;
    constexpr float OuterCornerRadius = 14.0f;
    constexpr float RowRadius         = 8.0f;
    constexpr float SearchHeight      = 38.0f;
    constexpr float HeaderHeight      = 44.0f;
    constexpr float SectionHeight     = 26.0f;
    constexpr float ServiceRowHeight  = 52.0f;
    constexpr float ActionRowHeight   = 38.0f;
    constexpr float MetaRowHeight     = 28.0f;
    constexpr float FooterHeight      = 42.0f;
    constexpr float IconSize          = 16.0f;
    constexpr float StatusDotSize     = 7.5f;
    constexpr float PointerHeight     = 7.0f;
    constexpr float PointerHalfWidth  = 8.0f;
    constexpr float KeycapRadius      = 5.0f;
    constexpr float ScrollThumbWidth  = 4.0f;
}

// Logical font sizes (DIPs) matching Phase 4C targets.
namespace TypeScale {
    constexpr float AppTitle    = 17.5f;
    constexpr float SectionHead = 12.5f;
    constexpr float ServiceName = 14.0f;
    constexpr float Body        = 13.0f;
    constexpr float Secondary   = 12.0f;
    constexpr float Keycap      = 11.0f;
    constexpr float PortMono    = 14.0f;
    constexpr float MonoSmall   = 12.0f;
}

ColorPalette GetDarkPalette();
ColorPalette GetOledBlackPalette();
ColorPalette GetLightPalette();
ColorPalette GetHighContrastPalette();
ColorPalette ResolvePalette(bool useDark, bool highContrast);
ColorPalette ResolvePaletteEx(PortPeekCore::ThemeModeEx mode,
                              bool osDark,
                              bool highContrast,
                              PortPeekCore::AccentPreset accent,
                              std::uint32_t customAccentRgb);

void ApplyAccentToPalette(ColorPalette& pal, std::uint32_t accentRgb);

// Density-scaled row heights (DIPs).
struct DensityMetrics {
    float serviceRowHeight = Metrics::ServiceRowHeight;
    float actionRowHeight  = Metrics::ActionRowHeight;
    float metaRowHeight    = Metrics::MetaRowHeight;
    float sectionHeight    = Metrics::SectionHeight;
    float outerPad         = Metrics::OuterPad;
};
DensityMetrics GetDensityMetrics(PortPeekCore::DensityMode mode);

bool IsSystemHighContrastActive();
bool IsSystemReducedMotionActive();

// WCAG 2.1 contrast ratio between two opaque colors (returns 1.0..21.0).
float ComputeContrastRatio(const ColorRgba& fg, const ColorRgba& bg);

} // namespace PortPeekUi
