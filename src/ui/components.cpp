#include "ui/components.h"
#include "core/lan_policy.h"
#include "ui/icons.h"

#include <algorithm>
#include <cmath>

namespace PortPeekUi {

namespace {

ColorRgba StatusColor(const ColorPalette& pal, StatusTone tone) {
    switch (tone) {
    case StatusTone::VerifiedHttp: return pal.healthy;
    case StatusTone::Warning:      return pal.warning;
    case StatusTone::Error:        return pal.destructive;
    case StatusTone::Observed:     return pal.textSecondary;
    case StatusTone::Inactive:
    default:                       return pal.textMuted;
    }
}

void DrawRoundedBorder(ID2D1RenderTarget* rt, D2DRenderer& renderer, const D2D1_RECT_F& r, float radius, const ColorRgba& color, float width = 1.0f) {
    ID2D1SolidColorBrush* b = renderer.GetBrush(rt, color);
    if (!b) return;
    const D2D1_RECT_F inset = D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(inset, radius, radius), b, width);
}

void DrawFilledRounded(ID2D1RenderTarget* rt, D2DRenderer& renderer, const D2D1_RECT_F& r, float radius, const ColorRgba& color) {
    ID2D1SolidColorBrush* b = renderer.GetBrush(rt, color);
    if (!b) return;
    rt->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), b);
}

} // namespace

void DrawKeycap(
    D2DRenderer& renderer,
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    const std::wstring& label,
    float rightX,
    float centerY,
    float* outLeftX) {
    if (label.empty()) {
        if (outLeftX) *outLeftX = rightX;
        return;
    }
    const D2D1_SIZE_F sz = renderer.MeasureText(label, TextRole::Keycap, 160.0f, 24.0f);
    const float padX = 5.5f;
    const float w = std::max(20.0f, sz.width + padX * 2.0f);
    const float h = 20.0f;
    const D2D1_RECT_F cap = D2D1::RectF(rightX - w, centerY - h * 0.5f, rightX, centerY + h * 0.5f);

    DrawFilledRounded(rt, renderer, cap, Metrics::KeycapRadius, pal.surface);
    DrawRoundedBorder(rt, renderer, cap, Metrics::KeycapRadius, pal.border, 1.0f);
    renderer.DrawTextEllipsis(rt, label, TextRole::Keycap, cap, pal.textSecondary,
                              DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (outLeftX) *outLeftX = cap.left;
}

void DrawStatusIndicator(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    const ColorPalette& pal,
    StatusTone tone,
    float cx,
    float cy,
    float sizeDip) {
    if (tone == StatusTone::None) return;
    const float r = sizeDip * 0.5f;
    const ColorRgba col = StatusColor(pal, tone);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(col.ToD2D(), &brush)) || !brush) return;

    if (tone == StatusTone::VerifiedHttp) {
        // Solid dot for explicitly HTTP(S)-verified endpoint.
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush.Get());
    } else if (tone == StatusTone::Observed) {
        // Hollow ring: socket is listening, NOT verified HTTP health (truthfulness!).
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r - 0.5f, r - 0.5f), brush.Get(), 1.5f);
    } else if (tone == StatusTone::Warning) {
        // Subtle diamond / warning shape so state is never conveyed by color alone.
        D2D1_RECT_F b = D2D1::RectF(cx - 5.5f, cy - 5.5f, cx + 5.5f, cy + 5.5f);
        DrawVectorIcon(rt, factory, PortPeekCore::UiIconId::Warning, b, brush.Get(), 1.35f);
    } else if (tone == StatusTone::Error) {
        D2D1_RECT_F b = D2D1::RectF(cx - 5.5f, cy - 5.5f, cx + 5.5f, cy + 5.5f);
        DrawVectorIcon(rt, factory, PortPeekCore::UiIconId::Error, b, brush.Get(), 1.35f);
    } else {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.8f, r * 0.8f), brush.Get());
    }
}

void DrawToggleSwitch(
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    float rightX,
    float centerY,
    float progress,
    bool enabled) {
    const float w = 36.0f;
    const float h = 20.0f;
    const float left = rightX - w;
    const float top = centerY - h * 0.5f;
    const D2D1_RECT_F track = D2D1::RectF(left, top, rightX, top + h);
    const float p = std::max(0.0f, std::min(1.0f, progress));
    const float alpha = enabled ? 1.0f : 0.45f;

    ColorRgba trackCol{
        pal.toggleOffTrack.r + (pal.toggleOnTrack.r - pal.toggleOffTrack.r) * p,
        pal.toggleOffTrack.g + (pal.toggleOnTrack.g - pal.toggleOffTrack.g) * p,
        pal.toggleOffTrack.b + (pal.toggleOnTrack.b - pal.toggleOffTrack.b) * p,
        alpha
    };
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> tb, kb, bb;
    if (SUCCEEDED(rt->CreateSolidColorBrush(trackCol.ToD2D(), &tb)) && tb) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(track, h * 0.5f, h * 0.5f), tb.Get());
    }
    if (p < 0.5f && SUCCEEDED(rt->CreateSolidColorBrush(pal.border.ToD2D(alpha), &bb)) && bb) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(track, h * 0.5f, h * 0.5f), bb.Get(), 1.0f);
    }
    const float knobR = 7.0f;
    const float knobX = left + 10.0f + (w - 20.0f) * p;
    if (SUCCEEDED(rt->CreateSolidColorBrush(pal.toggleKnob.ToD2D(alpha), &kb)) && kb) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, centerY), knobR, knobR), kb.Get());
    }
}

