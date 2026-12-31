#include "core/canvas_model.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <sstream>

namespace PortPeekCore {

namespace {

const std::vector<CanvasDeviceSpec> kPresets = {
    {
        CanvasDeviceId::IPhone16,
        L"iPhone 16",
        L"iPhone 16",
        L"Mobile",
        393,
        852,
        3.0,
        true,
        5,
        "Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Mobile/15E148 Safari/604.1",
        "iPhone"
    },
    {
        CanvasDeviceId::Pixel8,
        L"Google Pixel 8",
        L"Pixel 8",
        L"Mobile",
        412,
        915,
        2.625,
        true,
        5,
        "Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36",
        "Linux armv8l"
    },
    {
        CanvasDeviceId::IPad,
        L"iPad",
        L"iPad",
        L"Tablet",
        820,
        1180,
        2.0,
        true,
        5,
        "Mozilla/5.0 (iPad; CPU OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Mobile/15E148 Safari/604.1",
        "iPad"
    }
};

std::string EscapeJsonString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\' || c == '"') { out.push_back('\\'); out.push_back(c); }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out;
}

std::string FormatDoubleCompact(double v) {
    std::ostringstream oss;
    oss.precision(4);
    oss << std::fixed << v;
    std::string s = oss.str();
    while (s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
        const bool stop = (s.back() == '.');
        s.pop_back();
        if (stop) break;
    }
    return s.empty() ? "0" : s;
}

} // namespace

const std::vector<CanvasDeviceSpec>& GetCanvasDevicePresets() {
    return kPresets;
}

const CanvasDeviceSpec& GetCanvasDevicePreset(CanvasDeviceId id) {
    const int idx = static_cast<int>(id);
    if (idx >= 0 && static_cast<size_t>(idx) < kPresets.size()) {
        return kPresets[static_cast<size_t>(idx)];
    }
    return kPresets[0];
}

const wchar_t* CanvasScaleModeLabel(CanvasScaleMode mode) {
    switch (mode) {
    case CanvasScaleMode::Scale50:  return L"50%";
    case CanvasScaleMode::Scale75:  return L"75%";
    case CanvasScaleMode::Scale100: return L"100%";
    case CanvasScaleMode::Fit:
    default:                        return L"Fit";
    }
}

float CanvasScaleModeFactor(CanvasScaleMode mode) {
    switch (mode) {
    case CanvasScaleMode::Scale50:  return 0.50f;
    case CanvasScaleMode::Scale75:  return 0.75f;
    case CanvasScaleMode::Scale100: return 1.00f;
    case CanvasScaleMode::Fit:
    default:                        return 0.0f;
    }
}

