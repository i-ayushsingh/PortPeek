#include "core/placement.h"

#include <algorithm>
#include <cstdlib>

namespace PortPeekCore {

namespace {

int ClampInt(int value, int lo, int hi) {
    if (lo > hi) return lo;
    return std::max(lo, std::min(value, hi));
}

bool RectsOverlap(const RectI& a, const RectI& b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

} // namespace

TaskbarEdge DetectTaskbarEdge(const RectI& monitorRect, const RectI& workAreaRect, const PointI& refPoint) {
    if (workAreaRect.bottom < monitorRect.bottom) return TaskbarEdge::Bottom;
    if (workAreaRect.top > monitorRect.top) return TaskbarEdge::Top;
    if (workAreaRect.left > monitorRect.left) return TaskbarEdge::Left;
    if (workAreaRect.right < monitorRect.right) return TaskbarEdge::Right;
    (void)refPoint;
    return TaskbarEdge::AutoHideOrUnknown;
}

bool IsValidIconRect(const RectI& iconRect, const RectI& monitorRect) {
    if (iconRect.IsEmpty()) return false;
    const int w = iconRect.Width();
    const int h = iconRect.Height();
    // Reject absurdly large rects or degenerate points.
    if (w < 8 || h < 8 || w > 256 || h > 256) return false;
    // Allow slight tolerance in case taskbar sits just at monitor edge.
    RectI expanded{ monitorRect.left - 8, monitorRect.top - 8, monitorRect.right + 8, monitorRect.bottom + 8 };
    return RectsOverlap(iconRect, expanded);
}

PlacementResult ComputeFlyoutPlacement(const PlacementRequest& req) {
    PlacementResult res;

    RectI work = req.workAreaRect;
    if (work.IsEmpty()) {
        work = req.monitorRect;
    }
    if (work.IsEmpty()) {
        work = { 0, 0, 1280, 720 };
    }
    const RectI mon = req.monitorRect.IsEmpty() ? work : req.monitorRect;

    const int margin = std::max(0, req.edgeMarginPx);
    const int gap = std::max(0, req.anchorGapPx);
    const int availW = std::max(100, work.Width() - 2 * margin);
    const int availH = std::max(100, work.Height() - 2 * margin);

    const int winW = std::min(std::max(100, req.widthPx), availW);
    const int maxCap = req.maxHeightCapPx > 0 ? std::min(availH, req.maxHeightCapPx) : availH;
    res.maxAllowedHeightPx = std::max(req.minHeightPx > 0 ? std::min(req.minHeightPx, availH) : 100, maxCap);
    const int winH = ClampInt(req.desiredHeightPx, std::min(req.minHeightPx, res.maxAllowedHeightPx), res.maxAllowedHeightPx);

    // Determine effective anchor point and rect.
    const bool useRect = (req.anchor.hasExplicitRect && IsValidIconRect(req.anchor.iconRect, mon));
    PointI targetPt = useRect ? PointI{ req.anchor.iconRect.CenterX(), req.anchor.iconRect.CenterY() }
                              : req.anchor.clickPoint;

    TaskbarEdge edge = req.anchor.taskbarEdge;
    if (edge == TaskbarEdge::AutoHideOrUnknown) {
        edge = DetectTaskbarEdge(mon, work, targetPt);
    }
    if (edge == TaskbarEdge::AutoHideOrUnknown) {
        // Infer nearest edge for auto-hidden taskbars.
        const int distBottom = std::abs(mon.bottom - targetPt.y);
        const int distTop    = std::abs(targetPt.y - mon.top);
        const int distLeft   = std::abs(targetPt.x - mon.left);
        const int distRight  = std::abs(mon.right - targetPt.x);
        const int minDist = std::min({ distBottom, distTop, distLeft, distRight });
        if (minDist == distBottom) edge = TaskbarEdge::Bottom;
        else if (minDist == distTop) edge = TaskbarEdge::Top;
        else if (minDist == distLeft) edge = TaskbarEdge::Left;
        else edge = TaskbarEdge::Right;
    }
    res.resolvedEdge = edge;

    int x = 0;
    int y = 0;
    PointerSide side = PointerSide::None;

    if (req.mode == AnchorMode::RememberPosition && req.hasRememberedPosition) {
        const int spanW = std::max(0, work.Width() - winW - 2 * margin);
        const int spanH = std::max(0, work.Height() - winH - 2 * margin);
        const double nx = std::max(0.0, std::min(1.0, req.rememberedNormX));
        const double ny = std::max(0.0, std::min(1.0, req.rememberedNormY));
        x = work.left + margin + static_cast<int>(nx * spanW + 0.5);
        y = work.top + margin + static_cast<int>(ny * spanH + 0.5);
        side = PointerSide::None;
    } else if (req.anchor.source == AnchorSource::HotkeyCorner && !useRect) {
        // Deliberate tray-corner placement based on taskbar edge.
        switch (edge) {
        case TaskbarEdge::Top:
            x = work.right - winW - margin;
            y = work.top + margin;
            break;
        case TaskbarEdge::Left:
            x = work.left + margin;
            y = work.bottom - winH - margin;
            break;
        case TaskbarEdge::Right:
            x = work.right - winW - margin;
            y = work.bottom - winH - margin;
            break;
        case TaskbarEdge::Bottom:
        default:
            x = work.right - winW - margin;
            y = work.bottom - winH - margin;
            break;
        }
        side = PointerSide::None;
    } else if (req.anchor.isOverflowInvocation && req.mode == AnchorMode::Automatic) {
        // Batch 3.5: Automatic mode for hidden Windows tray overflow.
        // Once the overflow popup dismisses, align directly above/beside the
        // taskbar work-area edge while preserving the horizontal invocation X
        // (eliminates the large vertical gap above the taskbar!).
        switch (edge) {
        case TaskbarEdge::Top:
            x = targetPt.x - winW / 2;
            y = work.top + margin;
            side = PointerSide::Top;
            break;
        case TaskbarEdge::Left:
            x = work.left + margin;
            y = targetPt.y - winH / 2;
            side = PointerSide::Left;
            break;
        case TaskbarEdge::Right:
            x = work.right - winW - margin;
            y = targetPt.y - winH / 2;
            side = PointerSide::Right;
            break;
        case TaskbarEdge::Bottom:
        default:
            x = targetPt.x - winW / 2;
            y = work.bottom - winH - margin;
            side = PointerSide::Bottom;
            break;
        }
    } else if (req.anchor.isOverflowInvocation) {
        // FollowIcon mode: anchor directly relative to the overflow icon / click point.
        const int anchorTop = useRect ? req.anchor.iconRect.top : targetPt.y;
        const int anchorBottom = useRect ? req.anchor.iconRect.bottom : targetPt.y;
        const int anchorLeft = useRect ? req.anchor.iconRect.left : targetPt.x;
        const int anchorRight = useRect ? req.anchor.iconRect.right : targetPt.x;

        if (edge == TaskbarEdge::Top) {
            x = targetPt.x - winW / 2;
            y = anchorBottom + gap;
            side = PointerSide::Top;
            if (y + winH > work.bottom - margin) {
                y = work.bottom - winH - margin;
                side = PointerSide::None;
            }
        } else if (edge == TaskbarEdge::Left) {
            x = anchorRight + gap;
            y = targetPt.y - winH / 2;
            side = PointerSide::Left;
            if (x + winW > work.right - margin) {
                x = work.right - winW - margin;
                side = PointerSide::None;
            }
        } else if (edge == TaskbarEdge::Right) {
            x = anchorLeft - winW - gap;
            y = targetPt.y - winH / 2;
            side = PointerSide::Right;
            if (x < work.left + margin) {
                x = work.left + margin;
                side = PointerSide::None;
            }
        } else {
            // Bottom taskbar (most common): open directly above the overflow icon click.
            x = targetPt.x - winW / 2;
            y = anchorTop - winH - gap;
            side = PointerSide::Bottom;
            if (y < work.top + margin) {
                // Not enough room above — place below if possible, else clamp inside work area.
                if (anchorBottom + gap + winH <= work.bottom - margin) {
                    y = anchorBottom + gap;
                    side = PointerSide::Top;
                } else {
                    y = work.top + margin;
                    side = PointerSide::None;
                }
            }
        }
    } else {
        // Visible tray icon (or explicit click point).
        const int anchorTop = useRect ? req.anchor.iconRect.top : targetPt.y;
        const int anchorBottom = useRect ? req.anchor.iconRect.bottom : targetPt.y;
        const int anchorLeft = useRect ? req.anchor.iconRect.left : targetPt.x;
        const int anchorRight = useRect ? req.anchor.iconRect.right : targetPt.x;

        switch (edge) {
        case TaskbarEdge::Top:
            x = targetPt.x - winW / 2;
            y = std::max(work.top + margin, anchorBottom + gap);
            side = PointerSide::Top;
            break;
        case TaskbarEdge::Left:
            x = std::max(work.left + margin, anchorRight + gap);
            y = targetPt.y - winH / 2;
            side = PointerSide::Left;
            break;
        case TaskbarEdge::Right:
            x = std::min(work.right - winW - margin, anchorLeft - winW - gap);
            y = targetPt.y - winH / 2;
            side = PointerSide::Right;
            break;
        case TaskbarEdge::Bottom:
        default:
            x = targetPt.x - winW / 2;
            y = std::min(work.bottom - winH - margin, anchorTop - winH - gap);
            side = PointerSide::Bottom;
            break;
        }
    }

    // Strictly clamp within target monitor's work area.
    const int minX = work.left + margin;
    const int maxX = work.right - winW - margin;
    const int minY = work.top + margin;
    const int maxY = work.bottom - winH - margin;

    const int clampedX = ClampInt(x, minX, maxX);
    const int clampedY = ClampInt(y, minY, maxY);
    if (clampedX != x || clampedY != y) {
        res.clamped = true;
    }
    x = clampedX;
    y = clampedY;

    res.windowRect = { x, y, x + winW, y + winH };

    // Compute subtle pointer tip alignment, clamped clear of rounded corners.
    if (req.enablePointer && side != PointerSide::None && req.pointerHeightPx > 0) {
        const int minClear = req.cornerRadiusPx + req.pointerHalfWidthPx + 2;
        if (side == PointerSide::Bottom || side == PointerSide::Top) {
            const int rawOffset = targetPt.x - x;
            res.pointerOffsetPx = ClampInt(rawOffset, minClear, std::max(minClear, winW - minClear));
            res.pointerSide = side;
            res.pointerHeightPx = req.pointerHeightPx;
        } else {
            const int rawOffset = targetPt.y - y;
            res.pointerOffsetPx = ClampInt(rawOffset, minClear, std::max(minClear, winH - minClear));
            res.pointerSide = side;
            res.pointerHeightPx = req.pointerHeightPx;
        }
    } else {
        res.pointerSide = PointerSide::None;
        res.pointerHeightPx = 0;
    }

    // Entrance slide offset (approx 6 px/DIPs scaled by caller) toward final position.
    switch (edge) {
    case TaskbarEdge::Top:    res.slideOffsetY = -6; break;
    case TaskbarEdge::Left:   res.slideOffsetX = -6; break;
    case TaskbarEdge::Right:  res.slideOffsetX = 6;  break;
    case TaskbarEdge::Bottom:
    default:                  res.slideOffsetY = 6;  break;
    }

    return res;
}

} // namespace PortPeekCore