namespace {

void DrawSingleNode(
    D2DRenderer& renderer,
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    const SceneNode& node,
    bool isHovered,
    bool isMoreHovered,
    bool isPressed,
    bool isFocused,
    bool showFocusRing,
    float scrollY,
    float offsetX,
    float scrollGutter) {
    const float dy = node.isFixed ? 0.0f : -scrollY;
    const D2D1_RECT_F r = D2D1::RectF(
        node.rect.left + offsetX, node.rect.top + dy,
        node.rect.right + offsetX - (node.isFixed ? 0.0f : scrollGutter), node.rect.bottom + dy);
    const float cy = (r.top + r.bottom) * 0.5f;

    switch (node.kind) {
    case NodeKind::Divider: {
        ID2D1SolidColorBrush* b = renderer.GetBrush(rt, pal.divider);
        if (b) {
            rt->DrawLine(D2D1::Point2F(r.left, cy), D2D1::Point2F(r.right, cy), b, 1.0f);
        }
        return;
    }
    case NodeKind::SectionHeader: {
        const float rightBoxW = node.rightText.empty() ? 0.0f : std::min(210.0f, (r.right - r.left) * 0.56f);
        renderer.DrawTextEllipsis(rt, node.title, TextRole::SectionHeading,
                                  D2D1::RectF(r.left + 6.0f, r.top, r.right - 10.0f - rightBoxW, r.bottom),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (!node.rightText.empty()) {
            renderer.DrawTextEllipsis(rt, node.rightText, TextRole::MonoSmall,
                                      D2D1::RectF(r.right - 6.0f - rightBoxW, r.top, r.right - 6.0f, r.bottom),
                                      pal.textMuted, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        return;
    }
    case NodeKind::TextBlock: {
        renderer.DrawTextEllipsis(rt, node.title, TextRole::Secondary,
                                  D2D1::RectF(r.left + 6.0f, r.top, r.right - 6.0f, r.bottom),
                                  node.isDestructive ? pal.destructive : pal.textSecondary,
                                  DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                  node.middleEllipsis, node.wordWrap);
        return;
    }
    case NodeKind::StateBanner: {
        ColorRgba bg = pal.surface;
        ColorRgba bd = pal.border;
        ColorRgba ic = pal.textSecondary;
        if (node.statusTone == StatusTone::Warning) {
            ic = pal.warning;
            bd = ColorRgba{ pal.warning.r, pal.warning.g, pal.warning.b, 0.35f };
        } else if (node.statusTone == StatusTone::Error) {
            ic = pal.destructive;
            bg = pal.destructiveBg;
            bd = ColorRgba{ pal.destructive.r, pal.destructive.g, pal.destructive.b, 0.35f };
        } else if (node.statusTone == StatusTone::VerifiedHttp) {
            ic = pal.healthy;
            bd = ColorRgba{ pal.healthy.r, pal.healthy.g, pal.healthy.b, 0.35f };
        }
        DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, bg);
        DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, bd, 1.0f);

        float textLeft = r.left + 12.0f;
        if (node.icon != PortPeekCore::UiIconId::None) {
            ID2D1SolidColorBrush* ib = renderer.GetBrush(rt, ic);
            DrawVectorIcon(rt, renderer.Factory(), node.icon,
                           D2D1::RectF(r.left + 12.0f, cy - 8.5f, r.left + 29.0f, cy + 8.5f), ib, 1.45f);
            textLeft = r.left + 38.0f;
        }
        if (!node.subtitle.empty()) {
            renderer.DrawTextEllipsis(rt, node.title, TextRole::BodySemibold,
                                      D2D1::RectF(textLeft, r.top + 6.0f, r.right - 12.0f, r.top + 25.0f),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            renderer.DrawTextEllipsis(rt, node.subtitle, TextRole::Secondary,
                                      D2D1::RectF(textLeft, r.top + 25.0f, r.right - 12.0f, r.bottom - 6.0f),
                                      pal.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                      node.middleEllipsis, true);
        } else {
            renderer.DrawTextEllipsis(rt, node.title, TextRole::Body,
                                      D2D1::RectF(textLeft, r.top + 4.0f, r.right - 12.0f, r.bottom - 4.0f),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                      node.middleEllipsis, true);
        }
        return;
    }
    case NodeKind::QrBlock: {
        // White quiet-zone card around crisp crisp ISO/IEC 18004 QR modules.
        DrawFilledRounded(rt, renderer, r, 12.0f, ColorRgba::Hex(0xFFFFFF));
        DrawRoundedBorder(rt, renderer, r, 12.0f, pal.border, 1.0f);
        return;
    }
    case NodeKind::MetadataRow: {
        // Measure label width dynamically so short labels give long values room.
        const float maxLabelW = std::min(130.0f, (r.right - r.left) * 0.42f);
        const float measuredLabelW = renderer.MeasureText(node.title, TextRole::Secondary).width + 18.0f;
        const float labelW = std::max(64.0f, std::min(maxLabelW, measuredLabelW));
        renderer.DrawTextEllipsis(rt, node.title, TextRole::Secondary,
                                  D2D1::RectF(r.left + 10.0f, r.top, r.left + labelW, r.bottom),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        renderer.DrawTextEllipsis(rt, node.rightText,
                                  node.useMonoValue ? TextRole::MonoSmall : TextRole::Body,
                                  D2D1::RectF(r.left + labelW + 6.0f, r.top, r.right - 10.0f, r.bottom),
                                  node.statusTone == StatusTone::VerifiedHttp ? pal.healthy :
                                  (node.statusTone == StatusTone::Warning ? pal.warning :
                                  (node.statusTone == StatusTone::Error ? pal.destructive : pal.textPrimary)),
                                  DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                  node.middleEllipsis, node.wordWrap);
        return;
    }
    case NodeKind::SegmentedControl: {
        DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, pal.surface);
        DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, pal.border, 1.0f);
        const int count = static_cast<int>(node.segments.size());
        if (count <= 0) return;
        const float pad = 3.0f;
        const float segW = (r.right - r.left - pad * 2.0f) / static_cast<float>(count);
        for (int s = 0; s < count; ++s) {
            D2D1_RECT_F sr = D2D1::RectF(
                r.left + pad + segW * s, r.top + pad,
                r.left + pad + segW * (s + 1), r.bottom - pad);
            const bool active = (s == node.activeSegment);
            if (active) {
                DrawFilledRounded(rt, renderer, sr, 6.0f, pal.selection);
                DrawRoundedBorder(rt, renderer, sr, 6.0f, pal.border, 1.0f);
            }
            renderer.DrawTextEllipsis(rt, node.segments[s], active ? TextRole::BodySemibold : TextRole::Body,
                                      sr, active ? pal.textPrimary : pal.textSecondary,
                                      DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        if (isFocused && showFocusRing) {
            DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, pal.focusRing, 1.5f);
        }
        return;
    }
    case NodeKind::ToggleRow: {
        if (isPressed) DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, pal.pressed);
        else if (isHovered || isFocused) DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, isFocused ? pal.selection : pal.hover);
        if (isFocused && showFocusRing) DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, pal.focusRing, 1.25f);

        float textLeft = r.left + 10.0f;
        if (node.icon != PortPeekCore::UiIconId::None) {
            ID2D1SolidColorBrush* ib = renderer.GetBrush(rt, node.enabled ? pal.textSecondary : pal.textMuted);
            DrawVectorIcon(rt, renderer.Factory(), node.icon,
                           D2D1::RectF(r.left + 10.0f, cy - 8.0f, r.left + 26.0f, cy + 8.0f), ib, 1.45f);
            textLeft = r.left + 34.0f;
        }
        renderer.DrawTextEllipsis(rt, node.title, TextRole::Body,
                                  D2D1::RectF(textLeft, r.top, r.right - 56.0f, r.bottom),
                                  node.enabled ? pal.textPrimary : pal.textMuted,
                                  DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawToggleSwitch(rt, pal, r.right - 10.0f, cy, node.togglePos, node.enabled);
        return;
    }
    case NodeKind::ServiceRow: {
        // Subtle rounded hover / selection / pressed backgrounds.
        if (isPressed && !isMoreHovered) {
            DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, pal.pressed);
        } else if (node.isSelected) {
            DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, pal.selection);
        } else if (isHovered) {
            DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, pal.hover);
        }
        if (isFocused && showFocusRing) {
            DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, pal.focusRing, 1.25f);
        }

        // Left: compact status indicator (solid green ONLY if explicitly HTTP-verified; hollow ring if observed listening).
        DrawStatusIndicator(rt, renderer.Factory(), pal, node.statusTone, r.left + 16.0f, cy, Metrics::StatusDotSize);

        // Right: three-dot contextual action button + monospaced port number aligned cleanly.
        float rightEdge = r.right - 8.0f;
        if (node.hasMoreButton) {
            const D2D1_RECT_F moreRc = D2D1::RectF(
                node.secondaryRect.left + offsetX - scrollGutter, node.secondaryRect.top + dy,
                node.secondaryRect.right + offsetX - scrollGutter, node.secondaryRect.bottom + dy);
            if (isMoreHovered) {
                DrawFilledRounded(rt, renderer, moreRc, 6.0f, pal.pressed);
            }
            const bool showMore = isHovered || node.isSelected || isFocused || isMoreHovered;
            ColorRgba moreCol = isMoreHovered ? pal.textPrimary : (showMore ? pal.textPrimary : pal.textSecondary);
            ID2D1SolidColorBrush* mb = renderer.GetBrush(rt, moreCol);
            DrawVectorIcon(rt, renderer.Factory(), PortPeekCore::UiIconId::More,
                           D2D1::RectF(moreRc.left + 5.0f, moreRc.top + 5.0f, moreRc.right - 5.0f, moreRc.bottom - 5.0f), mb, 1.55f);
            rightEdge = moreRc.left - 6.0f;
        } else if (node.hasChevron) {
            ID2D1SolidColorBrush* cb = renderer.GetBrush(rt, pal.textSecondary);
            DrawVectorIcon(rt, renderer.Factory(),
                           node.isExpanded ? PortPeekCore::UiIconId::ChevronDown : PortPeekCore::UiIconId::ChevronRight,
                           D2D1::RectF(rightEdge - 16.0f, cy - 7.0f, rightEdge - 2.0f, cy + 7.0f), cb, 1.55f);
            rightEdge -= 22.0f;
        }

        if (!node.rightText.empty()) {
            const float portW = 58.0f;
            renderer.DrawTextEllipsis(rt, node.rightText, TextRole::PortMono,
                                      D2D1::RectF(rightEdge - portW, r.top, rightEdge, r.bottom),
                                      node.enabled ? pal.textPrimary : pal.textMuted,
                                      DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rightEdge -= (portW + 10.0f);
        }

        // Optional subtle pin icon right beside the service title text.
        const float textLeft = r.left + 31.0f;
        const float titleRight = rightEdge;
        renderer.DrawTextEllipsis(rt, node.title, TextRole::ServiceTitle,
                                  D2D1::RectF(textLeft, r.top + 7.0f, titleRight - (node.isPinned ? 18.0f : 0.0f), r.top + 27.0f),
                                  node.enabled ? pal.textPrimary : pal.textMuted,
                                  DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (node.isPinned) {
            const float measuredW = std::min(titleRight - textLeft - 18.0f, renderer.MeasureText(node.title, TextRole::ServiceTitle).width);
            const float px = textLeft + measuredW + 6.0f;
            ID2D1SolidColorBrush* pb = renderer.GetBrush(rt, pal.textMuted);
            DrawVectorIcon(rt, renderer.Factory(), PortPeekCore::UiIconId::PinFilled,
                           D2D1::RectF(px, r.top + 11.5f, px + 11.5f, r.top + 23.0f), pb, 1.15f);
        }
        if (!node.subtitle.empty()) {
            renderer.DrawTextEllipsis(rt, node.subtitle, TextRole::Secondary,
                                      D2D1::RectF(textLeft, r.top + 27.0f, rightEdge, r.bottom - 7.0f),
                                      pal.textSecondary,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                      node.middleEllipsis);
        }
        return;
    }
    case NodeKind::SubRowAction:
    case NodeKind::ActionRow: {
        const bool isCompact = (r.bottom - r.top) < 42.0f;
        if (node.enabled) {
            if (isPressed) {
                DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, node.isDestructive ? pal.destructiveBg : pal.pressed);
            } else if (node.isSelected || isFocused) {
                DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, node.isDestructive ? pal.destructiveBg : pal.selection);
            } else if (isHovered) {
                DrawFilledRounded(rt, renderer, r, Metrics::RowRadius, node.isDestructive ? pal.destructiveBg : pal.hover);
            }
        }
        if (isFocused && showFocusRing) {
            DrawRoundedBorder(rt, renderer, r, Metrics::RowRadius, node.isDestructive ? pal.destructive : pal.focusRing, 1.25f);
        }

        const ColorRgba fg = !node.enabled ? pal.textMuted : (node.isDestructive ? pal.destructive : pal.textPrimary);
        const ColorRgba iconFg = !node.enabled ? pal.textMuted : (node.isDestructive ? pal.destructive : pal.textSecondary);

        float textLeft = r.left + 10.0f;
        if (node.hasColorSwatch) {
            const D2D1_RECT_F swRc = D2D1::RectF(r.left + 11.0f, cy - 7.0f, r.left + 25.0f, cy + 7.0f);
            const ColorRgba swCol = ColorRgba::Hex(node.swatchRgb);
            DrawFilledRounded(rt, renderer, swRc, 4.0f, swCol);
            DrawRoundedBorder(rt, renderer, swRc, 4.0f, ColorRgba{ pal.borderStrong.r, pal.borderStrong.g, pal.borderStrong.b, 0.55f }, 1.0f);
            textLeft = r.left + 34.0f;
        } else if (node.icon != PortPeekCore::UiIconId::None) {
            ID2D1SolidColorBrush* ib = renderer.GetBrush(rt, iconFg);
            DrawVectorIcon(rt, renderer.Factory(), node.icon,
                           D2D1::RectF(r.left + 10.0f, cy - 8.0f, r.left + 26.0f, cy + 8.0f), ib, 1.45f);
            textLeft = r.left + 34.0f;
        } else if (node.statusTone != StatusTone::None) {
            DrawStatusIndicator(rt, renderer.Factory(), pal, node.statusTone, r.left + 18.0f, cy, Metrics::StatusDotSize);
            textLeft = r.left + 34.0f;
        }

        float rightEdge = r.right - 10.0f;
        float subRight = r.right - 12.0f;
        if (node.hasChevron) {
            ID2D1SolidColorBrush* cb = renderer.GetBrush(rt, pal.textMuted);
            DrawVectorIcon(rt, renderer.Factory(),
                           node.isExpanded ? PortPeekCore::UiIconId::ChevronDown : PortPeekCore::UiIconId::ChevronRight,
                           D2D1::RectF(rightEdge - 14.0f, cy - 7.0f, rightEdge, cy + 7.0f), cb, 1.5f);
            rightEdge -= 18.0f;
            subRight = std::min(subRight, rightEdge - 4.0f);
        }
        if (node.isChecked) {
            ID2D1SolidColorBrush* cb = renderer.GetBrush(rt, pal.healthy);
            DrawVectorIcon(rt, renderer.Factory(), PortPeekCore::UiIconId::Check,
                           D2D1::RectF(rightEdge - 15.0f, cy - 7.5f, rightEdge, cy + 7.5f), cb, 1.75f);
            rightEdge -= 20.0f;
            subRight = std::min(subRight, rightEdge - 6.0f);
        }
        if (!node.shortcut.empty()) {
            float capLeft = rightEdge;
            DrawKeycap(renderer, rt, pal, node.shortcut, rightEdge, cy, &capLeft);
            rightEdge = capLeft - 8.0f;
        }
        if (!node.rightText.empty()) {
            const float rw = std::min(120.0f, renderer.MeasureText(node.rightText, TextRole::Secondary).width + 8.0f);
            const float ryTop = isCompact ? r.top : (r.top + 5.0f);
            const float ryBot = isCompact ? r.bottom : (r.top + 25.0f);
            renderer.DrawTextEllipsis(rt, node.rightText, node.useMonoValue ? TextRole::MonoSmall : TextRole::Secondary,
                                      D2D1::RectF(rightEdge - rw, ryTop, rightEdge, ryBot),
                                      node.statusTone == StatusTone::Warning ? pal.warning : pal.textSecondary,
                                      DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rightEdge -= (rw + 8.0f);
        }

        if (!node.subtitle.empty() && !isCompact) {
            renderer.DrawTextEllipsis(rt, node.title, TextRole::Body,
                                      D2D1::RectF(textLeft, r.top + 6.0f, rightEdge, r.top + 25.0f),
                                      fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            renderer.DrawTextEllipsis(rt, node.subtitle, TextRole::Secondary,
                                      D2D1::RectF(textLeft, r.top + 25.0f, std::max(textLeft + 24.0f, subRight), r.bottom - 5.0f),
                                      node.enabled ? pal.textSecondary : pal.textMuted,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                      node.middleEllipsis);
        } else {
            renderer.DrawTextEllipsis(rt, node.title, TextRole::Body,
                                      D2D1::RectF(textLeft, r.top, rightEdge, r.bottom),
                                      fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                      node.middleEllipsis);
        }
        return;
    }
    default:
        return;
    }
}

