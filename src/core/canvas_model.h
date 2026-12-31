#pragma once

// Pure domain model and geometry math for PortPeek Phase 7 Floating Mobile Canvas.
// Zero Win32, Direct2D, or WebView2 headers — compiles and tests cleanly anywhere.

#include "core/discovery_model.h"
#include "core/endpoint_model.h"

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class CanvasDeviceId {
    IPhone16 = 0,
    Pixel8   = 1,
    IPad     = 2
};

enum class CanvasScaleMode {
    Fit      = 0,
    Scale50  = 1,
    Scale75  = 2,
    Scale100 = 3
};

enum class CanvasStateKind {
    Idle,
    Initializing,
    Loading,
    Ready,
    RuntimeMissing,
    EmptyNoServices,
    ServicePicker,
    ServerError,
    CertError,
    ProcessFailed
};

struct CanvasDeviceSpec {
    CanvasDeviceId id = CanvasDeviceId::IPhone16;
    const wchar_t* displayName = L"iPhone 16";
    const wchar_t* shortName = L"iPhone 16";
    const wchar_t* formFactor = L"Mobile";
    int cssWidth = 393;
    int cssHeight = 852;
    double devicePixelRatio = 3.0;
    bool isMobile = true;
    int maxTouchPoints = 5;
    const char* userAgent = "";
    const char* platform = "";
};

const std::vector<CanvasDeviceSpec>& GetCanvasDevicePresets();
const CanvasDeviceSpec& GetCanvasDevicePreset(CanvasDeviceId id);
const wchar_t* CanvasScaleModeLabel(CanvasScaleMode mode);
float CanvasScaleModeFactor(CanvasScaleMode mode); // returns 0.0f for Fit

struct CanvasRect {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    bool Contains(float x, float y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
};

struct CanvasLayoutInput {
    CanvasDeviceId device = CanvasDeviceId::IPhone16;
    bool landscape = false;
    CanvasScaleMode scaleMode = CanvasScaleMode::Fit;
    float dpiScale = 1.0f;             // Windows monitor DPI / 96.0f
    float workAreaLeftPx = 0.0f;       // Monitor work area in physical px (may be negative)
    float workAreaTopPx = 0.0f;
    float workAreaRightPx = 1920.0f;
    float workAreaBottomPx = 1032.0f;
    bool hasPreferredOrigin = false;
    float preferredLeftPx = 0.0f;
    float preferredTopPx = 0.0f;
    float toolbarHeightDip = 40.0f;
    float bezelSideDip = 6.0f;
    float bezelBottomDip = 6.0f;
    float monitorMarginDip = 20.0f;
};

struct CanvasLayoutResult {
    // Emulated page CSS viewport (invariant under preview display scale!)
    int cssViewportWidth = 393;
    int cssViewportHeight = 852;
    double devicePixelRatio = 3.0;
    bool isMobile = true;
    int orientationAngle = 0; // 0 portrait, 90 landscape

    // Preview display scale (applied via CDP scale parameter; never changes CSS viewport)
    float effectivePreviewScale = 1.0f;

    // Outer host window bounds in physical pixels (strictly inside work area)
    int windowLeftPx = 0;
    int windowTopPx = 0;
    int windowWidthPx = 405;
    int windowHeightPx = 898;

    // Child WebView2 / content viewport rect in host client physical pixels
    int contentLeftPx = 6;
    int contentTopPx = 40;
    int contentWidthPx = 393;
    int contentHeightPx = 852;

    // Logical DIP rects inside host window
    float windowWidthDip = 405.0f;
    float windowHeightDip = 898.0f;
    CanvasRect toolbarRectDip;
    CanvasRect contentRectDip;
};

CanvasLayoutResult ComputeCanvasLayout(const CanvasLayoutInput& input);

// Maps a point inside the scaled preview viewport (client DIPs relative to content top-left)
// back to emulated CSS viewport coordinates.
struct CanvasPointF {
    float x = 0.0f;
    float y = 0.0f;
};
CanvasPointF MapPreviewPointToCss(float localX, float localY, const CanvasLayoutResult& layout, float dpiScale);

// Integrated toolbar hit-test layout in logical DIPs.
enum class CanvasToolbarButtonId {
    None,
    DeviceDropdown,
    ScaleDropdown,
    Rotate,
    Refresh,
    Screenshot,
    PinTopmost,
    Overflow,
    Close
};

struct CanvasToolbarItem {
    CanvasToolbarButtonId id = CanvasToolbarButtonId::None;
    CanvasRect rect;
    bool visible = true;
    bool inOverflow = false;
    const wchar_t* tooltip = L"";
    const wchar_t* accessibleName = L"";
};

std::vector<CanvasToolbarItem> BuildCanvasToolbarLayout(float windowWidthDip, float toolbarHeightDip);

// Service eligibility and validation for Mobile Canvas launch.
struct CanvasServiceCandidate {
    std::wstring serviceKey;
    std::wstring displayName;
    std::wstring url;
    std::wstring secondaryText;
    uint16_t port = 0;
    bool isVerifiedHttp = false;
    bool isDevServer = false;
    bool isWebEligible = false;
};

bool IsCanvasAllowedUrl(const std::wstring& url);
bool IsServiceEligibleForCanvas(const ObservedService& obs);
std::vector<CanvasServiceCandidate> FilterCanvasCandidates(const std::vector<CanvasServiceCandidate>& all);

// Safe Canvas preferences (persisted in HKCU\Software\PortPeek).
struct CanvasPreferences {
    CanvasDeviceId device = CanvasDeviceId::IPhone16;
    bool landscape = false;
    CanvasScaleMode scaleMode = CanvasScaleMode::Fit;
    bool topmost = true;
};

CanvasPreferences SanitizeCanvasPreferences(int deviceRaw, bool landscape, int scaleRaw, bool topmost);

// CDP parameter builders (pure JSON strings; zero external JSON dependency).
std::string BuildCdpDeviceMetricsJson(const CanvasLayoutResult& layout);
std::string BuildCdpTouchEmulationJson(bool enabled, int maxTouchPoints);
std::string BuildCdpUserAgentOverrideJson(const CanvasDeviceSpec& spec);
std::string BuildCdpCaptureScreenshotJson();

// Minimal strict Base64 decoder for CDP Page.captureScreenshot PNG payload.
bool DecodeBase64(const std::string& input, std::vector<std::uint8_t>& outBytes);

// Extracts the string value of a top-level JSON field (e.g. "data" from {"data":"..."}).
bool ExtractJsonStringField(const std::string& json, const std::string& fieldName, std::string& outValue);

// Minimal PNG IHDR dimension parser to verify screenshot dimensions honestly.
bool ReadPngDimensions(const std::vector<std::uint8_t>& pngBytes, std::uint32_t& outWidth, std::uint32_t& outHeight);

// Official Microsoft Evergreen WebView2 Runtime download URL (opened only on explicit user click).
constexpr const wchar_t* kWebView2DownloadUrl =
    L"https://developer.microsoft.com/en-us/microsoft-edge/webview2/#download-section";

} // namespace PortPeekCore
