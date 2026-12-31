#include "ui/screenshot_harness.h"

#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

#include "core/alias_store.h"
#include "core/discovery_model.h"
#include "core/placement.h"
#include "core/search_and_actions.h"
#include "core/stop_policy.h"
#include "ports.h"
#include "qrcode.h"
#include "radar.h"
#include "ui/components.h"
#include "ui/d2d_renderer.h"
#include "ui/design_tokens.h"
#include "ui/flyout_presenter.h"

namespace PortPeekUi {

namespace {

using PortPeekCore::AliasEntry;
using PortPeekCore::AliasSourceKind;
using PortPeekCore::DiscoverySnapshot;
using PortPeekCore::DocumentationKind;
using PortPeekCore::EndpointIdentity;
using PortPeekCore::ObservedService;
using PortPeekCore::OwnershipStatus;
using PortPeekCore::PanelId;
using PortPeekCore::ProcessIdentity;
using PortPeekCore::ProtocolVerification;
using PortPeekCore::ServiceCategory;
using PortPeekCore::StopMode;
using PortPeekCore::StopPlan;
using PortPeekCore::StopTarget;
using PortPeekCore::ThemePreference;
using PortPeekCore::TransportProtocol;

struct FixtureBundle {
    std::vector<ListeningPort> ports;
    DiscoverySnapshot snapshot;
    std::vector<AliasEntry> aliases;
    ToolchainRadar::RadarScanResult radar;
    std::vector<ConfigManager::InstalledBrowser> browsers;
    PortPeekCore::PinStore pins;
};

void AddFixtureService(
    FixtureBundle& fx,
    uint16_t port,
    DWORD pid,
    uint64_t created,
    const std::wstring& name,
    const std::wstring& framework,
    const std::wstring& procName,
    const std::wstring& folder,
    const std::wstring& address,
    ServiceCategory cat,
    bool devServer,
    bool verifiedHttp,
    int latencyMs,
    const std::wstring& lanUrl,
    const std::wstring& docsUrl,
    size_t memoryMb,
    TransportProtocol transport = TransportProtocol::Tcp) {

    ObservedService obs;
    obs.endpoint.transport = transport;
    obs.endpoint.addressFamily = PortPeekCore::AddressFamily::IPv4;
    obs.endpoint.address = address;
    obs.endpoint.port = port;
    obs.endpoint.bindingType = transport == TransportProtocol::Udp
        ? PortPeekCore::BindingType::UdpLocalBinding
        : PortPeekCore::BindingType::TcpListener;
    obs.owner.pid = pid;
    obs.owner.creationTime = created;
    obs.owner.name = procName;
    obs.owner.imagePath = L"C:\\Program Files\\DevTools\\" + procName;
    obs.ownership = OwnershipStatus::Verified;
    obs.displayName = name;
    obs.classification.primary = cat;
    obs.classification.devServer = devServer;
    obs.classification.frameworkLabel = framework;
    obs.classification.runtimeLabel = framework;
    obs.classification.webCapable = (transport == TransportProtocol::Tcp && cat != ServiceCategory::Database && cat != ServiceCategory::WindowsSystemService);
    obs.classification.httpProbeEligible = obs.classification.webCapable;
    obs.process.ageAvailable = true;
    obs.process.processAgeSeconds = 1845;
    obs.process.resources.memoryAvailable = true;
    obs.process.resources.workingSetBytes = memoryMb * 1024ULL * 1024ULL;
    obs.process.resources.privateBytes = static_cast<uint64_t>(memoryMb * 0.72) * 1024ULL * 1024ULL;
    obs.process.resources.cpuAvailable = true;
    obs.process.resources.cpuPercent = 1.4;
    obs.protocol.status = verifiedHttp ? ProtocolVerification::HttpConfirmed : ProtocolVerification::Unverified;
    obs.protocol.httpProtocol = L"http";
    obs.protocol.statusCode = verifiedHttp ? 200 : 0;
    obs.protocol.responseMs = verifiedHttp ? static_cast<double>(latencyMs) : -1.0;
    obs.protocol.connectMs = verifiedHttp ? 1.8 : -1.0;
    obs.lan.eligibility = lanUrl.empty() ? PortPeekCore::LanEligibility::LoopbackOnly : PortPeekCore::LanEligibility::WildcardBinding;
    obs.lan.candidateLanUrl = lanUrl;
    if (!docsUrl.empty()) {
        obs.documentation.kind = DocumentationKind::InteractiveUi;
        obs.documentation.url = docsUrl;
        obs.documentation.statusCode = 200;
    }

    ListeningPort row;
    row.serviceKey = obs.ServiceKey();
    row.port = port;
    row.pid = pid;
    row.processIdentity = obs.owner;
    row.listeners.push_back({ PortPeekCore::TransportLabel(transport), L"IPv4", address, port, 0 });
    row.processName = procName;
    row.projectName = name;
    row.projectFolder = folder;
    row.framework = framework;
    row.category = cat;
    row.bindingLabel = std::wstring(PortPeekCore::TransportLabel(transport)) + L" " + address;
    row.isDevServer = devServer;
    row.memoryMb = memoryMb;
    row.latencyMs = verifiedHttp ? latencyMs : 0;
    row.canVerify = obs.classification.httpProbeEligible;
    row.protocol = L"http";
    if (obs.classification.webCapable) {
        row.webUrl = L"http://localhost:" + std::to_wstring(port);
    }
    row.lanUrl = lanUrl;
    row.swaggerUrl = docsUrl;
    row.documentationKind = docsUrl.empty() ? DocumentationKind::None : DocumentationKind::InteractiveUi;
    row.verificationLabel = verifiedHttp ? L"HTTP confirmed (200)" : L"Unverified";

    fx.snapshot.services.push_back(obs);
    fx.ports.push_back(row);
}

FixtureBundle BuildDefaultFixture() {
    FixtureBundle fx;
    fx.snapshot.generation = 4;
    fx.snapshot.observedAtUnixMs = 1767164800000ULL;

    AddFixtureService(fx, 4321, 8420, 1001, L"OSS Discovery", L"Astro", L"node.exe",
                      L"C:\\Users\\Developer\\Projects\\oss-discovery", L"127.0.0.1",
                      ServiceCategory::WebDevServer, true, true, 12,
                      L"", L"", 142);
    AddFixtureService(fx, 5173, 12940, 1002, L"Ephe", L"Vite", L"node.exe",
                      L"C:\\Users\\Developer\\Projects\\ephe-web-client-workspace", L"0.0.0.0",
                      ServiceCategory::WebDevServer, true, true, 8,
                      L"http://192.168.1.42:5173", L"", 96);
    AddFixtureService(fx, 8000, 15216, 1003, L"Local API", L"FastAPI", L"python.exe",
                      L"C:\\Users\\Developer\\Projects\\local-api-service", L"0.0.0.0",
                      ServiceCategory::WebDevServer, true, false, 0,
                      L"http://192.168.1.42:8000", L"http://localhost:8000/docs", 68);
    AddFixtureService(fx, 5432, 4120, 1004, L"PostgreSQL", L"PostgreSQL 16", L"postgres.exe",
                      L"", L"127.0.0.1",
                      ServiceCategory::Database, false, false, 0, L"", L"", 110);
    AddFixtureService(fx, 5353, 2100, 1005, L"mDNS Responder", L"DNS", L"svchost.exe",
                      L"", L"0.0.0.0",
                      ServiceCategory::WindowsSystemService, false, false, 0, L"", L"", 18,
                      TransportProtocol::Udp);
    AddFixtureService(fx, 49672, 6240, 1006, L"TypeScript Language Server", L"LSP", L"node.exe",
                      L"", L"127.0.0.1",
                      ServiceCategory::IdeOrLanguageServer, false, false, 0, L"", L"", 214);
    AddFixtureService(fx, 135, 1148, 1007, L"RPC Endpoint Mapper", L"", L"svchost.exe",
                      L"", L"0.0.0.0",
                      ServiceCategory::WindowsSystemService, false, false, 0, L"", L"", 14);
    AddFixtureService(fx, 5040, 3212, 1008, L"CDPSvc", L"", L"svchost.exe",
                      L"", L"0.0.0.0",
                      ServiceCategory::WindowsSystemService, false, false, 0, L"", L"", 22);

    fx.pins.TogglePin(MakePinInput(fx.ports[0], &fx.snapshot.services[0]));

    fx.aliases = {
        { 4321, L"OSS Discovery", AliasSourceKind::Workspace, L"C:\\Users\\Developer\\Projects\\oss-discovery", L".portpeek" },
        { 5173, L"Ephe Frontend", AliasSourceKind::User, L"", L"%APPDATA%\\PortPeek\\aliases.ini" },
        { 5432, L"PostgreSQL DB", AliasSourceKind::ExampleDefault, L"", L"built-in" },
        { 6379, L"Redis Cache", AliasSourceKind::ExampleDefault, L"", L"built-in" }
    };

    fx.radar.totalToolsFound = 3;
    fx.radar.totalMissing = 1;
    fx.radar.totalCollisions = 1;
    fx.radar.tools.clear();
    {
        ToolchainRadar::ToolchainEntry e;
        e.name = L"Node.js"; e.primaryBinary = L"node.exe"; e.activeVersion = L"22.14.0"; e.versionSource = L"PE metadata";
        e.activePath = L"C:\\Program Files\\nodejs\\node.exe"; e.pathScope = L"Machine PATH";
        e.allPaths = { e.activePath }; e.isInstalled = true; e.status = ToolchainRadar::ToolResolutionStatus::Active;
        fx.radar.tools.push_back(std::move(e));
    }
    {
        ToolchainRadar::ToolchainEntry e;
        e.name = L"Python"; e.primaryBinary = L"python.exe"; e.activeVersion = L"3.12.8"; e.versionSource = L"PE metadata";
        e.activePath = L"C:\\Users\\Developer\\AppData\\Local\\Programs\\Python\\Python312\\python.exe"; e.pathScope = L"User PATH";
        e.allPaths = { e.activePath, L"C:\\Users\\Developer\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe" };
        e.additionalPaths = { L"C:\\Users\\Developer\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe" };
        e.isInstalled = true; e.hasCollision = true; e.hasMultipleInstalls = true; e.hasWindowsStoreShim = true;
        e.status = ToolchainRadar::ToolResolutionStatus::Shadowed;
        e.warningMessage = L"Windows Store execution alias detected in PATH";
        fx.radar.tools.push_back(std::move(e));
    }
    {
        ToolchainRadar::ToolchainEntry e;
        e.name = L"Git"; e.primaryBinary = L"git.exe"; e.activeVersion = L"2.47.1"; e.versionSource = L"PE metadata";
        e.activePath = L"C:\\Program Files\\Git\\cmd\\git.exe"; e.pathScope = L"Machine PATH";
        e.allPaths = { e.activePath }; e.isInstalled = true; e.status = ToolchainRadar::ToolResolutionStatus::Active;
        fx.radar.tools.push_back(std::move(e));
    }
    {
        ToolchainRadar::ToolchainEntry e;
        e.name = L"Go"; e.primaryBinary = L"go.exe"; e.isInstalled = false; e.status = ToolchainRadar::ToolResolutionStatus::NotFound;
        fx.radar.tools.push_back(std::move(e));
    }

    fx.browsers = {
        { L"Microsoft Edge", L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe" },
        { L"Google Chrome", L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe" },
        { L"Firefox Developer Edition", L"C:\\Program Files\\Firefox Developer Edition\\firefox.exe" }
    };
    return fx;
}

bool RenderShot(D2DRenderer& renderer, const std::wstring& dir, const std::wstring& name,
                const ColorPalette& pal, const FlyoutViewState& st, UINT dpi = 96,
                bool withOverflowBackdrop = false) {
    SceneModel scene = BuildFlyoutScene(st, &renderer);
    scene.renderSearchTextInD2D = true;
    scene.searchText = st.searchQuery;
    const std::wstring path = dir + L"\\" + name + L".png";

    if (withOverflowBackdrop) {
        // Render flyout anchored above a synthetic overflow tray bar to verify pointer & clamping.
        PortPeekCore::PlacementRequest req;
        req.anchor.source = PortPeekCore::AnchorSource::ClickPoint;
        req.anchor.isOverflowInvocation = true;
        req.anchor.clickPoint = { 460, 42 };
        req.anchor.taskbarEdge = PortPeekCore::TaskbarEdge::Bottom;
        req.monitorRect = { 0, 0, 640, 660 };
        req.workAreaRect = { 0, 0, 640, 610 };
        req.widthPx = static_cast<int>(scene.widthDip);
        req.desiredHeightPx = static_cast<int>(scene.heightDip);
        req.maxHeightCapPx = 560;
        req.anchor.clickPoint = { 490, 560 };
        const auto placed = PortPeekCore::ComputeFlyoutPlacement(req);

        return renderer.RenderToPng(640, 660, dpi, ColorRgba::Hex(0x0B0B0D), path,
            [&](D2DRenderer& r, ID2D1RenderTarget* rt) {
                // Taskbar strip
                if (auto* tb = r.GetBrush(rt, ColorRgba::Hex(0x16161A))) {
                    rt->FillRectangle(D2D1::RectF(0, 610, 640, 660), tb);
                }
                // Overflow popup hint containing PortPeek icon
                if (auto* ob = r.GetBrush(rt, ColorRgba::Hex(0x202026))) {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(430, 530, 550, 595), 10, 10), ob);
                }
                if (auto* bd = r.GetBrush(rt, ColorRgba::Hex(0x3B3B42))) {
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(430.5f, 530.5f, 549.5f, 594.5f), 10, 10), bd, 1.0f);
                }
                if (auto* hi = r.GetBrush(rt, pal.healthy)) {
                    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(490, 562), 6, 6), hi);
                }
                r.DrawTextEllipsis(rt, L"Overflow icon", TextRole::Secondary,
                                   D2D1::RectF(436, 572, 544, 590), pal.textSecondary,
                                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                // Translated flyout positioned by ComputeFlyoutPlacement
                SceneModel shifted = scene;
                shifted.pointerSide = placed.pointerSide;
                shifted.pointerOffsetDip = static_cast<float>(placed.pointerOffsetPx);

                const float fx = static_cast<float>(placed.windowRect.left);
                const float fy = static_cast<float>(placed.windowRect.top);
                rt->SetTransform(D2D1::Matrix3x2F::Translation(fx, fy));
                if (auto* bg = r.GetBrush(rt, pal.background)) {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, shifted.widthDip, shifted.heightDip),
                                                               Metrics::OuterCornerRadius, Metrics::OuterCornerRadius), bg);
                }
                DrawScene(r, rt, pal, shifted);
                rt->SetTransform(D2D1::Matrix3x2F::Identity());
            });
    }

    return renderer.RenderToPng(
        static_cast<UINT>(scene.widthDip),
        static_cast<UINT>(scene.heightDip),
        dpi,
        pal.background,
        path,
        [&](D2DRenderer& r, ID2D1RenderTarget* rt) {
            DrawScene(r, rt, pal, scene);
        });
}

} // namespace

