#include "shell/tray_placement.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace PortPeekShell {

namespace {

PortPeekCore::RectI ToRectI(const RECT& r) {
    return { r.left, r.top, r.right, r.bottom };
}

bool IsLikelyOverflowWindow(POINT pt) {
    HWND hAtPt = WindowFromPoint(pt);
    if (!hAtPt) return false;
    HWND hRoot = GetAncestor(hAtPt, GA_ROOT);
    wchar_t cls[128] = {};
    if (GetClassNameW(hRoot ? hRoot : hAtPt, cls, 128) > 0) {
        if (wcscmp(cls, L"NotifyIconOverflowWindow") == 0 ||
            wcscmp(cls, L"TopLevelWindowForOverflowXamlIsland") == 0) {
            return true;
        }
    }
    return false;
}

UINT QueryMonitorDpi(HMONITOR hMon) {
    if (!hMon) return 96;
    typedef HRESULT(WINAPI* fnGetDpiForMonitor)(HMONITOR, int, UINT*, UINT*);
    static fnGetDpiForMonitor pGetDpi = []() -> fnGetDpiForMonitor {
        HMODULE h = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!h) return nullptr;
        return reinterpret_cast<fnGetDpiForMonitor>(GetProcAddress(h, "GetDpiForMonitor"));
    }();
    if (pGetDpi) {
        UINT dpiX = 96, dpiY = 96;
        if (SUCCEEDED(pGetDpi(hMon, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) && dpiX > 0) {
            return dpiX;
        }
    }
    HDC hdc = GetDC(nullptr);
    UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return dpi > 0 ? dpi : 96;
}

} // namespace

PortPeekCore::PlacementAnchor TrayPlacementController::CaptureAnchor(
    HWND trayOwnerHwnd,
    UINT trayIconId,
    POINT clickPt,
    InvocationKind kind) {
    if (kind == InvocationKind::KeepAnchor && m_hasAnchor) {
        return m_anchor;
    }

    PortPeekCore::PlacementAnchor anchor;
    POINT cursorPt = clickPt;
    if (cursorPt.x == 0 && cursorPt.y == 0) {
        GetCursorPos(&cursorPt);
    }
    anchor.clickPoint = { cursorPt.x, cursorPt.y };

    HMONITOR hMon = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);
    const PortPeekCore::RectI monRect = ToRectI(mi.rcMonitor);
    const PortPeekCore::RectI workRect = ToRectI(mi.rcWork);
    anchor.taskbarEdge = PortPeekCore::DetectTaskbarEdge(monRect, workRect, anchor.clickPoint);

    // Check Shell_NotifyIconGetRect for visible or overflow icon bounds.
    RECT iconRc = {};
    bool gotIconRect = false;
    if (trayOwnerHwnd) {
        NOTIFYICONIDENTIFIER nii = {};
        nii.cbSize = sizeof(nii);
        nii.hWnd = trayOwnerHwnd;
        nii.uID = trayIconId;
        if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &iconRc))) {
            PortPeekCore::RectI ri = ToRectI(iconRc);
            HMONITOR iconMon = MonitorFromPoint({ ri.CenterX(), ri.CenterY() }, MONITOR_DEFAULTTONEAREST);
            MONITORINFO imi = { sizeof(imi) };
            GetMonitorInfoW(iconMon, &imi);
            if (PortPeekCore::IsValidIconRect(ri, ToRectI(imi.rcMonitor))) {
                gotIconRect = true;
                anchor.iconRect = ri;
                anchor.hasExplicitRect = true;
            }
        }
    }

    if (kind == InvocationKind::KeyboardHotkey) {
        if (gotIconRect) {
            // If the icon rect is visible on the taskbar (not hidden inside a
            // closed overflow popup), check if it lies inside the taskbar strip.
            // Otherwise fall back to the active monitor's tray corner.
            const bool insideWork = workRect.Contains(anchor.iconRect.CenterX(), anchor.iconRect.CenterY());
            if (!insideWork && monRect.Contains(anchor.iconRect.CenterX(), anchor.iconRect.CenterY())) {
                anchor.source = PortPeekCore::AnchorSource::TrayIconRect;
            } else {
                anchor.source = PortPeekCore::AnchorSource::HotkeyCorner;
                anchor.hasExplicitRect = false;
            }
        } else {
            anchor.source = PortPeekCore::AnchorSource::HotkeyCorner;
            anchor.hasExplicitRect = false;
        }
    } else {
        // Mouse invocation (visible tray icon OR hidden overflow popup).
        const bool overflowByWindow = IsLikelyOverflowWindow(cursorPt);
        const bool clickInsideWork = workRect.Contains(cursorPt.x, cursorPt.y);
        const bool iconMatchesClick = gotIconRect &&
            std::abs(anchor.iconRect.CenterX() - cursorPt.x) < 120 &&
            std::abs(anchor.iconRect.CenterY() - cursorPt.y) < 120;

        if (overflowByWindow || (clickInsideWork && !iconMatchesClick)) {
            anchor.isOverflowInvocation = true;
            if (iconMatchesClick) {
                anchor.source = PortPeekCore::AnchorSource::TrayIconRect;
            } else {
                anchor.source = PortPeekCore::AnchorSource::ClickPoint;
                anchor.hasExplicitRect = false;
            }
        } else if (gotIconRect) {
            anchor.source = PortPeekCore::AnchorSource::TrayIconRect;
            // If the reported rect sits far from the actual click (e.g. Windows 11
            // overflow chevron fallback), prefer the real click coordinate!
            if (!iconMatchesClick && (clickPt.x != 0 || clickPt.y != 0)) {
                anchor.source = PortPeekCore::AnchorSource::ClickPoint;
                anchor.hasExplicitRect = false;
                anchor.isOverflowInvocation = true;
            }
        } else {
            anchor.source = PortPeekCore::AnchorSource::ClickPoint;
            anchor.hasExplicitRect = false;
            if (clickInsideWork) {
                anchor.isOverflowInvocation = true;
            }
        }
    }

    m_anchor = anchor;
    m_hasAnchor = true;
    return m_anchor;
}