void DrawQrMatrix(ID2D1RenderTarget* rt, D2DRenderer& renderer, const QrCode::QrMatrix& qr, const SceneRect& qrCard, float scrollY) {
    if (qr.size <= 0 || qrCard.Width() <= 10.0f) return;
    const auto layout = PortPeekCore::ComputeQrLayout(qr.size, qrCard.Width(), qrCard.Height(), 4);
    if (!layout.valid) return;
    const float mod = static_cast<float>(layout.moduleSizePx);
    const float ox = qrCard.left + layout.offsetX + static_cast<float>(layout.quietZoneModules) * mod;
    const float oy = qrCard.top - scrollY + layout.offsetY + static_cast<float>(layout.quietZoneModules) * mod;
    ID2D1SolidColorBrush* black = renderer.GetBrush(rt, ColorRgba::Hex(0x111113));
    if (!black) return;
    const D2D1_ANTIALIAS_MODE prevAA = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    for (int y = 0; y < qr.size; ++y) {
        int x = 0;
        while (x < qr.size) {
            if (!qr.Get(x, y)) { ++x; continue; }
            int runEnd = x + 1;
            while (runEnd < qr.size && qr.Get(runEnd, y)) ++runEnd;
            rt->FillRectangle(D2D1::RectF(
                ox + x * mod, oy + y * mod,
                ox + runEnd * mod, oy + (y + 1) * mod), black);
            x = runEnd;
        }
    }
    rt->SetAntialiasMode(prevAA);
}

} // namespace