int RenderBatch3Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 2;

    const ColorPalette dark = GetDarkPalette();
    const ColorPalette light = GetLightPalette();
    FixtureBundle fx = BuildDefaultFixture();

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 620.0f;
        st.toggleAutoStartPos = 0.0f;
        st.toggleHotkeyPos = 1.0f;
        st.toggleSoundPos = 1.0f;
        st.pointerSide = PortPeekCore::PointerSide::Bottom;
        st.pointerOffsetDip = 320.0f;
        return st;
    };

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    // 01-main-dark
    check(RenderShot(renderer, outputDir, L"01-main-dark", dark, base()));
    // 02-main-light
    check(RenderShot(renderer, outputDir, L"02-main-light", light, base()));
    // 03-main-selected
    { auto s = base(); s.selectedServiceKey = fx.ports[1].serviceKey; s.focusedIndex = 3; check(RenderShot(renderer, outputDir, L"03-main-selected", dark, s)); }
    // 04-search-results
    { auto s = base(); s.searchQuery = L"vite"; s.searchFocused = true; s.selectedServiceKey = fx.ports[1].serviceKey; check(RenderShot(renderer, outputDir, L"04-search-results", dark, s)); }
    // 05-search-empty
    { auto s = base(); s.searchQuery = L"nonexistent-svc"; s.searchFocused = true; check(RenderShot(renderer, outputDir, L"05-search-empty", dark, s)); }
    // 06-service-details
    { auto s = base(); s.panel = PanelId::ServiceDetails; s.detailsServiceKey = fx.ports[1].serviceKey; s.selectedServiceKey = fx.ports[1].serviceKey; check(RenderShot(renderer, outputDir, L"06-service-details", dark, s)); }
    // 07-contextual-actions
    { auto s = base(); s.panel = PanelId::ContextualActions; s.contextServiceKey = fx.ports[2].serviceKey; s.selectedServiceKey = fx.ports[2].serviceKey; s.maxHeightDip = 680.0f; check(RenderShot(renderer, outputDir, L"07-contextual-actions", dark, s)); }
    // 08-developer-tools
    { auto s = base(); s.panel = PanelId::DeveloperTools; s.maxHeightDip = 660.0f; check(RenderShot(renderer, outputDir, L"08-developer-tools", dark, s)); }
    // 09-background-services
    { auto s = base(); s.backgroundExpanded = true; check(RenderShot(renderer, outputDir, L"09-background-services", dark, s)); }
    // 10-browser-picker
    { auto s = base(); s.panel = PanelId::BrowserPicker; s.browserPickerPort = 5173; check(RenderShot(renderer, outputDir, L"10-browser-picker", dark, s)); }
    // 11-lan-qr
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 5173;
        s.phoneTargetLanUrl = L"http://192.168.1.42:5173";
        s.qrMatrix = QrCode::Generate("http://192.168.1.42:5173");
        s.maxHeightDip = 620.0f;
        check(RenderShot(renderer, outputDir, L"11-lan-qr", dark, s));
    }
    // 12-tunnel-panel
    { auto s = base(); s.panel = PanelId::PublicTunnel; s.selectedServiceKey = fx.ports[1].serviceKey; check(RenderShot(renderer, outputDir, L"12-tunnel-panel", dark, s)); }
    // 13-toolchain-radar
    { auto s = base(); s.panel = PanelId::ToolchainRadar; s.maxHeightDip = 640.0f; check(RenderShot(renderer, outputDir, L"13-toolchain-radar", dark, s)); }
    // 14-port-aliases
    { auto s = base(); s.panel = PanelId::PortAliases; check(RenderShot(renderer, outputDir, L"14-port-aliases", dark, s)); }
    // 15-preferences
    {
        auto s = base();
        s.panel = PanelId::Preferences;
        s.hotkeyEnabled = true;
        s.soundEnabled = true;
        s.autoStartEnabled = false;
        s.themePref = ThemePreference::Dark;
        s.toggleHotkeyPos = 1.0f;
        s.toggleSoundPos = 1.0f;
        s.toggleAutoStartPos = 0.0f;
        check(RenderShot(renderer, outputDir, L"15-preferences", dark, s));
    }
    // 16-stop-review
    {
        auto s = base();
        s.panel = PanelId::StopPreview;
        StopTarget t;
        t.process = fx.ports[1].processIdentity;
        t.listeners = fx.ports[1].listeners;
        t.projectName = L"Ephe";
        t.projectFolder = fx.ports[1].projectFolder;
        s.pendingStopPlan = PortPeekCore::BuildStopPlan({ t }, 99999);
        check(RenderShot(renderer, outputDir, L"16-stop-review", dark, s));
    }
    // 17-force-confirmation
    {
        auto s = base();
        s.panel = PanelId::StopForceConfirm;
        StopTarget t;
        t.process = fx.ports[1].processIdentity;
        t.listeners = fx.ports[1].listeners;
        t.projectName = L"Ephe";
        s.pendingStopPlan = PortPeekCore::BuildStopPlan({ t }, 99999);
        check(RenderShot(renderer, outputDir, L"17-force-confirmation", dark, s));
    }
    // 18-notification-review
    {
        auto s = base();
        s.panel = PanelId::NotificationReview;
        s.notificationReviewText = L"Listener tcp 127.0.0.1:5173 is still owned by node.exe (PID 12940). Orphan status is an inferred heuristic, not a confirmed conflict.";
        s.notificationReviewPortIndex = 1;
        check(RenderShot(renderer, outputDir, L"18-notification-review", dark, s));
    }
    // 19-empty-state
    {
        auto s = base();
        s.ports.clear();
        s.snapshot = nullptr;
        s.pins.Clear();
        check(RenderShot(renderer, outputDir, L"19-empty-state", dark, s));
    }
    // 20-loading-state
    {
        auto s = base();
        s.discoveryGeneration = 0;
        s.isRefreshing = true;
        s.ports.clear();
        s.snapshot = nullptr;
        s.pins.Clear();
        check(RenderShot(renderer, outputDir, L"20-loading-state", dark, s));
    }
    // 21-long-list
    {
        FixtureBundle big;
        big.snapshot.generation = 7;
        for (int i = 0; i < 40; ++i) {
            AddFixtureService(big, static_cast<uint16_t>(3000 + i), static_cast<DWORD>(10000 + i),
                              static_cast<uint64_t>(2000 + i),
                              L"Service " + std::to_wstring(i + 1),
                              (i % 3 == 0) ? L"Vite" : ((i % 3 == 1) ? L"FastAPI" : L"Astro"),
                              (i % 3 == 1) ? L"python.exe" : L"node.exe",
                              L"C:\\Users\\Developer\\Projects\\svc-" + std::to_wstring(i + 1),
                              L"127.0.0.1", ServiceCategory::WebDevServer, true, (i % 2 == 0), 10 + i, L"", L"", 60 + i);
        }
        auto s = base();
        s.ports = big.ports;
        s.snapshot = &big.snapshot;
        s.pins.Clear();
        s.maxHeightDip = 540.0f;
        s.scrollYDip = 120.0f;
        check(RenderShot(renderer, outputDir, L"21-long-list", dark, s));
    }
    // 22-high-dpi (150% DPI = 144)
    check(RenderShot(renderer, outputDir, L"22-high-dpi", dark, base(), 144));
    // 23-keyboard-focus
    {
        auto s = base();
        s.selectedServiceKey = fx.ports[2].serviceKey;
        s.focusedIndex = 4;
        s.showFocusRing = true;
        s.hasFeedback = true;
        s.feedbackTone = PortPeekCore::FeedbackTone::Success;
        s.feedbackText = L"Copied URL to clipboard";
        s.feedbackOpacity = 1.0f;
        check(RenderShot(renderer, outputDir, L"23-keyboard-focus", dark, s));
    }
    // 24-tray-overflow-positioning
    check(RenderShot(renderer, outputDir, L"24-tray-overflow-positioning", dark, base(), 96, true));

    return failures == 0 ? 0 : 1;
}