CanvasLayoutResult ComputeCanvasLayout(const CanvasLayoutInput& input) {
    CanvasLayoutResult out;
    const auto& preset = GetCanvasDevicePreset(input.device);
    const float dpi = (input.dpiScale >= 0.5f && input.dpiScale <= 4.0f) ? input.dpiScale : 1.0f;

    out.cssViewportWidth = input.landscape ? preset.cssHeight : preset.cssWidth;
    out.cssViewportHeight = input.landscape ? preset.cssWidth : preset.cssHeight;
    out.devicePixelRatio = preset.devicePixelRatio;
    out.isMobile = preset.isMobile;
    out.orientationAngle = input.landscape ? 90 : 0;

    const float workW = std::max(320.0f, input.workAreaRightPx - input.workAreaLeftPx);
    const float workH = std::max(280.0f, input.workAreaBottomPx - input.workAreaTopPx);
    const float chromeWDip = input.bezelSideDip * 2.0f;
    const float chromeHDip = input.toolbarHeightDip + input.bezelBottomDip;
    const float marginPx = input.monitorMarginDip * dpi;

    const float availContentWDip = std::max(120.0f, (workW - marginPx * 2.0f) / dpi - chromeWDip);
    const float availContentHDip = std::max(120.0f, (workH - marginPx * 2.0f) / dpi - chromeHDip);

    float fitScale = std::min(availContentWDip / static_cast<float>(out.cssViewportWidth),
                              availContentHDip / static_cast<float>(out.cssViewportHeight));
    fitScale = std::max(0.25f, std::min(1.0f, fitScale));

    float reqScale = CanvasScaleModeFactor(input.scaleMode);
    if (reqScale <= 0.0f) {
        out.effectivePreviewScale = fitScale;
    } else {
        // Explicit fixed scale stays honest unless it would exceed the monitor work area completely.
        out.effectivePreviewScale = std::max(0.25f, std::min(1.0f, reqScale));
    }

    const float contentWDip = std::max(160.0f, std::round(static_cast<float>(out.cssViewportWidth) * out.effectivePreviewScale));
    const float contentHDip = std::max(140.0f, std::round(static_cast<float>(out.cssViewportHeight) * out.effectivePreviewScale));

    out.windowWidthDip = contentWDip + chromeWDip;
    out.windowHeightDip = contentHDip + chromeHDip;

    out.windowWidthPx = static_cast<int>(std::lround(out.windowWidthDip * dpi));
    out.windowHeightPx = static_cast<int>(std::lround(out.windowHeightDip * dpi));

    // Keep outer host window strictly within monitor work area bounds (supports negative coords).
    const int minLeft = static_cast<int>(std::lround(input.workAreaLeftPx + marginPx * 0.5f));
    const int minTop = static_cast<int>(std::lround(input.workAreaTopPx + marginPx * 0.5f));
    const int maxLeft = std::max(minLeft, static_cast<int>(std::lround(input.workAreaRightPx - out.windowWidthPx - marginPx * 0.5f)));
    const int maxTop = std::max(minTop, static_cast<int>(std::lround(input.workAreaBottomPx - out.windowHeightPx - marginPx * 0.5f)));

    int wantLeft = maxLeft;
    int wantTop = maxTop;
    if (input.hasPreferredOrigin) {
        wantLeft = static_cast<int>(std::lround(input.preferredLeftPx));
        wantTop = static_cast<int>(std::lround(input.preferredTopPx));
    } else {
        wantLeft = static_cast<int>(std::lround(input.workAreaRightPx - out.windowWidthPx - marginPx));
        wantTop = static_cast<int>(std::lround(input.workAreaBottomPx - out.windowHeightPx - marginPx));
    }
    out.windowLeftPx = std::max(minLeft, std::min(maxLeft, wantLeft));
    out.windowTopPx = std::max(minTop, std::min(maxTop, wantTop));

    out.toolbarRectDip = { 0.0f, 0.0f, out.windowWidthDip, input.toolbarHeightDip };
    out.contentRectDip = {
        input.bezelSideDip,
        input.toolbarHeightDip,
        input.bezelSideDip + contentWDip,
        input.toolbarHeightDip + contentHDip
    };

    out.contentLeftPx = static_cast<int>(std::lround(out.contentRectDip.left * dpi));
    out.contentTopPx = static_cast<int>(std::lround(out.contentRectDip.top * dpi));
    out.contentWidthPx = std::max(1, static_cast<int>(std::lround(contentWDip * dpi)));
    out.contentHeightPx = std::max(1, static_cast<int>(std::lround(contentHDip * dpi)));
    return out;
}

CanvasPointF MapPreviewPointToCss(float localX, float localY, const CanvasLayoutResult& layout, float dpiScale) {
    const float dpi = (dpiScale >= 0.5f && dpiScale <= 4.0f) ? dpiScale : 1.0f;
    const float contentWPx = std::max(1.0f, static_cast<float>(layout.contentWidthPx));
    const float contentHPx = std::max(1.0f, static_cast<float>(layout.contentHeightPx));
    const float normX = std::max(0.0f, std::min(1.0f, (localX * dpi) / contentWPx));
    const float normY = std::max(0.0f, std::min(1.0f, (localY * dpi) / contentHPx));
    return {
        normX * static_cast<float>(layout.cssViewportWidth),
        normY * static_cast<float>(layout.cssViewportHeight)
    };
}

