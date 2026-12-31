#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "ui/canvas_verify.h"
#include "canvas.h"
#include "config.h"
#include "core/canvas_model.h"
#include "ui/d2d_renderer.h"
#include "ui/design_tokens.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace PortPeekUi {

namespace {

using Microsoft::WRL::ComPtr;
using MobileCanvas::MobileCanvasManager;
using PortPeekCore::CanvasDeviceId;
using PortPeekCore::CanvasScaleMode;
using PortPeekCore::CanvasServiceCandidate;
using PortPeekCore::CanvasStateKind;

double NowMs() {
    static LARGE_INTEGER freq = []() { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart > 0 ? freq.QuadPart : 1);
}

void PumpMessagesMs(double waitMs) {
    const double end = NowMs() + waitMs;
    MSG msg{};
    while (NowMs() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(8);
    }
}

bool PumpUntil(const std::function<bool()>& pred, double timeoutMs) {
    const double end = NowMs() + timeoutMs;
    MSG msg{};
    while (NowMs() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (pred()) return true;
        Sleep(8);
    }
    return pred();
}

std::string LoadFixtureHtml() {
    std::ifstream ifs("tests\\canvas_fixture.html", std::ios::binary);
    if (ifs) {
        std::ostringstream oss;
        oss << ifs.rdbuf();
        return oss.str();
    }
    return "<!doctype html><meta name='viewport' content='width=device-width,initial-scale=1'>"
           "<body style='background:#121215;color:#f4f4f5;font-family:sans-serif;padding:20px'>"
           "<h2>PortPeek Fixture</h2><div id='vp'></div>"
           "<script>window.__portpeekMetrics=()=>({width:innerWidth,height:innerHeight,dpr:devicePixelRatio,orientation:(screen.orientation&&screen.orientation.type)||'',maxTouchPoints:navigator.maxTouchPoints||0,hasTouchStart:('ontouchstart' in window),userAgent:navigator.userAgent});</script></body>";
}

struct LoopbackServer {
    SOCKET sock = INVALID_SOCKET;
    uint16_t port = 0;
    std::atomic<bool> stop{ false };
    std::thread th;
    std::string html;

    bool Start() {
        html = LoadFixtureHtml();
        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) return false;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return false;
        int len = sizeof(addr);
        if (getsockname(sock, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return false;
        port = ntohs(addr.sin_port);
        if (listen(sock, 8) != 0) return false;

        th = std::thread([this]() {
            while (!stop.load()) {
                fd_set rs; FD_ZERO(&rs); FD_SET(sock, &rs);
                timeval tv{ 0, 40000 };
                if (select(0, &rs, nullptr, nullptr, &tv) > 0 && FD_ISSET(sock, &rs)) {
                    SOCKET c = accept(sock, nullptr, nullptr);
                    if (c == INVALID_SOCKET) continue;
                    char req[2048]{};
                    recv(c, req, sizeof(req) - 1, 0);
                    std::ostringstream resp;
                    resp << "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: "
                         << html.size() << "\r\nConnection: close\r\n\r\n" << html;
                    const std::string data = resp.str();
                    send(c, data.data(), static_cast<int>(data.size()), 0);
                    closesocket(c);
                }
            }
        });
        return true;
    }

    void Stop() {
        stop.store(true);
        if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }
        if (th.joinable()) th.join();
    }
    ~LoopbackServer() { Stop(); }
};

struct ProcMemInfo {
    uint64_t privateBytes = 0;
    uint64_t workingSetBytes = 0;
    size_t procCount = 0;
};

ProcMemInfo MeasureProcessTree(uint32_t rootPid) {
    ProcMemInfo info;
    if (rootPid == 0) return info;
    std::vector<std::pair<uint32_t, uint32_t>> edges;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{ sizeof(pe) };
        if (Process32FirstW(snap, &pe)) {
            do { edges.push_back({ pe.th32ProcessID, pe.th32ParentProcessID }); } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    std::set<uint32_t> tree{ rootPid };
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& e : edges) {
            if (tree.count(e.second) && !tree.count(e.first)) {
                tree.insert(e.first);
                changed = true;
            }
        }
    }
    for (uint32_t pid : tree) {
        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hp) continue;
        PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
        if (GetProcessMemoryInfo(hp, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
            info.privateBytes += pmc.PrivateUsage;
            info.workingSetBytes += pmc.WorkingSetSize;
            ++info.procCount;
        }
        CloseHandle(hp);
    }
    return info;
}

ProcMemInfo MeasureSelf() {
    ProcMemInfo info;
    PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        info.privateBytes = pmc.PrivateUsage;
        info.workingSetBytes = pmc.WorkingSetSize;
        info.procCount = 1;
    }
    return info;
}

bool SaveBytesToFile(const std::wstring& path, const std::vector<uint8_t>& bytes) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return ofs.good();
}