int RenderBatch35Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 2;

    const ColorPalette dark = GetDarkPalette();
    const ColorPalette light = GetLightPalette();

    FixtureBundle fx = BuildDefaultFixture();
    // Replace generic background entries with rich Batch 3.5 multi-source fixtures.
    fx.snapshot.services.clear();
    fx.ports.clear();

    auto addRich = [&](ObservedService obs, bool isDev, const std::wstring& alias = L"", const std::wstring& proj = L"",
                       const std::wstring& fw = L"", const std::wstring& folder = L"", bool verifiedHttp = false, int lat = 0,
                       const std::wstring& lan = L"", const std::wstring& docs = L"") {
        obs.displayName = !alias.empty() ? alias : (!proj.empty() ? proj : obs.owner.name);
        obs.searchFields.alias = alias;
        obs.process.project.projectName = proj;
        obs.process.project.projectFolder = folder;
        obs.classification.devServer = isDev;
        obs.classification.frameworkLabel = fw;
        obs.classification.runtimeLabel = fw;
        obs.classification.webCapable = (obs.endpoint.transport == TransportProtocol::Tcp &&
            obs.classification.primary != ServiceCategory::Database &&
            obs.classification.primary != ServiceCategory::WindowsSystemService);
        obs.classification.httpProbeEligible = obs.classification.webCapable;
        if (verifiedHttp) {
            obs.protocol.status = ProtocolVerification::HttpConfirmed;
            obs.protocol.httpProtocol = L"http";
            obs.protocol.statusCode = 200;
            obs.protocol.responseMs = static_cast<double>(lat);
        }
        obs.lan.candidateLanUrl = lan;

        ListeningPort row;
        row.serviceKey = obs.ServiceKey();
        row.port = obs.endpoint.port;
        row.pid = obs.owner.pid;
        row.processIdentity = obs.owner;
        row.listeners.push_back({ PortPeekCore::TransportLabel(obs.endpoint.transport),
                                  PortPeekCore::AddressFamilyLabel(obs.endpoint.addressFamily),
                                  obs.endpoint.address, obs.endpoint.port, obs.endpoint.scopeId });
        row.processName = !obs.owner.name.empty() ? obs.owner.name : obs.process.snapshotExeName;
        row.projectName = proj;
        row.customAlias = alias;
        row.projectFolder = folder;
        row.framework = fw;
        row.category = obs.classification.primary;
        row.bindingLabel = std::wstring(PortPeekCore::TransportLabel(obs.endpoint.transport)) + L" " + obs.endpoint.address;
        row.isDevServer = isDev;
        row.memoryMb = static_cast<size_t>(obs.process.resources.workingSetBytes / (1024ULL * 1024ULL));
        row.latencyMs = verifiedHttp ? lat : 0;
        row.canVerify = obs.classification.httpProbeEligible;
        row.protocol = L"http";
        if (obs.classification.webCapable) row.webUrl = L"http://localhost:" + std::to_wstring(obs.endpoint.port);
        row.lanUrl = lan;
        row.swaggerUrl = docs;
        row.verificationLabel = verifiedHttp ? L"HTTP confirmed (200)" : L"Unverified";
        fx.snapshot.services.push_back(obs);
        fx.ports.push_back(row);
    };

    auto makeEp = [](TransportProtocol tr, PortPeekCore::AddressFamily fam, const std::wstring& addr,
                     uint16_t port, uint32_t scope, PortPeekCore::BindingType bt) {
        EndpointIdentity ep;
        ep.transport = tr;
        ep.addressFamily = fam;
        ep.address = addr;
        ep.port = port;
        ep.scopeId = scope;
        ep.bindingType = bt;
        return ep;
    };
    auto makeOwner = [](PortPeekCore::Pid pid, PortPeekCore::CreationTime ct,
                        const std::wstring& name, const std::wstring& path) {
        ProcessIdentity ow;
        ow.pid = pid;
        ow.creationTime = ct;
        ow.name = name;
        ow.imagePath = path;
        return ow;
    };

    // Dev servers (2)
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Tcp, PortPeekCore::AddressFamily::IPv4, L"127.0.0.1", 4321, 0, PortPeekCore::BindingType::TcpListener);
        s.owner = makeOwner(8420, 1001, L"node.exe", L"C:\\Program Files\\nodejs\\node.exe");
        s.ownership = OwnershipStatus::Verified;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::Verified;
        s.process.ageAvailable = true; s.process.processAgeSeconds = 1845;
        s.process.threadCountAvailable = true; s.process.threadCount = 11;
        s.process.resources.memoryAvailable = true;
        s.process.resources.workingSetBytes = 142ULL * 1024 * 1024;
        s.process.resources.privateBytes = 98ULL * 1024 * 1024;
        s.classification.primary = ServiceCategory::WebDevServer;
        addRich(s, true, L"", L"OSS Discovery", L"Astro", L"C:\\Users\\Developer\\Projects\\oss-discovery", true, 12);
    }
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Tcp, PortPeekCore::AddressFamily::IPv4, L"0.0.0.0", 5173, 0, PortPeekCore::BindingType::TcpListener);
        s.owner = makeOwner(12940, 1002, L"node.exe", L"C:\\Program Files\\nodejs\\node.exe");
        s.ownership = OwnershipStatus::Verified;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::Verified;
        s.process.ageAvailable = true; s.process.processAgeSeconds = 920;
        s.process.resources.memoryAvailable = true;
        s.process.resources.workingSetBytes = 96ULL * 1024 * 1024;
        s.process.resources.privateBytes = 64ULL * 1024 * 1024;
        s.classification.primary = ServiceCategory::WebDevServer;
        addRich(s, true, L"", L"Ephe", L"Vite", L"C:\\Users\\Developer\\Projects\\ephe-web-client", true, 8, L"http://192.168.1.42:5173");
    }

    // SSDP Discovery (4 bindings grouped under one svchost.exe PID!)
    const wchar_t* ssdpAddrs[] = { L"127.0.0.1", L"192.168.1.42", L"::1", L"fe80::1a2b:3c4d" };
    for (int i = 0; i < 4; ++i) {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Udp, i < 2 ? PortPeekCore::AddressFamily::IPv4 : PortPeekCore::AddressFamily::IPv6,
                            ssdpAddrs[i], 1900, i == 3 ? 12u : 0u, PortPeekCore::BindingType::UdpLocalBinding);
        s.owner = makeOwner(2180, 0, L"", L"C:\\Windows\\System32\\svchost.exe");
        s.ownership = OwnershipStatus::Inaccessible;
        s.process.snapshotExeName = L"svchost.exe";
        s.process.hasSnapshotOnlyName = true;
        s.process.parentPid = 812;
        s.process.parentName = L"services.exe";
        s.process.parentAvailable = true;
        s.process.threadCount = 9;
        s.process.threadCountAvailable = true;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::ServiceAssociated;
        s.process.accessStatusReason = L"Protected service host (limited process query)";
        s.process.windowsServices.push_back({ L"SSDPSRV", L"SSDP Discovery", L"", L"Running", L"Shared process" });
        s.classification.primary = ServiceCategory::WindowsSystemService;
        addRich(s, false);
    }

    // Shared Windows Service Host (multiple services on PID 1148)
    for (int i = 0; i < 2; ++i) {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Tcp, i == 0 ? PortPeekCore::AddressFamily::IPv4 : PortPeekCore::AddressFamily::IPv6,
                            i == 0 ? L"0.0.0.0" : L"::", 135, 0, PortPeekCore::BindingType::TcpListener);
        s.owner = makeOwner(1148, 0, L"", L"C:\\Windows\\System32\\svchost.exe");
        s.ownership = OwnershipStatus::Inaccessible;
        s.process.snapshotExeName = L"svchost.exe";
        s.process.hasSnapshotOnlyName = true;
        s.process.parentPid = 812;
        s.process.parentName = L"services.exe";
        s.process.parentAvailable = true;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::ServiceAssociated;
        s.process.accessStatusReason = L"Protected system service host";
        s.process.windowsServices.push_back({ L"RpcEptMapper", L"RPC Endpoint Mapper", L"", L"Running", L"Shared process" });
        s.process.windowsServices.push_back({ L"DcomLaunch", L"DCOM Server Process Launcher", L"", L"Running", L"Shared process" });
        s.process.windowsServices.push_back({ L"RpcSs", L"Remote Procedure Call (RPC)", L"", L"Running", L"Shared process" });
        s.classification.primary = ServiceCategory::WindowsSystemService;
        addRich(s, false);
    }

    // Desktop Application with PE version metadata (Google Chrome)
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Tcp, PortPeekCore::AddressFamily::IPv4, L"127.0.0.1", 9222, 0, PortPeekCore::BindingType::TcpListener);
        s.owner = makeOwner(14320, 5500, L"chrome.exe", L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe");
        s.ownership = OwnershipStatus::Verified;
        s.process.parentPid = 6024;
        s.process.parentName = L"explorer.exe";
        s.process.parentAvailable = true;
        s.process.ageAvailable = true; s.process.processAgeSeconds = 7420;
        s.process.threadCount = 34; s.process.threadCountAvailable = true;
        s.process.resources.memoryAvailable = true;
        s.process.resources.workingSetBytes = 312ULL * 1024 * 1024;
        s.process.resources.privateBytes = 248ULL * 1024 * 1024;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::ApplicationMetadata;
        s.process.exeMetadata = { true, L"Google Chrome", L"Google Chrome", L"Google LLC", L"135.0.7049.42", L"135.0.7049.42", L"chrome.exe" };
        s.classification.primary = ServiceCategory::BrowserHelper;
        addRich(s, false);
    }

    // Restricted process (access denied, no snapshot filename)
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Udp, PortPeekCore::AddressFamily::IPv6, L"::", 2177, 0, PortPeekCore::BindingType::UdpLocalBinding);
        s.owner = makeOwner(2840, 0, L"", L"");
        s.ownership = OwnershipStatus::Inaccessible;
        s.process.accessDenied = true;
        s.process.snapshotExeName = L"";
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::RestrictedAccess;
        s.process.accessStatusReason = L"OpenProcess denied (elevation required)";
        s.classification.primary = ServiceCategory::UnknownService;
        addRich(s, false);
    }

    // Unidentified endpoint (owner PID 0)
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Udp, PortPeekCore::AddressFamily::IPv4, L"0.0.0.0", 5353, 0, PortPeekCore::BindingType::UdpLocalBinding);
        s.owner = makeOwner(0, 0, L"", L"");
        s.ownership = OwnershipStatus::Unavailable;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::OwnerUnavailable;
        s.process.accessStatusReason = L"Socket table returned no owning PID";
        s.classification.primary = ServiceCategory::UnknownService;
        addRich(s, false);
    }

    // IDE language server
    {
        ObservedService s;
        s.endpoint = makeEp(TransportProtocol::Tcp, PortPeekCore::AddressFamily::IPv4, L"127.0.0.1", 49672, 0, PortPeekCore::BindingType::TcpListener);
        s.owner = makeOwner(16110, 6200, L"clangd.exe", L"C:\\Tools\\LLVM\\bin\\clangd.exe");
        s.ownership = OwnershipStatus::Verified;
        s.process.identityConfidence = PortPeekCore::IdentityConfidence::Verified;
        s.classification.primary = ServiceCategory::IdeOrLanguageServer;
        addRich(s, false);
    }

    fx.pins.Clear();
    fx.pins.TogglePin(MakePinInput(fx.ports[0], &fx.snapshot.services[0]));

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 640.0f;
        st.anchorMode = PortPeekCore::AnchorMode::Automatic;
        st.serviceDescriptions[L"SSDPSRV"] = L"Discovers networked devices and services that use the SSDP discovery protocol, such as UPnP devices.";
        st.serviceDescriptions[L"RpcEptMapper"] = L"Resolves RPC interfaces identifiers to transport endpoints.";
        st.serviceDescriptions[L"DcomLaunch"] = L"Launches COM and DCOM servers in response to object activation requests.";
        return st;
    };

    const std::wstring ssdpGroupKey = L"UDP|1900|pid=2180|ct=0|exe=svchost.exe";
    const std::wstring ssdpFirstKey = fx.ports[2].serviceKey;
    const std::wstring rpcFirstKey = fx.ports[6].serviceKey;
    const std::wstring chromeKey = fx.ports[8].serviceKey;
    const std::wstring restrictedKey = fx.ports[9].serviceKey;

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    // 01-main-dark
    check(RenderShot(renderer, outputDir, L"01-main-dark", dark, base()));

    // 02-main-empty (no dev servers, concise copy, no redundant 0 count)
    {
        auto s = base();
        s.ports.erase(s.ports.begin(), s.ports.begin() + 2);
        s.pins.Clear();
        check(RenderShot(renderer, outputDir, L"02-main-empty", dark, s));
    }

    // 03-background-categories
    {
        auto s = base();
        s.panel = PanelId::BackgroundServices;
        s.hasBackgroundCategoryFilter = false;
        check(RenderShot(renderer, outputDir, L"03-background-categories", dark, s));
    }

    // 04-grouped-background-services (Network discovery showing SSDP 4 bindings grouped)
    {
        auto s = base();
        s.panel = PanelId::BackgroundServices;
        s.hasBackgroundCategoryFilter = true;
        s.activeBackgroundCategory = PortPeekCore::BackgroundCategory::NetworkDiscovery;
        check(RenderShot(renderer, outputDir, L"04-grouped-background-services", dark, s));
    }

    // 05-expanded-bindings
    {
        auto s = base();
        s.panel = PanelId::BackgroundServices;
        s.hasBackgroundCategoryFilter = true;
        s.activeBackgroundCategory = PortPeekCore::BackgroundCategory::NetworkDiscovery;
        s.expandedGroupKeys.insert(ssdpGroupKey);
        check(RenderShot(renderer, outputDir, L"05-expanded-bindings", dark, s));
    }

    // 06-windows-service-details (shared svchost w/ on-demand descriptions + weak port hint)
    {
        auto s = base();
        s.panel = PanelId::ServiceDetails;
        s.detailsServiceKey = rpcFirstKey;
        s.selectedServiceKey = rpcFirstKey;
        s.maxHeightDip = 740.0f;
        check(RenderShot(renderer, outputDir, L"06-windows-service-details", dark, s));
    }

    // 07-restricted-process-details
    {
        auto s = base();
        s.panel = PanelId::ServiceDetails;
        s.detailsServiceKey = restrictedKey;
        s.selectedServiceKey = restrictedKey;
        s.maxHeightDip = 680.0f;
        check(RenderShot(renderer, outputDir, L"07-restricted-process-details", dark, s));
    }

    // 08-application-process-details (Google Chrome w/ PE metadata & resources)
    {
        auto s = base();
        s.panel = PanelId::ServiceDetails;
        s.detailsServiceKey = chromeKey;
        s.selectedServiceKey = chromeKey;
        s.maxHeightDip = 740.0f;
        check(RenderShot(renderer, outputDir, L"08-application-process-details", dark, s));
    }

    // 09-background-search
    {
        auto s = base();
        s.panel = PanelId::BackgroundServices;
        s.backgroundSearchQuery = L"ssdp";
        s.searchQuery = L"ssdp";
        s.searchFocused = true;
        check(RenderShot(renderer, outputDir, L"09-background-search", dark, s));
    }

    // 10-dark-tooltip (Direct2D theme-aware tooltip, kept clear of footer)
    {
        auto s = base();
        s.hasTooltip = true;
        s.tooltipText = L"Ephe (:5173)\nHTTP verified (200) \u00B7 8 ms\nTCP 0.0.0.0 (LAN candidate available)";
        s.tooltipAnchorRect = { 12.0f, 240.0f, 404.0f, 294.0f };
        check(RenderShot(renderer, outputDir, L"10-dark-tooltip", dark, s));
    }

    // 11-light-tooltip
    {
        auto s = base();
        s.hasTooltip = true;
        s.tooltipText = L"OSS Discovery (:4321)\nHTTP verified (200) \u00B7 12 ms\nTCP 127.0.0.1 (Loopback-only)";
        s.tooltipAnchorRect = { 12.0f, 155.0f, 404.0f, 209.0f };
        check(RenderShot(renderer, outputDir, L"11-light-tooltip", light, s));
    }

    // 12-positioning-preferences
    {
        auto s = base();
        s.panel = PanelId::Preferences;
        s.themePref = ThemePreference::Dark;
        s.anchorMode = PortPeekCore::AnchorMode::Automatic;
        s.toggleHotkeyPos = 1.0f;
        s.toggleSoundPos = 1.0f;
        s.toggleAutoStartPos = 0.0f;
        s.maxHeightDip = 680.0f;
        check(RenderShot(renderer, outputDir, L"12-positioning-preferences", dark, s));
    }

    // 13-main-light
    check(RenderShot(renderer, outputDir, L"13-main-light", light, base()));

    (void)ssdpFirstKey;
    return failures == 0 ? 0 : 1;
}