void DrawScene(
    D2DRenderer& renderer,
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    const SceneModel& scene,
    float panelOffsetX,
    float panelAlpha) {
    if (!rt) return;

    const float w = scene.widthDip;
    const float h = scene.heightDip;

    // 1. Subtle outer hairline border (DWM provides native rounded clipping + shadow).
    ID2D1SolidColorBrush* borderBrush = renderer.GetBrush(rt, pal.border);
    if (borderBrush) {
        rt->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f),
                              Metrics::OuterCornerRadius, Metrics::OuterCornerRadius),
            borderBrush, 1.0f);
    }

    // 2. Clean outer surface — no bottom horizontal bar (avoiding resize-handle confusion).

    // Optional directional panel transition layer.
    const bool useLayer = (panelAlpha < 0.999f);
    if (useLayer) {
        rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                            D2D1::IdentityMatrix(), panelAlpha), nullptr);
    }

    // 3. Header (brand mark + title + right icon buttons).
    const float pad = Metrics::OuterPad;
    const float hdrTop = 6.0f;
    const float hdrBottom = hdrTop + Metrics::HeaderHeight;
    const float hdrCy = (hdrTop + hdrBottom) * 0.5f;

    float titleLeft = pad + panelOffsetX;
    if (scene.header.isRoot) {
        ID2D1SolidColorBrush* logoBrush = renderer.GetBrush(rt, pal.textPrimary);
        DrawVectorIcon(rt, renderer.Factory(), PortPeekCore::UiIconId::BrandLogo,
                       D2D1::RectF(titleLeft, hdrCy - 11.0f, titleLeft + 22.0f, hdrCy + 11.0f), logoBrush, 1.6f);
        titleLeft += 30.0f;
    } else {
        titleLeft += 34.0f; // Space for Back button inside header.buttons
    }

    float titleRight = w - pad;
    if (!scene.header.buttons.empty()) {
        for (const auto& btn : scene.header.buttons) {
            if (btn.rect.left > w * 0.5f) {
                titleRight = std::min(titleRight, btn.rect.left - 8.0f);
            }
        }
    }
    renderer.DrawTextEllipsis(rt, scene.header.title, TextRole::AppTitle,
                              D2D1::RectF(titleLeft, hdrTop, titleRight + panelOffsetX, hdrBottom),
                              pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    for (size_t i = 0; i < scene.header.buttons.size(); ++i) {
        const auto& btn = scene.header.buttons[i];
        const D2D1_RECT_F br = D2D1::RectF(btn.rect.left + panelOffsetX, btn.rect.top, btn.rect.right + panelOffsetX, btn.rect.bottom);
        if (static_cast<int>(i) == scene.hoveredHeaderBtn) {
            DrawFilledRounded(rt, renderer, br, 7.0f, pal.hover);
        }
        ID2D1SolidColorBrush* ib = renderer.GetBrush(rt, (static_cast<int>(i) == scene.hoveredHeaderBtn) ? pal.textPrimary : pal.textSecondary);
        DrawVectorIcon(rt, renderer.Factory(), btn.icon,
                       D2D1::RectF(br.left + 6.0f, br.top + 6.0f, br.right - 6.0f, br.bottom - 6.0f), ib, 1.5f);
    }

    // 4. Search input container (actual text editing handled by seamless child EDIT window).
    if (scene.hasSearchBar) {
        const D2D1_RECT_F sr = D2D1::RectF(
            scene.searchRect.left + panelOffsetX, scene.searchRect.top,
            scene.searchRect.right + panelOffsetX, scene.searchRect.bottom);
        const float sCy = (sr.top + sr.bottom) * 0.5f;
        DrawFilledRounded(rt, renderer, sr, Metrics::RowRadius, pal.surface);
        DrawRoundedBorder(rt, renderer, sr, Metrics::RowRadius,
                          scene.searchFocused ? pal.borderStrong : pal.border, 1.0f);

        ID2D1SolidColorBrush* sb = renderer.GetBrush(rt, scene.searchFocused ? pal.textPrimary : pal.textSecondary);
        DrawVectorIcon(rt, renderer.Factory(), PortPeekCore::UiIconId::Search,
                       D2D1::RectF(sr.left + 12.0f, sCy - 7.5f, sr.left + 27.0f, sCy + 7.5f), sb, 1.5f);

        if (scene.searchEmpty) {
            float hintRight = sr.right - 10.0f;
            DrawKeycap(renderer, rt, pal, L"Ctrl F", hintRight, sCy, &hintRight);
            if (scene.renderSearchTextInD2D) {
                renderer.DrawTextEllipsis(rt, scene.searchPlaceholder, TextRole::Body,
                                          D2D1::RectF(sr.left + 35.0f, sr.top, hintRight - 8.0f, sr.bottom),
                                          pal.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        } else if (scene.renderSearchTextInD2D) {
            renderer.DrawTextEllipsis(rt, scene.searchText, TextRole::Body,
                                      D2D1::RectF(sr.left + 35.0f, sr.top, sr.right - 12.0f, sr.bottom),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    // 5. Scrollable content area (clipped cleanly between search/header and footer).
    const float scrollGutter = (scene.maxScrollYDip > 1.0f) ? 8.0f : 0.0f;
    const D2D1_RECT_F clipRect = D2D1::RectF(0.0f, scene.scrollTopDip, w, scene.scrollBottomDip);
    rt->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    for (size_t i = 0; i < scene.nodes.size(); ++i) {
        const auto& node = scene.nodes[i];
        const float top = node.rect.top - (node.isFixed ? 0.0f : scene.scrollYDip);
        const float bot = node.rect.bottom - (node.isFixed ? 0.0f : scene.scrollYDip);
        if (bot < scene.scrollTopDip - 2.0f || top > scene.scrollBottomDip + 2.0f) continue;

        DrawSingleNode(
            renderer, rt, pal, node,
            static_cast<int>(i) == scene.hoveredIndex,
            static_cast<int>(i) == scene.hoveredIndex && scene.hoveredMoreButton,
            static_cast<int>(i) == scene.pressedIndex,
            static_cast<int>(i) == scene.focusedIndex,
            scene.showFocusRing,
            scene.scrollYDip,
            panelOffsetX,
            scrollGutter);

        if (node.kind == NodeKind::QrBlock && scene.qrMatrix.size > 0) {
            DrawQrMatrix(rt, renderer, scene.qrMatrix, node.rect, scene.scrollYDip);
        }
    }

    rt->PopAxisAlignedClip();

    // 6. Restrained scrollbar thumb when content overflows.
    if (scene.maxScrollYDip > 1.0f) {
        const float viewH = scene.scrollBottomDip - scene.scrollTopDip;
        const float trackTop = scene.scrollTopDip + 4.0f;
        const float trackH = std::max(24.0f, viewH - 8.0f);
        const float totalH = viewH + scene.maxScrollYDip;
        const float thumbH = std::max(28.0f, trackH * (viewH / totalH));
        const float frac = std::max(0.0f, std::min(1.0f, scene.scrollYDip / scene.maxScrollYDip));
        const float thumbTop = trackTop + frac * (trackH - thumbH);
        DrawFilledRounded(rt, renderer,
                          D2D1::RectF(w - 7.0f, thumbTop, w - 3.0f, thumbTop + thumbH),
                          2.0f, pal.scrollbarThumb);
    }

    // 7b. Theme-aware tooltip overlay (never white-on-dark, never obscures footer actions).
    if (scene.hasTooltip && !scene.tooltipText.empty()) {
        const float maxTipW = w - pad * 2.0f - 8.0f;
        const D2D1_SIZE_F measured = renderer.MeasureText(scene.tooltipText, TextRole::Secondary, maxTipW - 20.0f, 160.0f, true);
        const float tipW = std::min(maxTipW, std::max(80.0f, measured.width + 22.0f));
        const float tipH = std::min(120.0f, std::max(28.0f, measured.height + 14.0f));
        const float safeBottom = (scene.footer.visible ? scene.footer.rect.top : h) - 8.0f;

        float tipLeft = std::max(pad, std::min(w - pad - tipW, scene.tooltipAnchorRect.left + 8.0f));
        float tipTop = scene.tooltipAnchorRect.bottom + 6.0f;
        if (tipTop + tipH > safeBottom) {
            tipTop = scene.tooltipAnchorRect.top - tipH - 6.0f;
        }
        if (tipTop < scene.headerBottomDip + 4.0f) {
            tipTop = std::max(scene.headerBottomDip + 4.0f, safeBottom - tipH);
        }

        const D2D1_RECT_F tipRc = D2D1::RectF(tipLeft, tipTop, tipLeft + tipW, tipTop + tipH);
        const ColorRgba tipBg = pal.isDark ? ColorRgba::Hex(0x1E1E22, 0.98f) : ColorRgba::Hex(0xFFFFFF, 0.99f);
        const ColorRgba tipBd = pal.isDark ? ColorRgba::Hex(0x3A3A42) : ColorRgba::Hex(0xC8C8CE);
        DrawFilledRounded(rt, renderer, tipRc, 8.0f, tipBg);
        DrawRoundedBorder(rt, renderer, tipRc, 8.0f, tipBd, 1.0f);
        renderer.DrawTextEllipsis(rt, scene.tooltipText, TextRole::Secondary,
                                  D2D1::RectF(tipRc.left + 11.0f, tipRc.top + 6.0f, tipRc.right - 11.0f, tipRc.bottom - 6.0f),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                  false, true);
    }

    if (useLayer) {
        rt->PopLayer();
    }

    // 8. Footer with top divider + dynamic selection-aware left action & right Actions Ctrl+K.
    if (scene.footer.visible) {
        const D2D1_RECT_F fr = scene.footer.rect.ToD2D();
        const float fCy = (fr.top + fr.bottom) * 0.5f;
        ID2D1SolidColorBrush* div = renderer.GetBrush(rt, pal.divider);
        if (div) {
            rt->DrawLine(D2D1::Point2F(0.0f, fr.top + 0.5f), D2D1::Point2F(w, fr.top + 0.5f), div, 1.0f);
        }

        if (!scene.footer.leftLabel.empty()) {
            const D2D1_RECT_F lr = scene.footer.leftRect.ToD2D();
            if (scene.hoveredFooterSide == 0 && scene.footer.leftEnabled) {
                DrawFilledRounded(rt, renderer, lr, 6.0f, pal.hover);
            }
            const float lblW = std::min(lr.right - lr.left - 44.0f,
                                        renderer.MeasureText(scene.footer.leftLabel, TextRole::Secondary).width + 4.0f);
            renderer.DrawTextEllipsis(rt, scene.footer.leftLabel, TextRole::Secondary,
                                      D2D1::RectF(lr.left + 8.0f, lr.top, lr.left + 8.0f + lblW, lr.bottom),
                                      scene.footer.leftEnabled ? pal.textSecondary : pal.textMuted,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (!scene.footer.leftShortcut.empty()) {
                const D2D1_SIZE_F ksz = renderer.MeasureText(scene.footer.leftShortcut, TextRole::Keycap, 120.0f, 24.0f);
                const float kw = std::max(20.0f, ksz.width + 11.0f);
                DrawKeycap(renderer, rt, pal, scene.footer.leftShortcut, lr.left + 8.0f + lblW + 6.0f + kw, fCy);
            }
        }

        if (!scene.footer.rightLabel.empty()) {
            const D2D1_RECT_F rr = scene.footer.rightRect.ToD2D();
            if (scene.hoveredFooterSide == 1 && scene.footer.rightEnabled) {
                DrawFilledRounded(rt, renderer, rr, 6.0f, pal.hover);
            }
            float lblRight = rr.right - 6.0f;
            if (!scene.footer.rightShortcut.empty()) {
                DrawKeycap(renderer, rt, pal, scene.footer.rightShortcut, lblRight, fCy, &lblRight);
                lblRight -= 6.0f;
            }
            renderer.DrawTextEllipsis(rt, scene.footer.rightLabel, TextRole::Secondary,
                                      D2D1::RectF(rr.left + 8.0f, rr.top, lblRight, rr.bottom),
                                      scene.footer.rightEnabled ? pal.textPrimary : pal.textMuted,
                                      DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    // 9. Inline feedback pill drawn AFTER footer so it cleanly replaces footer labels
    //    while active and never overlaps usable content rows.
    if (scene.hasFeedback && !scene.feedbackText.empty() && scene.feedbackOpacity > 0.01f) {
        const float fbTop = scene.footer.visible ? (scene.footer.rect.top + 6.0f) : (h - 36.0f);
        const float fbBottom = scene.footer.visible ? (scene.footer.rect.bottom - 6.0f) : (h - 8.0f);
        if (scene.footer.visible) {
            ID2D1SolidColorBrush* bgMask = renderer.GetBrush(rt, ColorRgba{ pal.background.r, pal.background.g, pal.background.b, scene.feedbackOpacity });
            rt->FillRectangle(D2D1::RectF(2.0f, scene.footer.rect.top + 1.5f, w - 2.0f, scene.footer.rect.bottom - 1.5f), bgMask);
        }
        const D2D1_RECT_F fbRc = D2D1::RectF(pad, fbTop, w - pad, fbBottom);
        ColorRgba toneCol = pal.textPrimary;
        if (scene.feedbackTone == PortPeekCore::FeedbackTone::Success) toneCol = pal.healthy;
        else if (scene.feedbackTone == PortPeekCore::FeedbackTone::Warning) toneCol = pal.warning;
        else if (scene.feedbackTone == PortPeekCore::FeedbackTone::Error) toneCol = pal.destructive;

        DrawFilledRounded(rt, renderer, fbRc, 8.0f, ColorRgba{ pal.surface.r, pal.surface.g, pal.surface.b, scene.feedbackOpacity });
        DrawRoundedBorder(rt, renderer, fbRc, 8.0f, ColorRgba{ toneCol.r, toneCol.g, toneCol.b, 0.55f * scene.feedbackOpacity }, 1.0f);
        renderer.DrawTextEllipsis(rt, scene.feedbackText, TextRole::Secondary,
                                  D2D1::RectF(fbRc.left + 12.0f, fbRc.top, fbRc.right - 12.0f, fbRc.bottom),
                                  ColorRgba{ pal.textPrimary.r, pal.textPrimary.g, pal.textPrimary.b, scene.feedbackOpacity },
                                  DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

} // namespace PortPeekUi
