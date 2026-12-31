#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "batch4_tests.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "canvas.h"
#include "config.h"
#include "core/canvas_model.h"

namespace {

using namespace PortPeekCore;

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const wchar_t* name) {
    if (cond) ++g_pass;
    else {
        ++g_fail;
        std::wcerr << L"  [FAIL] " << name << std::endl;
    }
}

} // namespace

int RunBatch4Tests() {
    g_pass = 0;
    g_fail = 0;
    std::wcout << L"\n============================================================" << std::endl;
    std::wcout << L" Batch 4 (Phase 7) Mobile Canvas Domain & Contract Tests" << std::endl;
    std::wcout << L"============================================================" << std::endl;

    // 1. Device presets match approved specs exactly
    {
        const auto& presets = GetCanvasDevicePresets();
        Check(presets.size() == 3, L"Exactly 3 approved device presets");
        Check(presets[0].id == CanvasDeviceId::IPhone16 && presets[0].cssWidth == 393 && presets[0].cssHeight == 852 && std::fabs(presets[0].devicePixelRatio - 3.0) < 0.001,
              L"iPhone 16: 393x852 DPR 3.0");
        Check(presets[1].id == CanvasDeviceId::Pixel8 && presets[1].cssWidth == 412 && presets[1].cssHeight == 915 && std::fabs(presets[1].devicePixelRatio - 2.625) < 0.001,
              L"Google Pixel 8: 412x915 DPR 2.625");
        Check(presets[2].id == CanvasDeviceId::IPad && presets[2].cssWidth == 820 && presets[2].cssHeight == 1180 && std::fabs(presets[2].devicePixelRatio - 2.0) < 0.001,
              L"iPad: 820x1180 DPR 2.0");
    }

    // 2. Orientation & scale invariance (scale changes outer window, NEVER CSS viewport!)
    {
        CanvasLayoutInput in;
        in.device = CanvasDeviceId::IPhone16;
        in.landscape = false;
        in.workAreaRightPx = 1920.0f;
        in.workAreaBottomPx = 1032.0f;
        for (int s = 0; s < 4; ++s) {
            in.scaleMode = static_cast<CanvasScaleMode>(s);
            const auto r = ComputeCanvasLayout(in);
            Check(r.cssViewportWidth == 393 && r.cssViewportHeight == 852, L"CSS viewport invariant across scale modes (portrait)");
            Check(r.orientationAngle == 0, L"Portrait orientation angle = 0");
            Check(std::fabs(r.devicePixelRatio - 3.0) < 0.001, L"DPR invariant across scale modes");
        }
        in.landscape = true;
        const auto land = ComputeCanvasLayout(in);
        Check(land.cssViewportWidth == 852 && land.cssViewportHeight == 393, L"Landscape swaps CSS viewport");
        Check(land.orientationAngle == 90, L"Landscape orientation angle = 90");
    }

    // 3. Fit-to-screen stays inside monitor bounds across 1080p, 768p laptop, negative coords, and 100-200% DPI
    {
        const float dpis[] = { 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
        for (float dpi : dpis) {
            CanvasLayoutInput in;
            in.device = CanvasDeviceId::IPad;
            in.scaleMode = CanvasScaleMode::Fit;
            in.dpiScale = dpi;
            in.workAreaLeftPx = -1920.0f;
            in.workAreaTopPx = 0.0f;
            in.workAreaRightPx = 0.0f;
            in.workAreaBottomPx = 1040.0f;
            const auto r = ComputeCanvasLayout(in);
            Check(r.windowLeftPx >= -1920 && r.windowLeftPx + r.windowWidthPx <= 0, L"Fit stays within negative monitor X");
            Check(r.windowTopPx >= 0 && r.windowTopPx + r.windowHeightPx <= 1040, L"Fit stays within monitor Y");
            Check(r.effectivePreviewScale >= 0.25f && r.effectivePreviewScale <= 1.0f, L"Fit scale bounded");
            Check(r.cssViewportWidth == 820 && r.cssViewportHeight == 1180, L"Fit preserves iPad CSS viewport");
        }
        // Small 1366x720 laptop work area
        CanvasLayoutInput laptop;
        laptop.device = CanvasDeviceId::IPad;
        laptop.scaleMode = CanvasScaleMode::Fit;
        laptop.workAreaRightPx = 1366.0f;
        laptop.workAreaBottomPx = 720.0f;
        const auto sr = ComputeCanvasLayout(laptop);
        Check(sr.windowHeightPx <= 720 && sr.effectivePreviewScale < 0.65f, L"Small laptop shrinks Fit scale cleanly");
    }

    // 4. Coordinate mapping maps all 4 corners accurately across scales & DPI
    {
        CanvasLayoutInput in;
        in.device = CanvasDeviceId::Pixel8;
        in.scaleMode = CanvasScaleMode::Scale50;
        in.dpiScale = 1.5f;
        const auto layout = ComputeCanvasLayout(in);
        const auto tl = MapPreviewPointToCss(0.0f, 0.0f, layout, 1.5f);
        const auto br = MapPreviewPointToCss(layout.contentRectDip.Width(), layout.contentRectDip.Height(), layout, 1.5f);
        Check(std::fabs(tl.x - 0.0f) < 1.0f && std::fabs(tl.y - 0.0f) < 1.0f, L"Corner map top-left = (0,0)");
        Check(std::fabs(br.x - 412.0f) < 2.0f && std::fabs(br.y - 915.0f) < 2.0f, L"Corner map bottom-right = (412,915)");
    }

    // 5. Integrated toolbar overflow behavior
    {
        const auto wide = BuildCanvasToolbarLayout(420.0f, 40.0f);
        bool hasRotateWide = false, hasOverflowWide = false;
        for (const auto& it : wide) {
            if (it.id == CanvasToolbarButtonId::Rotate && it.visible) hasRotateWide = true;
            if (it.id == CanvasToolbarButtonId::Overflow && it.visible) hasOverflowWide = true;
        }
        Check(hasRotateWide && !hasOverflowWide, L"Wide toolbar shows all controls inline");

        const auto narrow = BuildCanvasToolbarLayout(260.0f, 40.0f);
        bool hasOverflowNarrow = false, closeVisible = false;
        for (const auto& it : narrow) {
            if (it.id == CanvasToolbarButtonId::Overflow && it.visible) hasOverflowNarrow = true;
            if (it.id == CanvasToolbarButtonId::Close && it.visible) closeVisible = true;
        }
        Check(hasOverflowNarrow && closeVisible, L"Narrow toolbar uses overflow menu and keeps Close visible");
    }

    // 6. URL & service eligibility policy
    {
        Check(IsCanvasAllowedUrl(L"http://localhost:5173"), L"Allows localhost HTTP");
        Check(IsCanvasAllowedUrl(L"https://127.0.0.1:8443/app"), L"Allows localhost HTTPS");
        Check(!IsCanvasAllowedUrl(L"file:///C:/Windows/win.ini"), L"Blocks file://");
        Check(!IsCanvasAllowedUrl(L"javascript:alert(1)"), L"Blocks javascript:");
        Check(!IsCanvasAllowedUrl(L"ms-settings:display"), L"Blocks external protocol");
        Check(!IsCanvasAllowedUrl(L""), L"Blocks empty URL");

        ObservedService udp;
        udp.endpoint.transport = TransportProtocol::Udp;
        udp.classification.webCapable = true;
        Check(!IsServiceEligibleForCanvas(udp), L"Rejects UDP endpoints");

        ObservedService db;
        db.endpoint.transport = TransportProtocol::Tcp;
        db.classification.primary = ServiceCategory::Database;
        db.classification.webCapable = true;
        Check(!IsServiceEligibleForCanvas(db), L"Rejects database services");

        ObservedService web;
        web.endpoint.transport = TransportProtocol::Tcp;
        web.classification.primary = ServiceCategory::WebDevServer;
        web.classification.webCapable = true;
        Check(IsServiceEligibleForCanvas(web), L"Accepts TCP web dev server");
    }

    // 7. CDP JSON payloads
    {
        CanvasLayoutInput in;
        in.device = CanvasDeviceId::IPhone16;
        in.scaleMode = CanvasScaleMode::Scale75;
        const auto layout = ComputeCanvasLayout(in);
        const std::string metrics = BuildCdpDeviceMetricsJson(layout);
        Check(metrics.find("\"width\":393") != std::string::npos && metrics.find("\"height\":852") != std::string::npos, L"CDP metrics carries exact CSS viewport");
        Check(metrics.find("\"scale\":0.75") != std::string::npos, L"CDP metrics carries preview display scale");
        Check(metrics.find("\"dontSetVisibleSize\":true") != std::string::npos, L"CDP metrics keeps visible size separate");
        Check(metrics.find("\"mobile\":true") != std::string::npos, L"CDP metrics enables mobile mode");
        const std::string touch = BuildCdpTouchEmulationJson(true, 5);
        Check(touch.find("\"enabled\":true") != std::string::npos && touch.find("\"maxTouchPoints\":5") != std::string::npos, L"CDP touch payload valid");
        const std::string cap = BuildCdpCaptureScreenshotJson();
        Check(cap.find("\"fromSurface\":true") != std::string::npos && cap.find("\"captureBeyondViewport\":false") != std::string::npos, L"CDP screenshot captures viewport only");
    }

    // 8. Base64, JSON field extractor, PNG IHDR dimension parser
    {
        std::string extracted;
        Check(ExtractJsonStringField("{\"data\":\"aGVsbG8=\"}", "data", extracted) && extracted == "aGVsbG8=", L"Extracts JSON data field");
        std::vector<uint8_t> decoded;
        Check(DecodeBase64(extracted, decoded) && std::string(decoded.begin(), decoded.end()) == "hello", L"Decodes Base64 accurately");
        Check(!DecodeBase64("!!!invalid!!!", decoded), L"Rejects invalid Base64");

        // Minimal synthetic 24-byte PNG signature + IHDR (393x852)
        std::vector<uint8_t> png = {
            137,80,78,71,13,10,26,10,
            0,0,0,13, 'I','H','D','R',
            0,0,1,137,  // 393
            0,0,3,84    // 852
        };
        uint32_t pw = 0, ph = 0;
        Check(ReadPngDimensions(png, pw, ph) && pw == 393 && ph == 852, L"PNG IHDR parses 393x852");
        Check(!ReadPngDimensions({ 1,2,3 }, pw, ph), L"Rejects truncated PNG");
    }

    // 9. Preferences sanitization & scoped registry persistence
    {
        const auto sane = SanitizeCanvasPreferences(99, true, -5, false);
        Check(sane.device == CanvasDeviceId::IPhone16 && sane.scaleMode == CanvasScaleMode::Fit && sane.landscape && !sane.topmost,
              L"Out-of-range preferences sanitize safely");

        const std::wstring cfgKey = L"Software\\PortPeek_Batch4_TestConfig";
        const std::wstring runKey = L"Software\\PortPeek_Batch4_TestRun";
        ConfigManager::SetRegistryKeysForTesting(cfgKey, runKey);
        Check(ConfigManager::SetCanvasDevice(2) && ConfigManager::GetCanvasDevice() == 2, L"CanvasDevice round-trips");
        Check(ConfigManager::SetCanvasLandscape(true) && ConfigManager::GetCanvasLandscape() == true, L"CanvasLandscape round-trips");
        Check(ConfigManager::SetCanvasScaleMode(1) && ConfigManager::GetCanvasScaleMode() == 1, L"CanvasScaleMode round-trips");
        Check(ConfigManager::SetCanvasTopmost(false) && ConfigManager::GetCanvasTopmost() == false, L"CanvasTopmost round-trips");
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, cfgKey.c_str());
        RegDeleteTreeW(HKEY_CURRENT_USER, runKey.c_str());
    }

    // 10. Canvas manager lifecycle: empty state, missing runtime, service picker, screenshot fail-closed
    {
        auto& mgr = MobileCanvas::MobileCanvasManager::Instance();
        mgr.CloseCanvas();
        Check(!mgr.IsOpen() && !mgr.IsWebView2Initialized(), L"Canvas is lazy / not initialized before open");

        mgr.SetSimulateMissingRuntimeForTest(true);
        Check(!mgr.IsWebView2Available(), L"Missing runtime detection returns false cleanly");
        mgr.ShowRuntimeMissingState();
        Check(mgr.IsOpen() && mgr.GetStateKind() == CanvasStateKind::RuntimeMissing, L"Missing runtime displays native error state");
        mgr.SetSimulateMissingRuntimeForTest(false);

        mgr.ShowEmptyState();
        Check(mgr.GetStateKind() == CanvasStateKind::EmptyNoServices, L"Zero eligible services displays empty state");

        std::vector<CanvasServiceCandidate> multi = {
            { L"k1", L"App One", L"http://localhost:3000", L"Vite", 3000, true, true, true },
            { L"k2", L"API Two", L"http://localhost:8000", L"FastAPI", 8000, false, true, true }
        };
        mgr.OpenWithServices(multi);
        Check(mgr.GetStateKind() == CanvasStateKind::ServicePicker, L"Multiple services opens picker");

        bool gotShotFail = false;
        mgr.CaptureViewportScreenshotAsync([&](const MobileCanvas::CanvasScreenshotResult& r) {
            gotShotFail = (!r.succeeded && !r.clipboardWritten);
        });
        Check(gotShotFail, L"Screenshot fails closed without touching clipboard when preview not ready");

        mgr.CloseCanvas();
        Check(!mgr.IsOpen() && !mgr.IsWebView2Initialized(), L"CloseCanvas releases state cleanly");
    }

    std::wcout << L"  [RESULT] Batch 4 checks: " << g_pass << L" passed, " << g_fail << L" failed." << std::endl;
    return g_fail == 0 ? 0 : 1;
}