int RenderBatch5Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 2;

    const ColorPalette dark = GetDarkPalette();
    const ColorPalette light = GetLightPalette();

    FixtureBundle fx = BuildDefaultFixture();

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.userAliasConfigPath = L"C:\\Users\\Developer\\.portpeek.json";
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 680.0f;
        st.anchorMode = PortPeekCore::AnchorMode::Automatic;
        return st;
    };

    const std::vector<PortPeekCore::LanCandidate> lanCands = {
        { L"Wi-Fi", L"Intel Wi-Fi 6 AX201", L"192.168.1.45", false, true, false, false, PortPeekCore::LanInterfaceKind::PhysicalWifi, 10 },
        { L"Ethernet", L"Realtek PCIe GbE", L"192.168.1.20", false, true, false, false, PortPeekCore::LanInterfaceKind::PhysicalEthernet, 20 },
        { L"Tailscale", L"Tailscale Tunnel", L"100.64.0.12", false, true, false, false, PortPeekCore::LanInterfaceKind::Vpn, 60 },
        { L"vEthernet (WSL)", L"WSL Virtual Adapter", L"172.24.16.1", false, true, false, false, PortPeekCore::LanInterfaceKind::DockerOrWsl, 90 }
    };

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    // 01-lan-ready
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 5173;
        s.phoneTargetName = L"Ephe";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"0.0.0.0", 5173, false, L"Vite", { lanCands[0] });
        s.phoneTargetLanUrl = s.lanEvaluation.url;
        s.qrMatrix = QrCode::Generate("http://192.168.1.45:5173");
        check(RenderShot(renderer, outputDir, L"01-lan-ready", dark, s));
    }

    // 02-lan-loopback
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 4321;
        s.phoneTargetName = L"OSS Discovery";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"127.0.0.1", 4321, false, L"Astro", lanCands);
        s.phoneTargetLanUrl = s.lanEvaluation.url;
        check(RenderShot(renderer, outputDir, L"02-lan-loopback", dark, s));
    }

    // 03-lan-multi-interface
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 5173;
        s.phoneTargetName = L"Ephe";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"0.0.0.0", 5173, false, L"Vite", lanCands);
        s.phoneTargetLanUrl = s.lanEvaluation.url;
        s.qrMatrix = QrCode::Generate("http://192.168.1.45:5173");
        s.maxHeightDip = 760.0f;
        check(RenderShot(renderer, outputDir, L"03-lan-multi-interface", dark, s));
    }

    // 04-lan-https-notice
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 8443;
        s.phoneTargetName = L"Secure API";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"0.0.0.0", 8443, true, L"Next.js", { lanCands[0] });
        s.phoneTargetLanUrl = s.lanEvaluation.url;
        s.qrMatrix = QrCode::Generate("https://192.168.1.45:8443");
        check(RenderShot(renderer, outputDir, L"04-lan-https-notice", dark, s));
    }

    // 05-lan-network-unavailable
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 5173;
        s.phoneTargetName = L"Ephe";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"0.0.0.0", 5173, false, L"Vite", {});
        s.phoneTargetLanUrl.clear();
        check(RenderShot(renderer, outputDir, L"05-lan-network-unavailable", dark, s));
    }

    // 06-tunnel-consent (fixture provider installed)
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Ready;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = false;
        check(RenderShot(renderer, outputDir, L"06-tunnel-consent", dark, s));
    }

    // 07-tunnel-unavailable (cloudflared missing)
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Unavailable;
        s.tunnelStatus.providerInstalled = false;
        s.tunnelStatus.isRunning = false;
        check(RenderShot(renderer, outputDir, L"07-tunnel-unavailable", dark, s));
    }

    // 08-tunnel-starting
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::WaitingForUrl;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = true;
        s.tunnelStatus.port = 4321;
        s.tunnelStatus.provider = L"Cloudflare Quick Tunnel";
        s.tunnelStatus.localDestination = L"http://127.0.0.1:4321";
        s.tunnelStatus.statusDetail = L"Waiting for provider to assign a public URL\u2026";
        check(RenderShot(renderer, outputDir, L"08-tunnel-starting", dark, s));
    }

    // 09-tunnel-running (fixture URL)
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Running;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = true;
        s.tunnelStatus.port = 4321;
        s.tunnelStatus.localDestination = L"http://127.0.0.1:4321";
        s.tunnelStatus.publicUrl = L"https://sample-fixture-preview.trycloudflare.com";
        s.tunnelStatus.connectionReportedByProvider = true;
        s.tunnelStatus.elapsedMs = 142000;
        check(RenderShot(renderer, outputDir, L"09-tunnel-running", dark, s));
    }

    // 10-tunnel-stopped
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Stopped;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = false;
        check(RenderShot(renderer, outputDir, L"10-tunnel-stopped", dark, s));
    }

    // 11-tunnel-failed
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Failed;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = false;
        s.tunnelStatus.errorMessage = L"The local service on this port changed identity; tunnel was stopped for safety.";
        check(RenderShot(renderer, outputDir, L"11-tunnel-failed", dark, s));
    }

    // 12-main-active-tunnel
    {
        auto s = base();
        s.panel = PanelId::Main;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Running;
        s.tunnelStatus.isRunning = true;
        s.tunnelStatus.port = 4321;
        s.tunnelStatus.publicUrl = L"https://sample-fixture-preview.trycloudflare.com";
        check(RenderShot(renderer, outputDir, L"12-main-active-tunnel", dark, s));
    }

    // 13-radar-clean
    {
        auto s = base();
        s.panel = PanelId::ToolchainRadar;
        ToolchainRadar::RadarScanResult r;
        r.totalToolsFound = 3;
        r.totalMissing = 1;
        r.totalMultipleInstalls = 1;
        r.pathDiagnostics = { 12, 8, 2, 1, {} };
        r.summaryText = L"3 tools found \u00B7 1 with multiple installs";
        ToolchainRadar::ToolchainEntry git{ L"Git", L"git.exe", L"2.47.1", L"PE metadata", L"C:\\Program Files\\Git\\cmd\\git.exe", L"Machine PATH", { L"C:\\Program Files\\Git\\cmd\\git.exe" }, {}, true, false, false, false, false, ToolchainRadar::ToolResolutionStatus::Active, L"" };
        ToolchainRadar::ToolchainEntry node{ L"Node.js", L"node.exe", L"22.14.0", L"PE metadata", L"C:\\Program Files\\nodejs\\node.exe", L"Machine PATH", { L"C:\\Program Files\\nodejs\\node.exe", L"C:\\nvm\\v20\\node.exe" }, { L"C:\\nvm\\v20\\node.exe" }, true, false, true, false, false, ToolchainRadar::ToolResolutionStatus::MultipleInstalls, L"2 distinct installations found in PATH." };
        ToolchainRadar::ToolchainEntry rust{ L"Rust (Cargo)", L"cargo.exe", L"1.85.0", L"PE metadata", L"C:\\Users\\Dev\\.cargo\\bin\\cargo.exe", L"User PATH", { L"C:\\Users\\Dev\\.cargo\\bin\\cargo.exe" }, {}, true, false, false, false, false, ToolchainRadar::ToolResolutionStatus::Active, L"" };
        ToolchainRadar::ToolchainEntry deno{ L"Deno", L"deno.exe", L"", L"Unverified", L"", L"", {}, {}, false, false, false, false, false, ToolchainRadar::ToolResolutionStatus::NotFound, L"" };
        r.tools = { git, node, rust, deno };
        s.radarScan = r;
        check(RenderShot(renderer, outputDir, L"13-radar-clean", dark, s));
    }

    // 14-radar-shadowed
    {
        auto s = base();
        s.panel = PanelId::ToolchainRadar;
        ToolchainRadar::RadarScanResult r;
        r.totalToolsFound = 2;
        r.totalCollisions = 1;
        r.summaryText = L"1 shadowed toolchain detected";
        ToolchainRadar::ToolchainEntry py{ L"Python", L"python.exe", L"", L"Unverified",
            L"C:\\Users\\Dev\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe", L"User PATH",
            { L"C:\\Users\\Dev\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe", L"C:\\Python312\\python.exe" },
            { L"C:\\Python312\\python.exe" },
            true, true, true, true, false, ToolchainRadar::ToolResolutionStatus::Shadowed,
            L"Windows Store execution alias shadows another installation later in PATH." };
        ToolchainRadar::ToolchainEntry go{ L"Go", L"go.exe", L"1.23.4", L"PE metadata", L"C:\\Go\\bin\\go.exe", L"Machine PATH", { L"C:\\Go\\bin\\go.exe" }, {}, true, false, false, false, false, ToolchainRadar::ToolResolutionStatus::Active, L"" };
        r.tools = { py, go };
        s.radarScan = r;
        check(RenderShot(renderer, outputDir, L"14-radar-shadowed", dark, s));
    }

    // 15-aliases-active
    {
        auto s = base();
        s.panel = PanelId::PortAliases;
        s.aliases = {
            { 4321, L"Docs Site", PortPeekCore::AliasSourceKind::Workspace, L"C:\\Projects\\Docs", L"C:\\Projects\\Docs\\portpeek.json" },
            { 5173, L"Ephe Preview", PortPeekCore::AliasSourceKind::User, L"", L"C:\\Users\\Dev\\.portpeek.json" },
            { 5432, L"Main PostgreSQL Database", PortPeekCore::AliasSourceKind::ExampleDefault, L"", L"built-in example" },
            { 6379, L"Redis Key-Value Cache", PortPeekCore::AliasSourceKind::ExampleDefault, L"", L"built-in example" }
        };
        check(RenderShot(renderer, outputDir, L"15-aliases-active", dark, s));
    }

    // 16-aliases-empty
    {
        auto s = base();
        s.panel = PanelId::PortAliases;
        s.aliases = {
            { 5432, L"Main PostgreSQL Database", PortPeekCore::AliasSourceKind::ExampleDefault, L"", L"built-in example" }
        };
        s.aliasDiagnostics = { { L"C:\\Projects\\App\\portpeek.json", 3, L"Skipped malformed alias line (expected port=name)" } };
        check(RenderShot(renderer, outputDir, L"16-aliases-empty", dark, s));
    }

    // 17-ephe-not-installed
    {
        auto s = base();
        s.panel = PanelId::EpheSessions;
        s.epheSessions.clear();
        s.epheReport.status = EpheIntegrationStatus::NotInstalled;
        s.epheReport.epheInstalled = false;
        check(RenderShot(renderer, outputDir, L"17-ephe-not-installed", dark, s));
    }

    // 18-ephe-active
    {
        auto s = base();
        s.panel = PanelId::EpheSessions;
        s.epheReport.status = EpheIntegrationStatus::Active;
        s.epheReport.epheInstalled = true;
        s.epheSessions = {
            { L"ephe", L"Ephe", L"abc123", L"Design Review Notes", L"0.8.0", 5500, L"http://127.0.0.1:5500", L"http://127.0.0.1:5500/?role=desktop", L"active", 2 }
        };
        check(RenderShot(renderer, outputDir, L"18-ephe-active", dark, s));
    }

    // 19-browser-settings
    {
        auto s = base();
        s.panel = PanelId::BrowserSettings;
        s.browserMode = ConfigManager::BrowserMode::AlwaysAsk;
        check(RenderShot(renderer, outputDir, L"19-browser-settings", dark, s));
    }

    // 20-light-theme
    {
        auto s = base();
        s.panel = PanelId::TestOnPhone;
        s.phoneTargetPort = 5173;
        s.phoneTargetName = L"Ephe";
        s.lanEvaluation = PortPeekCore::EvaluateLanShare(L"0.0.0.0", 5173, false, L"Vite", lanCands);
        s.phoneTargetLanUrl = s.lanEvaluation.url;
        s.qrMatrix = QrCode::Generate("http://192.168.1.45:5173");
        s.maxHeightDip = 760.0f;
        check(RenderShot(renderer, outputDir, L"20-light-theme", light, s));
    }

    return failures == 0 ? 0 : 1;
}