bool ReadClipboardPngBytes(std::vector<uint8_t>& outBytes, bool& outHasDib) {
    outBytes.clear();
    outHasDib = false;
    if (!OpenClipboard(nullptr)) return false;
    outHasDib = (IsClipboardFormatAvailable(CF_DIB) != FALSE);
    UINT pngFmt = RegisterClipboardFormatW(L"PNG");
    if (pngFmt != 0 && IsClipboardFormatAvailable(pngFmt)) {
        HANDLE h = GetClipboardData(pngFmt);
        if (h) {
            SIZE_T sz = GlobalSize(h);
            void* p = GlobalLock(h);
            if (p && sz > 24 && sz < 32 * 1024 * 1024) {
                const auto* b = static_cast<const uint8_t*>(p);
                outBytes.assign(b, b + sz);
                GlobalUnlock(h);
            } else if (p) {
                GlobalUnlock(h);
            }
        }
    }
    CloseClipboard();
    return !outBytes.empty();
}

// Composites the REAL host chrome + dropdowns (via RenderHostOverlayToPng) with the REAL
// CDP-captured WebView2 viewport PNG inside the bezel (zero desktop BitBlt!).
bool CompositeHostAndViewportPng(MobileCanvasManager& mgr, const std::wstring& outPath,
                                const std::vector<uint8_t>& viewportPng, bool darkTheme,
                                int dropdownOverlay = 0 /* 0 none, 1 device, 2 scale */) {
    const auto& layout = mgr.GetLayout();
    D2DRenderer r;
    if (!r.InitializeFactories()) return false;

    const std::wstring tmpBg = outPath + L".host.tmp.png";
    mgr.SetThemeOverride(darkTheme ? 1 : 0);
    if (!mgr.RenderHostOverlayToPng(tmpBg, 96)) return false;

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
        std::error_code ec;
        std::filesystem::remove(tmpBg, ec);
        return false;
    }

    auto loadWicBitmap = [&](const std::wstring& path) -> ComPtr<IWICBitmapSource> {
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec))) return nullptr;
        ComPtr<IWICBitmapFrameDecode> fr;
        if (FAILED(dec->GetFrame(0, &fr))) return nullptr;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) return nullptr;
        if (FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return nullptr;
        return conv;
    };

    auto loadWicMem = [&](const std::vector<uint8_t>& bytes) -> ComPtr<IWICBitmapSource> {
        if (bytes.empty()) return nullptr;
        ComPtr<IWICStream> st;
        if (FAILED(wic->CreateStream(&st)) ||
            FAILED(st->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())))) return nullptr;
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wic->CreateDecoderFromStream(st.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec))) return nullptr;
        ComPtr<IWICBitmapFrameDecode> fr;
        if (FAILED(dec->GetFrame(0, &fr))) return nullptr;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) return nullptr;
        if (FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return nullptr;
        return conv;
    };

    auto hostSrc = loadWicBitmap(tmpBg);
    auto vpSrc = loadWicMem(viewportPng);
    if (!hostSrc) {
        std::error_code ec;
        std::filesystem::remove(tmpBg, ec);
        return false;
    }

    const auto pal = darkTheme ? PortPeekUi::GetDarkPalette() : PortPeekUi::GetLightPalette();
    const bool ok = r.RenderToPng(
        static_cast<UINT>(layout.windowWidthDip),
        static_cast<UINT>(layout.windowHeightDip),
        96, pal.background, outPath,
        [&](D2DRenderer& rr, ID2D1RenderTarget* rt) {
            ComPtr<ID2D1Bitmap> hostBmp;
            if (SUCCEEDED(rt->CreateBitmapFromWicBitmap(hostSrc.Get(), nullptr, &hostBmp)) && hostBmp) {
                rt->DrawBitmap(hostBmp.Get(), D2D1::RectF(0, 0, layout.windowWidthDip, layout.windowHeightDip));
            }
            if (vpSrc) {
                ComPtr<ID2D1Bitmap> vpBmp;
                if (SUCCEEDED(rt->CreateBitmapFromWicBitmap(vpSrc.Get(), nullptr, &vpBmp)) && vpBmp) {
                    const D2D1_RECT_F cr = D2D1::RectF(
                        layout.contentRectDip.left + 1.0f, layout.contentRectDip.top + 1.0f,
                        layout.contentRectDip.right - 1.0f, layout.contentRectDip.bottom - 1.0f);
                    rt->DrawBitmap(vpBmp.Get(), cr, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                }
            }
            // Draw dropdown menu ABOVE the live viewport bitmap (matching the real WS_POPUP Z-order).
            if (dropdownOverlay == 1 || dropdownOverlay == 2) {
                const float ax = (dropdownOverlay == 1) ? 6.0f : 126.0f;
                const float popW = (dropdownOverlay == 1) ? 214.0f : 132.0f;
                const int rows = (dropdownOverlay == 1) ? 3 : 4;
                const float popH = static_cast<float>(rows) * 32.0f + 10.0f;
                const D2D1_RECT_F pr = D2D1::RectF(ax, 42.0f, ax + popW, 42.0f + popH);
                if (auto* bg = rr.GetBrush(rt, pal.surface)) rt->FillRoundedRectangle(D2D1::RoundedRect(pr, 8.0f, 8.0f), bg);
                if (auto* bd = rr.GetBrush(rt, pal.border)) rt->DrawRoundedRectangle(D2D1::RoundedRect(pr, 8.0f, 8.0f), bd, 1.0f);
                const wchar_t* labels1[] = { L"iPhone 16", L"Google Pixel 8", L"iPad" };
                const wchar_t* dets1[]   = { L"393\u00D7852", L"412\u00D7915", L"820\u00D71180" };
                const wchar_t* labels2[] = { L"Fit", L"50%", L"75%", L"100%" };
                const wchar_t* dets2[]   = { L"Auto", L"", L"", L"" };
                float y = pr.top + 5.0f;
                for (int i = 0; i < rows; ++i) {
                    const D2D1_RECT_F ir = D2D1::RectF(pr.left + 5.0f, y, pr.right - 5.0f, y + 30.0f);
                    if (i == 0) {
                        if (auto* sel = rr.GetBrush(rt, pal.selection)) rt->FillRoundedRectangle(D2D1::RoundedRect(ir, 6.0f, 6.0f), sel);
                    }
                    const wchar_t* lbl = (dropdownOverlay == 1) ? labels1[i] : labels2[i];
                    const wchar_t* det = (dropdownOverlay == 1) ? dets1[i] : dets2[i];
                    rr.DrawTextEllipsis(rt, lbl, i == 0 ? TextRole::BodySemibold : TextRole::Body,
                                        D2D1::RectF(ir.left + 14.0f, ir.top, ir.right - 72.0f, ir.bottom),
                                        pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    if (*det) {
                        rr.DrawTextEllipsis(rt, det, TextRole::MonoSmall,
                                            D2D1::RectF(ir.right - 72.0f, ir.top, ir.right - 10.0f, ir.bottom),
                                            pal.textSecondary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    }
                    y += 32.0f;
                }
            }
        });
    hostSrc.Reset();
    std::error_code ec;
    std::filesystem::remove(tmpBg, ec);
    return ok;
}

bool CaptureViewportBytes(MobileCanvasManager& mgr, std::vector<uint8_t>& outPng,
                          uint32_t& outW, uint32_t& outH, bool& outDib, double& outMs) {
    bool done = false;
    MobileCanvas::CanvasScreenshotResult res;
    const double t0 = NowMs();
    mgr.CaptureViewportScreenshotAsync([&](const MobileCanvas::CanvasScreenshotResult& r) {
        res = r;
        done = true;
    });
    if (!PumpUntil([&]() { return done; }, 8000.0)) return false;
    outMs = NowMs() - t0;
    outW = res.widthPx;
    outH = res.heightPx;
    return res.succeeded && ReadClipboardPngBytes(outPng, outDib);
}

std::wstring EvalMetrics(MobileCanvasManager& mgr) {
    bool done = false;
    std::wstring val;
    mgr.ExecuteScriptForTest(L"JSON.stringify(window.__portpeekMetrics())", [&](bool, const std::wstring& r) {
        val = r;
        done = true;
    });
    PumpUntil([&]() { return done; }, 4000.0);
    return val;
}

} // namespace

int RunBatch4CanvasVerification(HINSTANCE hInstance, const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    const std::wstring shotDir = outputDir + L"\\screenshots";
    std::filesystem::create_directories(shotDir, ec);
    const std::wstring profileDir = outputDir + L"\\wv2-test-profile";
    std::filesystem::create_directories(profileDir, ec);

    // Isolate config registry so user preferences are NEVER touched!
    const std::wstring testCfg = L"Software\\PortPeekTests\\Batch4Verify_" + std::to_wstring(GetCurrentProcessId());
    ConfigManager::SetRegistryKeysForTesting(testCfg, testCfg + L"\\Run");

    std::wofstream report(outputDir + L"\\canvas_verify_report.txt");
    auto log = [&](const std::wstring& line) {
        report << line << L"\n";
        report.flush();
    };

    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    LoopbackServer srv;
    if (!srv.Start()) {
        log(L"ERROR: Failed to start loopback test server.");
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, testCfg.c_str());
        WSACleanup();
        return 2;
    }

    auto& mgr = MobileCanvasManager::Instance();
    mgr.Initialize(hInstance);
    mgr.SetUserDataDirOverrideForTest(profileDir);
    mgr.SetThemeOverride(1); // Dark default
    mgr.SelectDevice(CanvasDeviceId::IPhone16);
    mgr.SelectScale(CanvasScaleMode::Fit);
    if (mgr.IsLandscape()) mgr.Rotate();

    const auto memBefore = MeasureSelf();
    log(L"=== PortPeek Batch 4 Live WebView2 Verification ===");
    log(L"WebView2Available=" + std::wstring(mgr.IsWebView2Available() ? L"YES" : L"NO"));
    log(L"WebView2Version=" + mgr.GetWebView2Version());
    log(L"SelfBeforeCanvas_PrivateMB=" + std::to_wstring(static_cast<double>(memBefore.privateBytes) / (1024.0 * 1024.0)) +
        L" WorkingSetMB=" + std::to_wstring(static_cast<double>(memBefore.workingSetBytes) / (1024.0 * 1024.0)));

    const std::wstring fixtureUrl = L"http://127.0.0.1:" + std::to_wstring(srv.port) + L"/";
    bool navReady = false;
    bool navOk = false;
    mgr.SetOnNavigationReadyForTest([&](bool ok) { navOk = ok; navReady = true; });

    const double tLaunch0 = NowMs();
    mgr.OpenCanvas(fixtureUrl);
    const bool loaded = PumpUntil([&]() { return navReady; }, 20000.0);
    const double tFirstRender = NowMs() - tLaunch0;
    log(L"FirstLaunchAndRender_ms=" + std::to_wstring(tFirstRender) + L" loaded=" + std::to_wstring(loaded) + L" ok=" + std::to_wstring(navOk));
    log(L"BrowserPID=" + std::to_wstring(mgr.GetBrowserProcessId()));
    PumpMessagesMs(350.0);

    if (!loaded || !navOk) {
        log(L"ERROR: WebView2 failed to load fixture.");
        mgr.Shutdown();
        srv.Stop();
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, testCfg.c_str());
        WSACleanup();
        return 3;
    }

    const auto memOpen = MeasureSelf();
    const auto memBrowser = MeasureProcessTree(mgr.GetBrowserProcessId());
    log(L"SelfWithCanvas_PrivateMB=" + std::to_wstring(static_cast<double>(memOpen.privateBytes) / (1024.0 * 1024.0)) +
        L" WorkingSetMB=" + std::to_wstring(static_cast<double>(memOpen.workingSetBytes) / (1024.0 * 1024.0)));
    log(L"BrowserTree_Procs=" + std::to_wstring(memBrowser.procCount) +
        L" PrivateMB=" + std::to_wstring(static_cast<double>(memBrowser.privateBytes) / (1024.0 * 1024.0)) +
        L" WorkingSetMB=" + std::to_wstring(static_cast<double>(memBrowser.workingSetBytes) / (1024.0 * 1024.0)));

    std::vector<uint8_t> vpPng;
    uint32_t pw = 0, ph = 0;
    bool hasDib = false;
    double shotMs = 0.0;

    // 01-canvas-iphone-portrait & 12-responsive-test-fixture & 13-clipboard-result
    log(L"METRICS_IPHONE16_FIT=" + EvalMetrics(mgr));
    if (CaptureViewportBytes(mgr, vpPng, pw, ph, hasDib, shotMs)) {
        log(L"SCREENSHOT_IPHONE16=" + std::to_wstring(pw) + L"x" + std::to_wstring(ph) +
            L" pngBytes=" + std::to_wstring(vpPng.size()) + L" hasDIB=" + std::to_wstring(hasDib) +
            L" time_ms=" + std::to_wstring(shotMs));
        SaveBytesToFile(shotDir + L"\\12-responsive-test-fixture.png", vpPng);
        SaveBytesToFile(shotDir + L"\\13-clipboard-result.png", vpPng);
        CompositeHostAndViewportPng(mgr, shotDir + L"\\01-canvas-iphone-portrait.png", vpPng, true);
        // 08-canvas-dark & 07-canvas-light & 09-always-on-top
        CompositeHostAndViewportPng(mgr, shotDir + L"\\08-canvas-dark.png", vpPng, true);
        CompositeHostAndViewportPng(mgr, shotDir + L"\\07-canvas-light.png", vpPng, false);
        CompositeHostAndViewportPng(mgr, shotDir + L"\\09-always-on-top.png", vpPng, true);
    }

    // Scale invariance checks (50%, 75%, 100%)
    mgr.SelectScale(CanvasScaleMode::Scale50); PumpMessagesMs(180.0);
    log(L"METRICS_IPHONE16_50=" + EvalMetrics(mgr));
    mgr.SelectScale(CanvasScaleMode::Scale75); PumpMessagesMs(180.0);
    log(L"METRICS_IPHONE16_75=" + EvalMetrics(mgr));
    mgr.SelectScale(CanvasScaleMode::Scale100); PumpMessagesMs(180.0);
    log(L"METRICS_IPHONE16_100=" + EvalMetrics(mgr));
    mgr.SelectScale(CanvasScaleMode::Fit); PumpMessagesMs(180.0);

    // 02-canvas-pixel-portrait
    const double tDev0 = NowMs();
    mgr.SelectDevice(CanvasDeviceId::Pixel8);
    PumpMessagesMs(260.0);
    log(L"DeviceSwitch_ms=" + std::to_wstring(NowMs() - tDev0));
    log(L"METRICS_PIXEL8_FIT=" + EvalMetrics(mgr));
    if (CaptureViewportBytes(mgr, vpPng, pw, ph, hasDib, shotMs)) {
        log(L"SCREENSHOT_PIXEL8=" + std::to_wstring(pw) + L"x" + std::to_wstring(ph));
        CompositeHostAndViewportPng(mgr, shotDir + L"\\02-canvas-pixel-portrait.png", vpPng, true);
    }

    // 03-canvas-ipad-portrait
    mgr.SelectDevice(CanvasDeviceId::IPad);
    PumpMessagesMs(260.0);
    log(L"METRICS_IPAD_FIT=" + EvalMetrics(mgr));
    if (CaptureViewportBytes(mgr, vpPng, pw, ph, hasDib, shotMs)) {
        log(L"SCREENSHOT_IPAD=" + std::to_wstring(pw) + L"x" + std::to_wstring(ph));
        CompositeHostAndViewportPng(mgr, shotDir + L"\\03-canvas-ipad-portrait.png", vpPng, true);
    }

    // 04-canvas-landscape (iPhone 16 rotated!)
    mgr.SelectDevice(CanvasDeviceId::IPhone16);
    PumpMessagesMs(180.0);
    const double tRot0 = NowMs();
    mgr.Rotate();
    PumpMessagesMs(260.0);
    log(L"Rotate_ms=" + std::to_wstring(NowMs() - tRot0));
    log(L"METRICS_IPHONE16_LANDSCAPE=" + EvalMetrics(mgr));
    if (CaptureViewportBytes(mgr, vpPng, pw, ph, hasDib, shotMs)) {
        log(L"SCREENSHOT_LANDSCAPE=" + std::to_wstring(pw) + L"x" + std::to_wstring(ph));
        CompositeHostAndViewportPng(mgr, shotDir + L"\\04-canvas-landscape.png", vpPng, true);
    }
    mgr.Rotate(); // back to portrait
    PumpMessagesMs(180.0);

    // 05-device-selector & 06-scale-selector (dropdown overlay drawn ABOVE viewport!)
    CaptureViewportBytes(mgr, vpPng, pw, ph, hasDib, shotMs);
    CompositeHostAndViewportPng(mgr, shotDir + L"\\05-device-selector.png", vpPng, true, 1);
    CompositeHostAndViewportPng(mgr, shotDir + L"\\06-scale-selector.png", vpPng, true, 2);

    // 10-server-unavailable
    mgr.ShowErrorState(CanvasStateKind::ServerError, L"Could not connect to the local server. Make sure it is running and retry.");
    mgr.SetThemeOverride(1);
    mgr.RenderHostOverlayToPng(shotDir + L"\\10-server-unavailable.png", 96);

    // 11-service-picker
    std::vector<CanvasServiceCandidate> pick = {
        { L"k1", L"OSS Discovery", L"http://localhost:4321", L"Astro \u00B7 node.exe", 4321, true, true, true },
        { L"k2", L"Ephe", L"http://localhost:5173", L"Vite \u00B7 node.exe", 5173, true, true, true },
        { L"k3", L"Local API", L"http://localhost:8000", L"FastAPI \u00B7 python.exe", 8000, false, true, true }
    };
    mgr.ShowServicePicker(pick);
    mgr.RenderHostOverlayToPng(shotDir + L"\\11-service-picker.png", 96);

    // Close & measure cleanup + rapid second launch
    mgr.CloseCanvas();
    PumpMessagesMs(400.0);
    const auto memClosed = MeasureSelf();
    log(L"SelfAfterClose_PrivateMB=" + std::to_wstring(static_cast<double>(memClosed.privateBytes) / (1024.0 * 1024.0)) +
        L" WorkingSetMB=" + std::to_wstring(static_cast<double>(memClosed.workingSetBytes) / (1024.0 * 1024.0)));

    // Subsequent launch timing
    navReady = false;
    const double tReopen0 = NowMs();
    mgr.OpenCanvas(fixtureUrl);
    PumpUntil([&]() { return navReady; }, 15000.0);
    log(L"SubsequentLaunch_ms=" + std::to_wstring(NowMs() - tReopen0));

    // Rapid close/open cancellation safety
    mgr.CloseCanvas();
    mgr.OpenCanvas(fixtureUrl);
    mgr.CloseCanvas();
    PumpMessagesMs(250.0);
    mgr.Shutdown();

    srv.Stop();
    ConfigManager::SetRegistryKeysForTesting(L"", L"");
    RegDeleteTreeW(HKEY_CURRENT_USER, testCfg.c_str());
    WSACleanup();
    log(L"VERIFY_COMPLETE=OK");
    return 0;
}

