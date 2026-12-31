#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "core/placement.h"

namespace PortPeekShell {

enum class InvocationKind {
    MouseTrayIcon,   // Click on visible or overflow tray icon
    KeyboardHotkey,  // Win+Alt+P or second-instance launch
    KeepAnchor       // Navigation/resize while flyout is already open
};

class TrayPlacementController {
public:
    // Resolves the opening anchor using Shell_NotifyIconGetRect when valid,
    // click point for hidden overflow popup / fallback, and tray corner for
    // keyboard/hotkey invocations. Retains the resolved anchor for resizes.
    PortPeekCore::PlacementAnchor CaptureAnchor(
        HWND trayOwnerHwnd,
        UINT trayIconId,
        POINT clickPt,
        InvocationKind kind);

    // Recomputes window bounds for the current retained anchor, desired DIP
    // size, anchor mode, and live monitor/work-area/DPI.
    PortPeekCore::PlacementResult Compute(
        float desiredWidthDip,
        float desiredHeightDip,
        UINT dpi,
        bool enablePointer = true,
        PortPeekCore::AnchorMode mode = PortPeekCore::AnchorMode::Automatic,
        bool hasRemembered = false,
        double rememberedNormX = 0.0,
        double rememberedNormY = 0.0) const;

    // Updates DPI when monitor changes (e.g., WM_DPICHANGED).
    UINT GetAnchorDpi() const;
    const PortPeekCore::PlacementAnchor& RetainedAnchor() const { return m_anchor; }
    bool HasAnchor() const { return m_hasAnchor; }
    void ClearAnchor() { m_hasAnchor = false; }

private:
    PortPeekCore::PlacementAnchor m_anchor;
    bool m_hasAnchor = false;
};

} // namespace PortPeekShell
