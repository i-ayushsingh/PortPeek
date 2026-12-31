#pragma once

// Single authoritative tray flyout placement and pointer-tail geometry math.
// Pure domain code: no Win32 or UI headers.

#include <cstdint>

namespace PortPeekCore {

struct RectI {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool IsEmpty() const { return right <= left || bottom <= top; }
    bool Contains(int x, int y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
    int CenterX() const { return left + (right - left) / 2; }
    int CenterY() const { return top + (bottom - top) / 2; }
};

struct PointI {
    int x = 0;
    int y = 0;
};

enum class AnchorMode {
    Automatic = 0,       // Visible icon -> beside icon; overflow -> taskbar edge keeping horizontal X
    FollowIcon = 1,      // Always follow icon bounds / invocation coordinates directly
    RememberPosition = 2 // Restore user-saved monitor-relative coordinates safely
};

enum class AnchorSource {
    TrayIconRect,       // Valid rect returned by Shell_NotifyIconGetRect
    ClickPoint,         // Actual mouse/overflow click coordinates
    HotkeyCorner,       // Keyboard/hotkey fallback -> tray corner of active monitor
    RetainedAnchor      // Preserved opening anchor during resize/navigation
};

enum class TaskbarEdge {
    Bottom,
    Top,
    Left,
    Right,
    AutoHideOrUnknown
};

enum class PointerSide {
    None,
    Bottom,
    Top,
    Left,
    Right
};

struct PlacementAnchor {
    AnchorSource source = AnchorSource::HotkeyCorner;
    RectI iconRect;          // Valid when source == TrayIconRect
    PointI clickPoint;       // Valid when source == ClickPoint or fallback
    bool hasExplicitRect = false;
    bool isOverflowInvocation = false;
    TaskbarEdge taskbarEdge = TaskbarEdge::Bottom;
};

struct PlacementRequest {
    PlacementAnchor anchor;
    AnchorMode mode = AnchorMode::Automatic;
    bool hasRememberedPosition = false;
    double rememberedNormX = 0.0; // Normalized 0..1 relative to workArea width
    double rememberedNormY = 0.0; // Normalized 0..1 relative to workArea height
    RectI monitorRect;       // Full monitor bounds (may have negative coords)
    RectI workAreaRect;      // Monitor work area excluding docked taskbar
    int widthPx = 416;       // Window outer width in physical pixels
    int desiredHeightPx = 400; // Desired content height in physical pixels
    int minHeightPx = 120;
    int maxHeightCapPx = 760;
    int edgeMarginPx = 12;   // Minimum gap from work-area edges
    int anchorGapPx = 10;    // Gap between icon/click anchor and flyout edge
    int pointerHalfWidthPx = 8;
    int pointerHeightPx = 7;
    int cornerRadiusPx = 14;
    bool enablePointer = true;
};

struct PlacementResult {
    RectI windowRect;        // Clamped outer window bounds on virtual desktop
    PointerSide pointerSide = PointerSide::None;
    int pointerOffsetPx = 0; // Offset along the edge from window top/left to tip center
    int pointerHeightPx = 0; // 0 when pointer is hidden
    int slideOffsetX = 0;    // Opening animation start offset X (toward anchor)
    int slideOffsetY = 0;    // Opening animation start offset Y (toward anchor)
    int maxAllowedHeightPx = 0;
    bool clamped = false;
    TaskbarEdge resolvedEdge = TaskbarEdge::Bottom;
};

// Detects which edge of the monitor hosts a docked taskbar.
TaskbarEdge DetectTaskbarEdge(const RectI& monitorRect, const RectI& workAreaRect, const PointI& refPoint);

// Validates that an icon rect is non-empty, sane in size, and overlaps the monitor.
bool IsValidIconRect(const RectI& iconRect, const RectI& monitorRect);

// Computes deterministic flyout window bounds, pointer alignment, and animation
// entrance direction. Always keeps the entire flyout inside workAreaRect.
PlacementResult ComputeFlyoutPlacement(const PlacementRequest& req);

} // namespace PortPeekCore