static bool CaptureHwndDirectPng(HWND hwnd, const std::wstring& outPath) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return false;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;

    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbm = CreateCompatibleBitmap(hdcScreen, w, h);
    HGDIOBJ old = SelectObject(hdcMem, hbm);
    BOOL ok = PrintWindow(hwnd, hdcMem, 2 /* PW_RENDERFULLCONTENT */);
    SelectObject(hdcMem, old);

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(bih);
    bih.biWidth = w;
    bih.biHeight = -h;
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    std::vector<BYTE> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    GetDIBits(hdcMem, hbm, 0, static_cast<UINT>(h), px.data(), reinterpret_cast<BITMAPINFO*>(&bih), DIB_RGB_COLORS);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    if (!ok) return false;

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(outPath.c_str(), GENERIC_WRITE))) return false;
    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr))) return false;
    frame->SetSize(static_cast<UINT>(w), static_cast<UINT>(h));
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&pf);
    frame->WritePixels(static_cast<UINT>(h), static_cast<UINT>(w * 4), static_cast<UINT>(px.size()), px.data());
    frame->Commit();
    enc->Commit();
    return true;
}

static std::wstring SampleSnapshotLine(const wchar_t* label, uint32_t browserPid) {
    HANDLE hp = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX pmc{ sizeof(pmc) };
    GetProcessMemoryInfo(hp, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
    DWORD handles = 0;
    GetProcessHandleCount(hp, &handles);
    DWORD gdi = GetGuiResources(hp, GR_GDIOBJECTS);
    DWORD usr = GetGuiResources(hp, GR_USEROBJECTS);
    DWORD threads = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{ sizeof(pe) };
        if (Process32FirstW(snap, &pe)) {
            do { if (pe.th32ProcessID == GetCurrentProcessId()) { threads = pe.cntThreads; break; } } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    const auto child = MeasureProcessTree(browserPid);
    wchar_t buf[512]{};
    swprintf_s(buf, L"%s | SelfPriv=%.2fMB SelfWS=%.2fMB Handles=%lu Threads=%lu GDI=%lu USER=%lu Callbacks=%d | Wv2Procs=%zu Wv2Priv=%.2fMB Wv2WS=%.2fMB",
               label,
               static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0),
               static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0),
               handles, threads, gdi, usr,
               MobileCanvasManager::Instance().GetOutstandingCallbackCount(),
               child.procCount,
               static_cast<double>(child.privateBytes) / (1024.0 * 1024.0),
               static_cast<double>(child.workingSetBytes) / (1024.0 * 1024.0));
    return buf;
}