int RenderBatch55Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 2;

    const ColorPalette dark = GetDarkPalette();
    FixtureBundle fx = BuildDefaultFixture();

    // Ensure fixture services carry verified identity + listeners for exact tunnel resolution.
    if (!fx.ports.empty()) {
        fx.ports[0].processIdentity.pid = 4210;
        fx.ports[0].processIdentity.creationTime = 13370001;
        PortPeekCore::ListenerEndpoint ep;
        ep.protocol = L"tcp";
        ep.addressFamily = L"ipv4";
        ep.address = L"0.0.0.0";
        ep.port = fx.ports[0].port;
        ep.scopeId = 0;
        fx.ports[0].listeners = { ep };
    }

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.userAliasConfigPath = L"C:\\Users\\Developer\\.portpeek.json";
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 680.0f;
        st.anchorMode = PortPeekCore::AnchorMode::Automatic;
        return st;
    };

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    // 01-alias-create
    {
        auto s = base();
        s.panel = PanelId::AliasEditor;
        s.aliasEditorIsEdit = false;
        s.aliasEditorPortText = L"";
        s.aliasEditorNameText = L"";
        s.aliasEditorScopeWorkspace = false;
        check(RenderShot(renderer, outputDir, L"01-alias-create", dark, s));
    }

    // 02-alias-edit
    {
        auto s = base();
        s.panel = PanelId::AliasEditor;
        s.aliasEditorIsEdit = true;
        s.aliasEditorPortText = L"4321";
        s.aliasEditorNameText = L"OSS Discovery";
        s.aliasEditorScopeWorkspace = true;
        s.aliasEditorWorkspaceFolder = L"C:\\Projects\\oss-discovery";
        check(RenderShot(renderer, outputDir, L"02-alias-edit", dark, s));
    }

    // 03-alias-scope
    {
        auto s = base();
        s.panel = PanelId::AliasEditor;
        s.aliasEditorIsEdit = false;
        s.aliasEditorPortText = L"5173";
        s.aliasEditorNameText = L"Ephe Preview";
        s.aliasEditorScopeWorkspace = true;
        s.aliasEditorWorkspaceFolder = L"C:\\Projects\\ephe-web";
        check(RenderShot(renderer, outputDir, L"03-alias-scope", dark, s));
    }

    // 04-alias-saved
    {
        auto s = base();
        s.panel = PanelId::PortAliases;
        s.aliases = {
            { 4321, L"OSS Discovery", PortPeekCore::AliasSourceKind::Workspace, L"C:\\Projects\\oss-discovery", L"C:\\Projects\\oss-discovery\\portpeek.json" },
            { 5432, L"Main PostgreSQL Database", PortPeekCore::AliasSourceKind::ExampleDefault, L"", L"built-in example" }
        };
        s.hasFeedback = true;
        s.feedbackTone = PortPeekCore::FeedbackTone::Success;
        s.feedbackText = L"Saved alias for :4321";
        check(RenderShot(renderer, outputDir, L"04-alias-saved", dark, s));
    }

    // 05-alias-invalid
    {
        auto s = base();
        s.panel = PanelId::AliasEditor;
        s.aliasEditorIsEdit = false;
        s.aliasEditorPortText = L"0";
        s.aliasEditorNameText = L"";
        s.aliasEditorError = L"Port must be between 1 and 65535.";
        check(RenderShot(renderer, outputDir, L"05-alias-invalid", dark, s));
    }

    // 06-tunnel-consent-exact
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Ready;
        s.tunnelStatus.providerInstalled = true;
        check(RenderShot(renderer, outputDir, L"06-tunnel-consent-exact", dark, s));
    }

    // 07-tunnel-missing-target
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey.clear();
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Ready;
        s.tunnelStatus.providerInstalled = true;
        check(RenderShot(renderer, outputDir, L"07-tunnel-missing-target", dark, s));
    }

    // 08-tunnel-replaced-warning
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Failed;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.errorMessage = L"The local service on this port changed identity; tunnel was stopped for safety.";
        check(RenderShot(renderer, outputDir, L"08-tunnel-replaced-warning", dark, s));
    }

    // 09-tunnel-fake-running
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Running;
        s.tunnelStatus.providerInstalled = true;
        s.tunnelStatus.isRunning = true;
        s.tunnelStatus.port = 4321;
        s.tunnelStatus.localDestination = L"http://[::1]:4321";
        s.tunnelStatus.publicUrl = L"https://fake-unit-test.trycloudflare.com";
        s.tunnelStatus.connectionReportedByProvider = true;
        s.tunnelStatus.elapsedMs = 65000;
        check(RenderShot(renderer, outputDir, L"09-tunnel-fake-running", dark, s));
    }

    // 10-tunnel-fake-stopped
    {
        auto s = base();
        s.panel = PanelId::PublicTunnel;
        s.selectedServiceKey = fx.ports[0].serviceKey;
        s.tunnelStatus.lifecycle = PortPeekCore::TunnelLifecycleState::Stopped;
        s.tunnelStatus.providerInstalled = true;
        check(RenderShot(renderer, outputDir, L"10-tunnel-fake-stopped", dark, s));
    }

    // 11-ephe-unavailable
    {
        auto s = base();
        s.panel = PanelId::EpheSessions;
        s.epheSessions.clear();
        s.epheReport.status = EpheIntegrationStatus::NotInstalled;
        s.epheReport.epheInstalled = false;
        check(RenderShot(renderer, outputDir, L"11-ephe-unavailable", dark, s));
    }

    return failures == 0 ? 0 : 1;
}