std::vector<CanvasToolbarItem> BuildCanvasToolbarLayout(float windowWidthDip, float toolbarHeightDip) {
    std::vector<CanvasToolbarItem> items;
    const float pad = 6.0f;
    const float btnSz = 26.0f;
    const float gap = 2.0f;
    const float top = (toolbarHeightDip - btnSz) * 0.5f;
    const float bottom = top + btnSz;

    // Close button is always pinned on far right.
    float rx = windowWidthDip - pad;
    auto pushRight = [&](CanvasToolbarButtonId id, const wchar_t* tip, const wchar_t* a11y, bool forceVisible, bool overflow) {
        CanvasToolbarItem it;
        it.id = id;
        it.tooltip = tip;
        it.accessibleName = a11y;
        it.inOverflow = overflow;
        it.visible = forceVisible && !overflow;
        if (it.visible) {
            it.rect = { rx - btnSz, top, rx, bottom };
            rx -= (btnSz + gap);
        }
        items.push_back(it);
    };

    const bool tight = windowWidthDip < 330.0f;
    const bool veryTight = windowWidthDip < 270.0f;

    pushRight(CanvasToolbarButtonId::Close, L"Close Mobile Canvas (Esc)", L"Close", true, false);
    if (tight) {
        pushRight(CanvasToolbarButtonId::Overflow, L"More controls", L"More controls", true, false);
        pushRight(CanvasToolbarButtonId::PinTopmost, L"Always on top", L"Always on top", false, true);
        pushRight(CanvasToolbarButtonId::Screenshot, L"Copy viewport screenshot", L"Copy screenshot", false, true);
        pushRight(CanvasToolbarButtonId::Refresh, L"Refresh preview (F5)", L"Refresh", !veryTight, veryTight);
        pushRight(CanvasToolbarButtonId::Rotate, L"Rotate orientation", L"Rotate", !veryTight, veryTight);
    } else {
        pushRight(CanvasToolbarButtonId::PinTopmost, L"Always on top", L"Always on top", true, false);
        pushRight(CanvasToolbarButtonId::Screenshot, L"Copy viewport screenshot", L"Copy screenshot", true, false);
        pushRight(CanvasToolbarButtonId::Refresh, L"Refresh preview (F5)", L"Refresh", true, false);
        pushRight(CanvasToolbarButtonId::Rotate, L"Rotate orientation", L"Rotate", true, false);
    }

    // Left side: Device dropdown + Scale dropdown.
    float lx = pad;
    const float availLeft = std::max(60.0f, rx - lx - 4.0f);
    const float scaleW = tight ? 48.0f : 56.0f;
    const float devW = std::max(72.0f, std::min(116.0f, availLeft - scaleW - 4.0f));

    CanvasToolbarItem dev;
    dev.id = CanvasToolbarButtonId::DeviceDropdown;
    dev.rect = { lx, top, lx + devW, bottom };
    dev.visible = true;
    dev.tooltip = L"Choose device preset";
    dev.accessibleName = L"Device preset";
    items.push_back(dev);
    lx += devW + 4.0f;

    CanvasToolbarItem scale;
    scale.id = CanvasToolbarButtonId::ScaleDropdown;
    scale.rect = { lx, top, std::min(rx - 4.0f, lx + scaleW), bottom };
    scale.visible = (scale.rect.Width() >= 38.0f);
    scale.inOverflow = !scale.visible;
    scale.tooltip = L"Choose preview display scale";
    scale.accessibleName = L"Preview scale";
    items.push_back(scale);

    return items;
}

bool IsCanvasAllowedUrl(const std::wstring& url) {
    if (url.empty() || url.size() > 2048) return false;
    const std::wstring lower = ToLowerCopy(url);
    if (lower == L"about:blank") return true;
    const bool isHttp = lower.rfind(L"http://", 0) == 0;
    const bool isHttps = lower.rfind(L"https://", 0) == 0;
    if (!isHttp && !isHttps) return false;
    const size_t hostStart = isHttps ? 8 : 7;
    if (hostStart >= url.size()) return false;
    for (wchar_t c : url) {
        if (c < 0x20 || c == 0x7F) return false;
    }
    return true;
}

bool IsServiceEligibleForCanvas(const ObservedService& obs) {
    if (obs.endpoint.transport != TransportProtocol::Tcp) return false;
    if (obs.classification.primary == ServiceCategory::Database ||
        obs.classification.primary == ServiceCategory::CacheOrMessageBroker ||
        obs.classification.primary == ServiceCategory::WindowsSystemService) {
        return false;
    }
    return obs.classification.webCapable;
}

std::vector<CanvasServiceCandidate> FilterCanvasCandidates(const std::vector<CanvasServiceCandidate>& all) {
    std::vector<CanvasServiceCandidate> out;
    for (const auto& c : all) {
        if (!c.isWebEligible) continue;
        if (!IsCanvasAllowedUrl(c.url)) continue;
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const CanvasServiceCandidate& a, const CanvasServiceCandidate& b) {
        if (a.isDevServer != b.isDevServer) return a.isDevServer > b.isDevServer;
        if (a.isVerifiedHttp != b.isVerifiedHttp) return a.isVerifiedHttp > b.isVerifiedHttp;
        return a.port < b.port;
    });
    return out;
}

CanvasPreferences SanitizeCanvasPreferences(int deviceRaw, bool landscape, int scaleRaw, bool topmost) {
    CanvasPreferences p;
    p.device = (deviceRaw >= 0 && deviceRaw <= 2) ? static_cast<CanvasDeviceId>(deviceRaw) : CanvasDeviceId::IPhone16;
    p.landscape = landscape;
    p.scaleMode = (scaleRaw >= 0 && scaleRaw <= 3) ? static_cast<CanvasScaleMode>(scaleRaw) : CanvasScaleMode::Fit;
    p.topmost = topmost;
    return p;
}