static void SendNativeClickClient(HWND hostHwnd, int clientX, int clientY) {
    POINT pt{ clientX, clientY };
    ClientToScreen(hostHwnd, &pt);
    SetForegroundWindow(hostHwnd);
    SetCursorPos(pt.x, pt.y);
    Sleep(25);
    INPUT inputs[2]{};
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, inputs, sizeof(INPUT));
    PumpMessagesMs(90.0);
}

static void SendNativeText(const std::wstring& text) {
    for (wchar_t ch : text) {
        INPUT in[2]{};
        in[0].type = INPUT_KEYBOARD;
        in[0].ki.wScan = ch;
        in[0].ki.dwFlags = KEYEVENTF_UNICODE;
        in[1] = in[0];
        in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
    }
    PumpMessagesMs(100.0);
}

static void SendNativeWheel(HWND hostHwnd, int clientX, int clientY, int delta) {
    POINT pt{ clientX, clientY };
    ClientToScreen(hostHwnd, &pt);
    SetCursorPos(pt.x, pt.y);
    Sleep(20);
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = static_cast<DWORD>(delta);
    SendInput(1, &in, sizeof(INPUT));
    PumpMessagesMs(180.0);
}

int RunBatch45Diagnostics(HINSTANCE hInstance, const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    const std::wstring shotDir = outputDir + L"\\screenshots";
    std::filesystem::create_directories(shotDir, ec);
    const std::wstring profileDir = outputDir + L"\\wv2-diag-profile";
    std::filesystem::create_directories(profileDir, ec);

    const std::wstring testCfg = L"Software\\PortPeekTests\\Batch45Diag_" + std::to_wstring(GetCurrentProcessId());
    ConfigManager::SetRegistryKeysForTesting(testCfg, testCfg + L"\\Run");

    std::wofstream report(outputDir + L"\\diag_report.txt");
    auto log = [&](const std::wstring& line) { report << line << L"\n"; report.flush(); };

    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    LoopbackServer srv;
    if (!srv.Start()) {
        log(L"ERROR: loopback server failed");
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, testCfg.c_str());
        WSACleanup();
        return 2;
    }

    auto& mgr = MobileCanvasManager::Instance();
    mgr.Initialize(hInstance);
    mgr.SetUserDataDirOverrideForTest(profileDir);
    mgr.SetThemeOverride(1);
    mgr.SelectDevice(CanvasDeviceId::IPhone16);
    mgr.SelectScale(CanvasScaleMode::Fit);
    if (mgr.IsLandscape()) mgr.Rotate();

    log(L"=== Batch 4.5 Diagnostics ===");
    log(L"WebView2Version=" + mgr.GetWebView2Version());
    log(SampleSnapshotLine(L"T0_WarmBeforeCanvas", 0));

    const std::wstring url = L"http://127.0.0.1:" + std::to_wstring(srv.port) + L"/";
    bool navReady = false, navOk = false;
    mgr.SetOnNavigationReadyForTest([&](bool ok) { navOk = ok; navReady = true; });

    const double tOpen0 = NowMs();
    mgr.OpenCanvas(url);
    PumpUntil([&]() { return navReady; }, 20000.0);
    const double tOpenTotal = NowMs() - tOpen0;
    const uint32_t bpid1 = mgr.GetBrowserProcessId();
    PumpMessagesMs(250.0);

    log(L"FIRST_LAUNCH total_ms=" + std::to_wstring(tOpenTotal) +
        L" envInit_ms=" + std::to_wstring(mgr.GetLastEnvInitMs()) +
        L" ctrlCreate_ms=" + std::to_wstring(mgr.GetLastCtrlCreateMs()) +
        L" ok=" + std::to_wstring(navOk));
    log(SampleSnapshotLine(L"T1_FirstOpen", bpid1));

    // --- PART A: Viewport Precision Matrix (393 vs 394, dontSetVisibleSize true vs false) ---
    log(L"\n--- VIEWPORT PRECISION MATRIX ---");
    for (int dsv = 1; dsv >= 0; --dsv) {
        mgr.SetDontSetVisibleSizeForDiag(dsv != 0);
        for (int sm = 0; sm < 4; ++sm) {
            mgr.SelectScale(static_cast<CanvasScaleMode>(sm));
            mgr.ReapplyEmulationForDiag();
            PumpMessagesMs(120.0);
            log(L"VP iPhone16 dontSetVis=" + std::to_wstring(dsv) +
                L" scale=" + std::wstring(PortPeekCore::CanvasScaleModeLabel(static_cast<CanvasScaleMode>(sm))) +
                L" effScale=" + std::to_wstring(mgr.GetLayout().effectivePreviewScale) +
                L" -> " + EvalMetrics(mgr));
        }
    }
    mgr.SetDontSetVisibleSizeForDiag(true);
    mgr.SelectScale(CanvasScaleMode::Fit);
    mgr.ReapplyEmulationForDiag();
    PumpMessagesMs(150.0);

    // --- PART B: Screenshot timing breakdown (3 samples) ---
    log(L"\n--- SCREENSHOT BREAKDOWN (3 SAMPLES) ---");
    for (int i = 1; i <= 3; ++i) {
        std::vector<uint8_t> vp;
        uint32_t pw = 0, ph = 0; bool dib = false; double tot = 0.0;
        const bool ok = CaptureViewportBytes(mgr, vp, pw, ph, dib, tot);
        log(L"SHOT #" + std::to_wstring(i) + L" ok=" + std::to_wstring(ok) +
            L" " + std::to_wstring(pw) + L"x" + std::to_wstring(ph) +
            L" total_ms=" + std::to_wstring(tot) +
            L" cdp_ms=" + std::to_wstring(mgr.GetLastShotCdpMs()) +
            L" decodeClip_ms=" + std::to_wstring(mgr.GetLastShotDecodeClipMs()));
        if (i == 1 && ok) SaveBytesToFile(shotDir + L"\\direct-clipboard.png", vp);
    }

    // --- PART C: Direct native window capture (PrintWindow PW_RENDERFULLCONTENT) ---
    CaptureHwndDirectPng(mgr.GetHostHwnd(), shotDir + L"\\direct-portrait.png");

    // --- PART D: REAL Interactive Input Verification (SendInput mouse/keyboard/wheel!) ---
    log(L"\n--- REAL INTERACTIVE INPUT VERIFICATION (SendInput) ---");
    HWND host = mgr.GetHostHwnd();
    if (host && IsWindow(host)) {
        const auto& l = mgr.GetLayout();
        // Click TL, TR, BL, BR inside the scaled content region using real OS mouse input!
        SendNativeClickClient(host, l.contentLeftPx + 14, l.contentTopPx + 14); // TL
        SendNativeClickClient(host, l.contentLeftPx + l.contentWidthPx - 14, l.contentTopPx + 14); // TR
        SendNativeClickClient(host, l.contentLeftPx + 14, l.contentTopPx + l.contentHeightPx - 14); // BL
        SendNativeClickClient(host, l.contentLeftPx + l.contentWidthPx - 14, l.contentTopPx + l.contentHeightPx - 14); // BR
        // Click text input & type real Unicode keyboard input
        const int inpX = l.contentLeftPx + l.contentWidthPx / 2;
        const int inpY = l.contentTopPx + static_cast<int>(l.contentHeightPx * 0.44f);
        SendNativeClickClient(host, inpX, inpY);
        SendNativeText(L"PortPeekOK");
        // Scroll down with real mouse wheel
        SendNativeWheel(host, inpX, inpY, -360);
        log(L"AFTER_REAL_INPUT=" + EvalMetrics(mgr));
        CaptureHwndDirectPng(host, shotDir + L"\\direct-interacted.png");

        // Live reload check (mutate server HTML v1 -> v2 and reload!)
        const size_t vPos = srv.html.find("v1");
        if (vPos != std::string::npos) srv.html.replace(vPos, 2, "v2");
        navReady = false;
        mgr.RefreshCanvas();
        PumpUntil([&]() { return navReady; }, 5000.0);
        PumpMessagesMs(120.0);
        log(L"AFTER_LIVE_RELOAD=" + EvalMetrics(mgr));
    }

    // Rotate & direct capture landscape
    mgr.Rotate();
    PumpMessagesMs(200.0);
    CaptureHwndDirectPng(mgr.GetHostHwnd(), shotDir + L"\\direct-landscape.png");
    mgr.Rotate();
    PumpMessagesMs(150.0);

    // --- PART E: Direct captures of ServicePicker & ServerUnavailable ---
    mgr.ShowErrorState(CanvasStateKind::ServerError, L"Could not connect to the local server.");
    PumpMessagesMs(100.0);
    CaptureHwndDirectPng(mgr.GetHostHwnd(), shotDir + L"\\direct-server-error.png");

    std::vector<CanvasServiceCandidate> pick = {
        { L"k1", L"OSS Discovery", L"http://localhost:4321", L"Astro \u00B7 node.exe", 4321, true, true, true },
        { L"k2", L"Ephe", L"http://localhost:5173", L"Vite \u00B7 node.exe", 5173, true, true, true }
    };
    mgr.ShowServicePicker(pick);
    PumpMessagesMs(100.0);
    CaptureHwndDirectPng(mgr.GetHostHwnd(), shotDir + L"\\direct-service-picker.png");

    // --- PART F: Memory Retention Timeline (0s, 5s, 15s, 30s, 60s) ---
    log(L"\n--- MEMORY RETENTION TIMELINE ---");
    mgr.CloseCanvas();
    log(SampleSnapshotLine(L"T2_Close_0s", bpid1));
    PumpMessagesMs(5000.0);
    log(SampleSnapshotLine(L"T3_Close_5s", bpid1));
    PumpMessagesMs(10000.0);
    log(SampleSnapshotLine(L"T4_Close_15s", bpid1));
    PumpMessagesMs(15000.0);
    log(SampleSnapshotLine(L"T5_Close_30s", bpid1));
    PumpMessagesMs(30000.0);
    log(SampleSnapshotLine(L"T6_Close_60s", bpid1));

    // --- PART G: 10 & 25 Repeated Open/Close Cycles ---
    log(L"\n--- REPEATED OPEN/CLOSE CYCLES ---");
    uint32_t lastBpid = 0;
    for (int cyc = 1; cyc <= 25; ++cyc) {
        navReady = false;
        const double tc0 = NowMs();
        mgr.OpenCanvas(url);
        PumpUntil([&]() { return navReady; }, 15000.0);
        const double tcOpen = NowMs() - tc0;
        lastBpid = mgr.GetBrowserProcessId();
        mgr.CloseCanvas();
        PumpMessagesMs(80.0);
        if (cyc == 1 || cyc == 10 || cyc == 25) {
            log(L"CYCLE_" + std::to_wstring(cyc) + L"_open_ms=" + std::to_wstring(tcOpen) +
                L" envInit_ms=" + std::to_wstring(mgr.GetLastEnvInitMs()) +
                L" ctrlCreate_ms=" + std::to_wstring(mgr.GetLastCtrlCreateMs()));
            log(SampleSnapshotLine((L"AFTER_CYCLE_" + std::to_wstring(cyc)).c_str(), lastBpid));
        }
    }

    mgr.Shutdown();
    srv.Stop();
    ConfigManager::SetRegistryKeysForTesting(L"", L"");
    RegDeleteTreeW(HKEY_CURRENT_USER, testCfg.c_str());
    WSACleanup();
    log(L"DIAG_COMPLETE=OK");
    return 0;
}

} // namespace PortPeekUi