int RenderBatch6Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 2;

    const ColorPalette dark = GetDarkPalette();
    const ColorPalette light = GetLightPalette();
    const ColorPalette oled = GetOledBlackPalette();
    ColorPalette accentBlue = dark;
    ApplyAccentToPalette(accentBlue, PortPeekCore::AccentPresetRgb(PortPeekCore::AccentPreset::Blue));

    FixtureBundle fx = BuildDefaultFixture();

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 680.0f;
        st.anchorMode = PortPeekCore::AnchorMode::Automatic;
        st.prefs.theme = PortPeekCore::ThemeModeEx::Dark;
        st.prefs.density = PortPeekCore::DensityMode::Comfortable;
        return st;
    };

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    check(RenderShot(renderer, outputDir, L"01-main-dark", dark, base()));
    { auto s = base(); s.prefs.theme = PortPeekCore::ThemeModeEx::Light; check(RenderShot(renderer, outputDir, L"02-main-light", light, s)); }
    { auto s = base(); s.prefs.theme = PortPeekCore::ThemeModeEx::OledBlack; check(RenderShot(renderer, outputDir, L"03-main-oled", oled, s)); }
    { auto s = base(); s.prefs.density = PortPeekCore::DensityMode::Compact; check(RenderShot(renderer, outputDir, L"04-compact-density", dark, s)); }

    // 05-free-port-available
    {
        auto s = base();
        s.panel = PanelId::FreePortFinder;
        s.freePortResult.requested = { 4399, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available on 127.0.0.1 at time of check (not reserved).", L"" };
        check(RenderShot(renderer, outputDir, L"05-free-port-available", dark, s));
    }
    // 06-free-port-occupied
    {
        auto s = base();
        s.panel = PanelId::FreePortFinder;
        s.freePortResult.requested = { 3000, PortPeekCore::PortAvailability::Occupied, L"127.0.0.1", L"Occupied by node.exe.", L"node.exe" };
        s.freePortResult.alternatives = {
            { 3001, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" },
            { 3002, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" },
            { 3003, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" }
        };
        check(RenderShot(renderer, outputDir, L"06-free-port-occupied", dark, s));
    }
    // 07-port-watch-create (empty prompt)
    { auto s = base(); s.panel = PanelId::PortWatches; check(RenderShot(renderer, outputDir, L"07-port-watch-create", dark, s)); }
    // 08-active-watches
    {
        auto s = base();
        s.panel = PanelId::PortWatches;
        PortPeekCore::PortWatchRule w1; w1.id = 1; w1.port = 5173; w1.event = PortPeekCore::WatchEventKind::BecomesAvailable;
        PortPeekCore::PortWatchRule w2; w2.id = 2; w2.port = 8000; w2.event = PortPeekCore::WatchEventKind::OwnerChanges; w2.oneTime = true; w2.paused = true;
        s.watches = { w1, w2 };
        check(RenderShot(renderer, outputDir, L"08-active-watches", dark, s));
    }
    // 09-recent-history
    {
        auto s = base();
        s.panel = PanelId::RecentHistory;
        s.prefs.historyEnabled = true;
        s.historyEntries = {
            { L"k1", L"OSS Discovery", 4321, L"Astro \u00B7 node.exe", 1700000000 },
            { L"k2", L"Marketing Site", 3000, L"Next.js \u00B7 node.exe", 1699990000 }
        };
        check(RenderShot(renderer, outputDir, L"09-recent-history", dark, s));
    }
    // 10-editor-selection
    {
        auto s = base();
        s.panel = PanelId::EditorPicker;
        s.editorTargetFolder = L"C:\\Projects\\OSS Discovery";
        s.prefs.preferredEditorId = L"vscode";
        s.installedEditors = {
            { L"vscode", L"Visual Studio Code", L"C:\\Users\\Dev\\AppData\\Local\\Programs\\Microsoft VS Code\\Code.exe" },
            { L"cursor", L"Cursor", L"C:\\Users\\Dev\\AppData\\Local\\Programs\\cursor\\Cursor.exe" },
            { L"antigravity", L"Antigravity", L"C:\\Users\\Dev\\AppData\\Local\\Programs\\Antigravity\\Antigravity.exe" }
        };
        check(RenderShot(renderer, outputDir, L"10-editor-selection", dark, s));
    }
    // 11-copy-service-details (Main w/ feedback toast)
    {
        auto s = base();
        s.hasFeedback = true;
        s.feedbackTone = PortPeekCore::FeedbackTone::Success;
        s.feedbackText = L"Copied service details";
        check(RenderShot(renderer, outputDir, L"11-copy-service-details", dark, s));
    }
    // 12-command-palette
    { auto s = base(); s.searchQuery = L">"; s.searchFocused = true; check(RenderShot(renderer, outputDir, L"12-command-palette", dark, s)); }
    // 13-command-search-results
    { auto s = base(); s.searchQuery = L"> free"; s.searchFocused = true; check(RenderShot(renderer, outputDir, L"13-command-search-results", dark, s)); }
    // 14-preferences-general
    { auto s = base(); s.panel = PanelId::Preferences; check(RenderShot(renderer, outputDir, L"14-preferences-general", dark, s)); }
    // 15-preferences-appearance
    { auto s = base(); s.panel = PanelId::PreferencesAppearance; s.prefs.theme = PortPeekCore::ThemeModeEx::OledBlack; s.prefs.accent = PortPeekCore::AccentPreset::Blue; check(RenderShot(renderer, outputDir, L"15-preferences-appearance", accentBlue, s)); }
    // 16-preferences-discovery
    { auto s = base(); s.panel = PanelId::PreferencesDiscovery; check(RenderShot(renderer, outputDir, L"16-preferences-discovery", dark, s)); }
    // 17-preferences-notifications
    { auto s = base(); s.panel = PanelId::PreferencesNotifications; check(RenderShot(renderer, outputDir, L"17-preferences-notifications", dark, s)); }
    // 18-preferences-advanced
    { auto s = base(); s.panel = PanelId::PreferencesAdvanced; check(RenderShot(renderer, outputDir, L"18-preferences-advanced", dark, s)); }
    // 19-accent-selection
    { auto s = base(); s.panel = PanelId::PreferencesAppearance; s.prefs.accent = PortPeekCore::AccentPreset::Blue; check(RenderShot(renderer, outputDir, L"19-accent-selection", accentBlue, s)); }
    // 20-keyboard-shortcuts
    { auto s = base(); s.panel = PanelId::ShortcutsSettings; check(RenderShot(renderer, outputDir, L"20-keyboard-shortcuts", dark, s)); }
    // 21-shortcut-conflict
    { auto s = base(); s.panel = PanelId::ShortcutsSettings; s.shortcutConflictMessage = L"Win+Alt+P is registered by another application. Previous shortcut preserved."; check(RenderShot(renderer, outputDir, L"21-shortcut-conflict", dark, s)); }
    // 22-exclusions
    {
        auto s = base();
        s.panel = PanelId::ExclusionsSettings;
        s.prefs.exclusions = {
            { PortPeekCore::ExclusionKind::Application, L"steam.exe", 0 },
            { PortPeekCore::ExclusionKind::Port, L"", 5353 }
        };
        check(RenderShot(renderer, outputDir, L"22-exclusions", dark, s));
    }
    // 23-settings-import
    {
        auto s = base();
        s.panel = PanelId::SettingsImportPreview;
        s.importPreviewSummary = { L"Theme: OLED Black", L"Density: Compact", L"Accent: Blue", L"Refresh: Responsive" };
        check(RenderShot(renderer, outputDir, L"23-settings-import", dark, s));
    }
    // 24-settings-export (Advanced w/ feedback toast)
    {
        auto s = base();
        s.panel = PanelId::PreferencesAdvanced;
        s.hasFeedback = true;
        s.feedbackTone = PortPeekCore::FeedbackTone::Success;
        s.feedbackText = L"Settings exported";
        check(RenderShot(renderer, outputDir, L"24-settings-export", dark, s));
    }
    // 25-reset-confirmation
    { auto s = base(); s.panel = PanelId::SettingsResetConfirm; check(RenderShot(renderer, outputDir, L"25-reset-confirmation", dark, s)); }

    return failures == 0 ? 0 : 1;
}

int RenderBatch65Screenshots(const std::wstring& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    D2DRenderer renderer;
    if (!renderer.InitializeFactories()) return 1;

    int failures = 0;
    auto check = [&](bool ok) { if (!ok) ++failures; };

    const auto dark = GetDarkPalette();
    auto oled = GetOledBlackPalette();
    auto customPal = GetDarkPalette();
    ApplyAccentToPalette(customPal, 0xEC4899); // Pink custom accent swatch test

    FixtureBundle fx = BuildDefaultFixture();

    auto base = [&]() {
        FlyoutViewState st;
        st.panel = PanelId::Main;
        st.discoveryGeneration = fx.snapshot.generation;
        st.ports = fx.ports;
        st.snapshot = &fx.snapshot;
        st.aliases = fx.aliases;
        st.radarScan = fx.radar;
        st.installedBrowsers = fx.browsers;
        st.pins = fx.pins;
        st.maxHeightDip = 680.0f;
        st.anchorMode = PortPeekCore::AnchorMode::Automatic;
        st.prefs.theme = PortPeekCore::ThemeModeEx::Dark;
        st.prefs.density = PortPeekCore::DensityMode::Comfortable;
        return st;
    };

    // 01-free-port-editable
    {
        auto s = base();
        s.panel = PanelId::FreePortFinder;
        s.freePortResult.requested = { 5179, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available on 127.0.0.1 at time of check (not reserved).", L"" };
        check(RenderShot(renderer, outputDir, L"01-free-port-editable", dark, s));
    }
    // 02-free-port-occupied
    {
        auto s = base();
        s.panel = PanelId::FreePortFinder;
        s.freePortResult.requested = { 4321, PortPeekCore::PortAvailability::Occupied, L"127.0.0.1", L"Occupied by OSS Discovery (bind refused on 127.0.0.1).", L"OSS Discovery" };
        s.freePortResult.alternatives = {
            { 4322, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" },
            { 4323, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" },
            { 4324, PortPeekCore::PortAvailability::AvailableAtCheckTime, L"127.0.0.1", L"Available", L"" }
        };
        check(RenderShot(renderer, outputDir, L"02-free-port-occupied", dark, s));
    }
    // 03-watch-create (Port watches panel with Create CTA)
    { auto s = base(); s.panel = PanelId::PortWatches; check(RenderShot(renderer, outputDir, L"03-watch-create", dark, s)); }
    // 04-watch-event-selector (Watches showing all 3 event kinds)
    {
        auto s = base();
        s.panel = PanelId::PortWatches;
        PortPeekCore::PortWatchRule w1{ 1, 3000, false, PortPeekCore::WatchEventKind::BecomesOccupied, true, false, false, true, false };
        PortPeekCore::PortWatchRule w2{ 2, 4321, false, PortPeekCore::WatchEventKind::BecomesAvailable, false, false, false, true, true };
        PortPeekCore::PortWatchRule w3{ 3, 5173, false, PortPeekCore::WatchEventKind::OwnerChanges, false, true, false, true, true };
        s.watches = { w1, w2, w3 };
        check(RenderShot(renderer, outputDir, L"04-watch-event-selector", dark, s));
    }
    // 05-watch-management (with remove + pause controls and footer toast)
    {
        auto s = base();
        s.panel = PanelId::PortWatches;
        PortPeekCore::PortWatchRule w1{ 1, 4321, false, PortPeekCore::WatchEventKind::BecomesAvailable, false, false, false, true, true };
        s.watches = { w1 };
        s.hasFeedback = true;
        s.feedbackTone = PortPeekCore::FeedbackTone::Success;
        s.feedbackText = L"Watching TCP :4321";
        check(RenderShot(renderer, outputDir, L"05-watch-management", dark, s));
    }
    // 06-exclusion-create
    { auto s = base(); s.panel = PanelId::ExclusionsSettings; check(RenderShot(renderer, outputDir, L"06-exclusion-create", dark, s)); }
    // 07-exclusion-active
    {
        auto s = base();
        s.panel = PanelId::ExclusionsSettings;
        s.prefs.exclusions = {
            { PortPeekCore::ExclusionKind::Application, L"steam.exe", 0 },
            { PortPeekCore::ExclusionKind::Port, L"", 5353 }
        };
        check(RenderShot(renderer, outputDir, L"07-exclusion-active", dark, s));
    }
    // 08-shortcut-recording (Shortcuts panel with editable bindings)
    {
        auto s = base();
        s.panel = PanelId::ShortcutsSettings;
        s.prefs.flyoutShortcut = { PortPeekCore::kModCtrl | PortPeekCore::kModShift, 'P', true };
        s.prefs.canvasShortcut = { PortPeekCore::kModWin | PortPeekCore::kModAlt, 'M', true };
        check(RenderShot(renderer, outputDir, L"08-shortcut-recording", dark, s));
    }
    // 09-shortcut-conflict
    {
        auto s = base();
        s.panel = PanelId::ShortcutsSettings;
        s.shortcutConflictMessage = L"Win+Alt+P is already in use by another application. Previous shortcuts preserved.";
        check(RenderShot(renderer, outputDir, L"09-shortcut-conflict", dark, s));
    }
    // 10-custom-color (Appearance with real color swatches + Custom checked)
    {
        auto s = base();
        s.panel = PanelId::PreferencesAppearance;
        s.prefs.accent = PortPeekCore::AccentPreset::Custom;
        s.prefs.customAccentRgb = 0xEC4899;
        check(RenderShot(renderer, outputDir, L"10-custom-color", customPal, s));
    }
    // 11-history-management
    {
        auto s = base();
        s.panel = PanelId::RecentHistory;
        s.prefs.historyEnabled = true;
        s.historyEntries = {
            { L"dev-1111111111111111:4321", L"OSS Discovery", 4321, L"Astro \u00B7 node.exe", 1700000000 },
            { L"dev-2222222222222222:5173", L"Ephe", 5173, L"Vite \u00B7 node.exe", 1699995000 }
        };
        check(RenderShot(renderer, outputDir, L"11-history-management", dark, s));
    }
    // 12-editor-preferences (verifies checkmark + middle-ellipsis spacing)
    {
        auto s = base();
        s.panel = PanelId::EditorPicker;
        s.prefs.preferredEditorId = L"vscode";
        s.installedEditors = {
            { L"vscode", L"Visual Studio Code", L"C:\\Users\\Dev\\AppData\\Local\\Programs\\Microsoft VS Code\\Code.exe" },
            { L"cursor", L"Cursor", L"C:\\Users\\Dev\\AppData\\Local\\Programs\\cursor\\Cursor.exe" }
        };
        check(RenderShot(renderer, outputDir, L"12-editor-preferences", dark, s));
    }
    // 13-command-palette (verifies custom Canvas shortcut reflected in > canvas)
    {
        auto s = base();
        s.searchQuery = L"> canvas";
        s.prefs.canvasShortcut = { PortPeekCore::kModCtrl | PortPeekCore::kModShift, 'M', true };
        check(RenderShot(renderer, outputDir, L"13-command-palette", dark, s));
    }
    // 14-settings-import-preview
    {
        auto s = base();
        s.panel = PanelId::SettingsImportPreview;
        s.importPreviewSummary = { L"Theme: OLED Black", L"Density: Compact", L"Accent: Custom", L"Refresh: Responsive" };
        check(RenderShot(renderer, outputDir, L"14-settings-import-preview", dark, s));
    }
    // 15-oled-compact
    {
        auto s = base();
        s.prefs.theme = PortPeekCore::ThemeModeEx::OledBlack;
        s.prefs.density = PortPeekCore::DensityMode::Compact;
        s.prefs.sortOrder = PortPeekCore::ServiceSortOrder::PortNumber;
        s.prefs.exclusions = { { PortPeekCore::ExclusionKind::Port, L"", 5432 } };
        check(RenderShot(renderer, outputDir, L"15-oled-compact", oled, s));
    }

    return failures == 0 ? 0 : 1;
}

} // namespace PortPeekUi