UINT TrayPlacementController::GetAnchorDpi() const {
    POINT pt{ 0, 0 };
    if (m_hasAnchor) {
        pt.x = m_anchor.hasExplicitRect ? m_anchor.iconRect.CenterX() : m_anchor.clickPoint.x;
        pt.y = m_anchor.hasExplicitRect ? m_anchor.iconRect.CenterY() : m_anchor.clickPoint.y;
    } else {
        GetCursorPos(&pt);
    }
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    return QueryMonitorDpi(hMon);
}

PortPeekCore::PlacementResult TrayPlacementController::Compute(
    float desiredWidthDip,
    float desiredHeightDip,
    UINT dpi,
    bool enablePointer,
    PortPeekCore::AnchorMode mode,
    bool hasRemembered,
    double rememberedNormX,
    double rememberedNormY) const {
    PortPeekCore::PlacementAnchor anchor = m_anchor;
    if (!m_hasAnchor) {
        POINT pt{};
        GetCursorPos(&pt);
        anchor.source = PortPeekCore::AnchorSource::HotkeyCorner;
        anchor.clickPoint = { pt.x, pt.y };
        anchor.hasExplicitRect = false;
    }

    POINT refPt{ anchor.hasExplicitRect ? anchor.iconRect.CenterX() : anchor.clickPoint.x,
                 anchor.hasExplicitRect ? anchor.iconRect.CenterY() : anchor.clickPoint.y };
    HMONITOR hMon = MonitorFromPoint(refPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);

    if (dpi == 0) dpi = QueryMonitorDpi(hMon);
    const float scale = static_cast<float>(dpi) / 96.0f;

    PortPeekCore::PlacementRequest req;
    req.anchor = anchor;
    req.mode = mode;
    req.hasRememberedPosition = hasRemembered;
    req.rememberedNormX = rememberedNormX;
    req.rememberedNormY = rememberedNormY;
    req.monitorRect = ToRectI(mi.rcMonitor);
    req.workAreaRect = ToRectI(mi.rcWork);
    req.widthPx = static_cast<int>(std::lround(desiredWidthDip * scale));
    req.desiredHeightPx = static_cast<int>(std::lround(desiredHeightDip * scale));
    req.minHeightPx = static_cast<int>(std::lround(140.0f * scale));
    const int availH = req.workAreaRect.Height() - static_cast<int>(std::lround(24.0f * scale));
    req.maxHeightCapPx = std::min(availH, static_cast<int>(std::lround(680.0f * scale)));
    req.edgeMarginPx = static_cast<int>(std::lround(12.0f * scale));
    req.anchorGapPx = static_cast<int>(std::lround(10.0f * scale));
    req.pointerHalfWidthPx = static_cast<int>(std::lround(8.0f * scale));
    req.pointerHeightPx = static_cast<int>(std::lround(7.0f * scale));
    req.cornerRadiusPx = static_cast<int>(std::lround(14.0f * scale));
    req.enablePointer = enablePointer;

    return PortPeekCore::ComputeFlyoutPlacement(req);
}

} // namespace PortPeekShell