std::string BuildCdpDeviceMetricsJson(const CanvasLayoutResult& layout) {
    const char* orientType = (layout.orientationAngle == 90) ? "landscapePrimary" : "portraitPrimary";
    std::ostringstream oss;
    oss << "{"
        << "\"width\":" << layout.cssViewportWidth << ","
        << "\"height\":" << layout.cssViewportHeight << ","
        << "\"deviceScaleFactor\":" << FormatDoubleCompact(layout.devicePixelRatio) << ","
        << "\"mobile\":" << (layout.isMobile ? "true" : "false") << ","
        << "\"scale\":" << FormatDoubleCompact(layout.effectivePreviewScale) << ","
        << "\"screenWidth\":" << layout.cssViewportWidth << ","
        << "\"screenHeight\":" << layout.cssViewportHeight << ","
        << "\"positionX\":0,"
        << "\"positionY\":0,"
        << "\"dontSetVisibleSize\":true,"
        << "\"screenOrientation\":{\"type\":\"" << orientType << "\",\"angle\":" << layout.orientationAngle << "}"
        << "}";
    return oss.str();
}

std::string BuildCdpTouchEmulationJson(bool enabled, int maxTouchPoints) {
    std::ostringstream oss;
    oss << "{\"enabled\":" << (enabled ? "true" : "false")
        << ",\"maxTouchPoints\":" << std::max(1, std::min(10, maxTouchPoints)) << "}";
    return oss.str();
}

std::string BuildCdpUserAgentOverrideJson(const CanvasDeviceSpec& spec) {
    std::ostringstream oss;
    oss << "{\"userAgent\":\"" << EscapeJsonString(spec.userAgent) << "\""
        << ",\"platform\":\"" << EscapeJsonString(spec.platform) << "\"}";
    return oss.str();
}

std::string BuildCdpCaptureScreenshotJson() {
    return "{\"format\":\"png\",\"fromSurface\":true,\"captureBeyondViewport\":false}";
}

bool DecodeBase64(const std::string& input, std::vector<std::uint8_t>& outBytes) {
    outBytes.clear();
    static const int8_t kTable[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-2,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };

    outBytes.reserve((input.size() * 3) / 4);
    int val = 0;
    int valb = -8;
    bool seenPad = false;
    for (unsigned char c : input) {
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        int d = kTable[c];
        if (d == -1) return false;
        if (d == -2) { seenPad = true; continue; }
        if (seenPad) return false;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            outBytes.push_back(static_cast<std::uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return true;
}

bool ExtractJsonStringField(const std::string& json, const std::string& fieldName, std::string& outValue) {
    outValue.clear();
    const std::string needle = "\"" + fieldName + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    if (pos >= json.size() || json[pos] != ':') return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;

    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') return true;
        if (c == '\\') {
            if (pos >= json.size()) return false;
            char esc = json[pos++];
            switch (esc) {
            case '"':  outValue.push_back('"'); break;
            case '\\': outValue.push_back('\\'); break;
            case '/':  outValue.push_back('/'); break;
            case 'b':  outValue.push_back('\b'); break;
            case 'f':  outValue.push_back('\f'); break;
            case 'n':  outValue.push_back('\n'); break;
            case 'r':  outValue.push_back('\r'); break;
            case 't':  outValue.push_back('\t'); break;
            default:   outValue.push_back(esc); break;
            }
        } else {
            outValue.push_back(c);
        }
    }
    return false;
}

bool ReadPngDimensions(const std::vector<std::uint8_t>& pngBytes, std::uint32_t& outWidth, std::uint32_t& outHeight) {
    outWidth = 0;
    outHeight = 0;
    // PNG signature (8 bytes) + IHDR length (4) + "IHDR" (4) + width (4) + height (4) = 24 bytes
    if (pngBytes.size() < 24) return false;
    static const std::uint8_t kSig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (!std::equal(kSig, kSig + 8, pngBytes.begin())) return false;
    if (pngBytes[12] != 'I' || pngBytes[13] != 'H' || pngBytes[14] != 'D' || pngBytes[15] != 'R') return false;
    outWidth = (static_cast<std::uint32_t>(pngBytes[16]) << 24) |
               (static_cast<std::uint32_t>(pngBytes[17]) << 16) |
               (static_cast<std::uint32_t>(pngBytes[18]) << 8) |
                static_cast<std::uint32_t>(pngBytes[19]);
    outHeight = (static_cast<std::uint32_t>(pngBytes[20]) << 24) |
                (static_cast<std::uint32_t>(pngBytes[21]) << 16) |
                (static_cast<std::uint32_t>(pngBytes[22]) << 8) |
                 static_cast<std::uint32_t>(pngBytes[23]);
    return outWidth > 0 && outHeight > 0;
}

} // namespace PortPeekCore
