#include "batch3_tests.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "core/placement.h"
#include "core/search_and_actions.h"
#include "ui/design_tokens.h"

namespace {

int g_b3Checks = 0;
int g_b3Failures = 0;

void B3Check(bool cond, const char* expr, int line) {
    ++g_b3Checks;
    if (!cond) {
        ++g_b3Failures;
        std::wcerr << L"[FAIL] batch3_tests.cpp:" << line << L" -> " << expr << L"\n";
    }
}

#define B3_CHECK(x) B3Check((x), #x, __LINE__)

void TestPlacementMatrix() {
    using namespace PortPeekCore;

    // 1. Visible bottom taskbar icon rect -> anchored directly above icon with bottom pointer.
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1032 };
        req.anchor.source = AnchorSource::TrayIconRect;
        req.anchor.hasExplicitRect = true;
        req.anchor.iconRect = { 1700, 1040, 1732, 1072 };
        req.widthPx = 416;
        req.desiredHeightPx = 420;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.resolvedEdge == TaskbarEdge::Bottom);
        B3_CHECK(res.pointerSide == PointerSide::Bottom);
        B3_CHECK(res.windowRect.bottom <= req.workAreaRect.bottom - req.edgeMarginPx);
        B3_CHECK(res.windowRect.right <= req.workAreaRect.right - req.edgeMarginPx);
        B3_CHECK(res.windowRect.left >= req.workAreaRect.left + req.edgeMarginPx);
        B3_CHECK(res.pointerOffsetPx > 0 && res.pointerOffsetPx < res.windowRect.Width());
        B3_CHECK(res.slideOffsetY > 0);
    }

    // 2. Hidden overflow popup click:
    //    - In FollowIcon mode, anchors directly above clickPoint Y.
    //    - In Automatic mode (Batch 3.5 default), aligns tightly above taskbar edge keeping horizontal X.
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1032 };
        req.anchor.source = AnchorSource::ClickPoint;
        req.anchor.isOverflowInvocation = true;
        req.anchor.clickPoint = { 1650, 920 };
        req.widthPx = 416;
        req.desiredHeightPx = 400;
        req.mode = AnchorMode::FollowIcon;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.pointerSide == PointerSide::Bottom);
        B3_CHECK(res.windowRect.bottom <= 920); // Opens above the actual overflow icon!
        B3_CHECK(res.windowRect.bottom < 915);
    }

    // 3. Two different overflow icon positions produce two different anchors.
    {
        PlacementRequest r1, r2;
        r1.monitorRect = r2.monitorRect = { 0, 0, 1920, 1080 };
        r1.workAreaRect = r2.workAreaRect = { 0, 0, 1920, 1032 };
        r1.anchor.source = r2.anchor.source = AnchorSource::ClickPoint;
        r1.anchor.isOverflowInvocation = r2.anchor.isOverflowInvocation = true;
        r1.anchor.clickPoint = { 1400, 920 };
        r2.anchor.clickPoint = { 1550, 920 };
        const auto p1 = ComputeFlyoutPlacement(r1);
        const auto p2 = ComputeFlyoutPlacement(r2);
        B3_CHECK(p1.windowRect.left != p2.windowRect.left);
    }

    // 4. Hotkey fallback -> tray corner, no pointer.
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1032 };
        req.anchor.source = AnchorSource::HotkeyCorner;
        req.widthPx = 416;
        req.desiredHeightPx = 380;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.pointerSide == PointerSide::None);
        B3_CHECK(res.windowRect.right == req.workAreaRect.right - req.edgeMarginPx);
        B3_CHECK(res.windowRect.bottom == req.workAreaRect.bottom - req.edgeMarginPx);
    }

    // 5. Negative monitor coordinates (secondary monitor left of primary).
    {
        PlacementRequest req;
        req.monitorRect = { -1920, 0, 0, 1080 };
        req.workAreaRect = { -1920, 0, 0, 1032 };
        req.anchor.source = AnchorSource::ClickPoint;
        req.anchor.clickPoint = { -1850, 1050 };
        req.widthPx = 416;
        req.desiredHeightPx = 400;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.clamped);
        B3_CHECK(res.windowRect.left >= -1920 + req.edgeMarginPx);
        B3_CHECK(res.windowRect.right <= 0 - req.edgeMarginPx);
        B3_CHECK(res.windowRect.top >= req.edgeMarginPx);
        B3_CHECK(res.windowRect.bottom <= 1032 - req.edgeMarginPx);
    }

    // 6. Top, Left, Right taskbar edges.
    {
        PlacementRequest topReq;
        topReq.monitorRect = { 0, 0, 1920, 1080 };
        topReq.workAreaRect = { 0, 48, 1920, 1080 };
        topReq.anchor.source = AnchorSource::ClickPoint;
        topReq.anchor.clickPoint = { 1700, 24 };
        topReq.anchor.taskbarEdge = TaskbarEdge::AutoHideOrUnknown;
        const auto topRes = ComputeFlyoutPlacement(topReq);
        B3_CHECK(topRes.resolvedEdge == TaskbarEdge::Top);
        B3_CHECK(topRes.pointerSide == PointerSide::Top);
        B3_CHECK(topRes.windowRect.top >= 48 + topReq.edgeMarginPx);
        B3_CHECK(topRes.slideOffsetY < 0);

        PlacementRequest leftReq;
        leftReq.monitorRect = { 0, 0, 1920, 1080 };
        leftReq.workAreaRect = { 60, 0, 1920, 1080 };
        leftReq.anchor.source = AnchorSource::ClickPoint;
        leftReq.anchor.clickPoint = { 30, 900 };
        leftReq.anchor.taskbarEdge = TaskbarEdge::AutoHideOrUnknown;
        const auto leftRes = ComputeFlyoutPlacement(leftReq);
        B3_CHECK(leftRes.resolvedEdge == TaskbarEdge::Left);
        B3_CHECK(leftRes.pointerSide == PointerSide::Left);
        B3_CHECK(leftRes.windowRect.left >= 60 + leftReq.edgeMarginPx);
        B3_CHECK(leftRes.slideOffsetX < 0);

        PlacementRequest rightReq;
        rightReq.monitorRect = { 0, 0, 1920, 1080 };
        rightReq.workAreaRect = { 0, 0, 1860, 1080 };
        rightReq.anchor.source = AnchorSource::ClickPoint;
        rightReq.anchor.clickPoint = { 1890, 900 };
        rightReq.anchor.taskbarEdge = TaskbarEdge::AutoHideOrUnknown;
        const auto rightRes = ComputeFlyoutPlacement(rightReq);
        B3_CHECK(rightRes.resolvedEdge == TaskbarEdge::Right);
        B3_CHECK(rightRes.pointerSide == PointerSide::Right);
        B3_CHECK(rightRes.windowRect.right <= 1860 - rightReq.edgeMarginPx);
        B3_CHECK(rightRes.slideOffsetX > 0);
    }

    // 7. Auto-hide taskbar (work area == monitor rect).
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1080 };
        req.anchor.source = AnchorSource::ClickPoint;
        req.anchor.taskbarEdge = TaskbarEdge::AutoHideOrUnknown;
        req.anchor.clickPoint = { 1700, 1070 };
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.resolvedEdge == TaskbarEdge::Bottom);
        B3_CHECK(res.windowRect.bottom <= 1080 - req.edgeMarginPx);
    }

    // 8. DPI scaling matrix (100%, 125%, 150%, 175%, 200%).
    for (int dpi : { 96, 120, 144, 168, 192 }) {
        const float scale = static_cast<float>(dpi) / 96.0f;
        PlacementRequest req;
        req.monitorRect = { 0, 0, 2560, 1440 };
        req.workAreaRect = { 0, 0, 2560, 1380 };
        req.widthPx = static_cast<int>(std::lround(416.0f * scale));
        req.desiredHeightPx = static_cast<int>(std::lround(520.0f * scale));
        req.anchor.source = AnchorSource::HotkeyCorner;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.windowRect.Width() == req.widthPx);
        B3_CHECK(res.windowRect.bottom <= req.workAreaRect.bottom - req.edgeMarginPx);
    }

    // 9. Icon rect validation rejects absurd/empty rects.
    B3_CHECK(!IsValidIconRect({ 0, 0, 0, 0 }, { 0, 0, 1920, 1080 }));
    B3_CHECK(!IsValidIconRect({ 0, 0, 800, 800 }, { 0, 0, 1920, 1080 }));
    B3_CHECK(!IsValidIconRect({ 5000, 5000, 5024, 5024 }, { 0, 0, 1920, 1080 }));
    B3_CHECK(IsValidIconRect({ 1700, 1040, 1724, 1064 }, { 0, 0, 1920, 1080 }));

    // 10. Pointer stays clear of rounded corners even when clamped to edge.
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1032 };
        req.anchor.source = AnchorSource::ClickPoint;
        req.anchor.clickPoint = { 1915, 1050 };
        req.widthPx = 416;
        req.cornerRadiusPx = 14;
        req.pointerHalfWidthPx = 8;
        const auto res = ComputeFlyoutPlacement(req);
        B3_CHECK(res.clamped);
        B3_CHECK(res.pointerOffsetPx <= res.windowRect.Width() - (req.cornerRadiusPx + req.pointerHalfWidthPx + 2));
    }

    // 11. Height preservation / anchor stability across navigation resize.
    {
        PlacementRequest smallReq, tallReq;
        smallReq.monitorRect = tallReq.monitorRect = { 0, 0, 1920, 1080 };
        smallReq.workAreaRect = tallReq.workAreaRect = { 0, 0, 1920, 1032 };
        smallReq.anchor.source = tallReq.anchor.source = AnchorSource::TrayIconRect;
        smallReq.anchor.hasExplicitRect = tallReq.anchor.hasExplicitRect = true;
        smallReq.anchor.iconRect = tallReq.anchor.iconRect = { 1700, 1040, 1732, 1072 };
        smallReq.desiredHeightPx = 300;
        tallReq.desiredHeightPx = 560;
        const auto sRes = ComputeFlyoutPlacement(smallReq);
        const auto tRes = ComputeFlyoutPlacement(tallReq);
        B3_CHECK(sRes.windowRect.bottom == tRes.windowRect.bottom); // Bottom edge stays anchored!
        B3_CHECK(sRes.windowRect.left == tRes.windowRect.left);     // Horizontal position never jumps!
    }
}

void TestSearchAndRanking() {
    using namespace PortPeekCore;

    std::vector<SearchableService> rows = {
        { L"k1", L"OSS Discovery", L"OSS Discovery", L"", L"node.exe", L"Node.js", L"Astro", L"OSS Docs", L"http", L"tcp", L"web dev development", L"tcp 127.0.0.1", L"HTTP confirmed (200)", 4321, 8420, true, false, true },
        { L"k2", L"Ephe", L"Ephe", L"", L"node.exe", L"Node.js", L"Vite", L"Ephe App", L"http", L"tcp", L"web dev development", L"tcp 0.0.0.0", L"HTTP confirmed (200)", 5173, 12940, true, true, true },
        { L"k3", L"Local API", L"Local API", L"Billing API", L"python.exe", L"Python", L"FastAPI", L"Swagger", L"http", L"tcp", L"api server", L"tcp 0.0.0.0", L"Unverified", 8000, 15216, true, false, false },
        { L"k4", L"PostgreSQL", L"PostgreSQL", L"", L"postgres.exe", L"PostgreSQL", L"", L"", L"", L"tcp", L"database db", L"tcp 127.0.0.1", L"Unverified", 5432, 4120, false, false, false },
        { L"k5", L"mDNS", L"mDNS", L"", L"svchost.exe", L"", L"", L"", L"", L"udp", L"windows system service", L"udp 0.0.0.0", L"Unverified", 5353, 2100, false, false, false }
    };

    // Exact port ranks first
    {
        auto m = SearchServices(rows, ParseSearchQuery(L"4321"));
        B3_CHECK(!m.empty() && rows[m[0].index].port == 4321);
    }
    // Leading colon port search
    {
        auto m = SearchServices(rows, ParseSearchQuery(L":5173"));
        B3_CHECK(m.size() == 1 && rows[m[0].index].port == 5173);
    }
    // Structured filters
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"port:8000")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"pid:12940")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"process:python")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"framework:vite")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"type:database")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"protocol:udp")).size() == 1);
    B3_CHECK(SearchServices(rows, ParseSearchQuery(L"status:verified")).size() == 2);
    // Multi-token filter
    {
        auto m = SearchServices(rows, ParseSearchQuery(L"node astro"));
        B3_CHECK(m.size() == 1 && rows[m[0].index].port == 4321);
    }
    // Case-insensitive alias match
    {
        auto m = SearchServices(rows, ParseSearchQuery(L"billing"));
        B3_CHECK(m.size() == 1 && rows[m[0].index].port == 8000);
    }
    // Fuzzy match
    {
        auto m = SearchServices(rows, ParseSearchQuery(L"dsvry"));
        B3_CHECK(!m.empty() && rows[m[0].index].port == 4321);
    }
    // Command mode '>'
    {
        auto q = ParseSearchQuery(L"> radar");
        B3_CHECK(q.isCommandMode);
        B3_CHECK(q.commandText == L"radar");
        const auto cmds = BuildGlobalCommands(true, true);
        std::vector<SearchableCommand> sc;
        for (const auto& c : cmds) sc.push_back({ c.stableId, c.label, c.disabledReason, c.searchTerms });
        auto hits = SearchCommands(sc, q.commandText);
        B3_CHECK(!hits.empty() && cmds[hits[0].index].id == ActionId::CmdToolchainRadar);
    }
    // Scale benchmark: 1,000 synthetic services (< 50 ms budget)
    {
        std::vector<SearchableService> thousand;
        thousand.reserve(1000);
        for (int i = 0; i < 1000; ++i) {
            thousand.push_back({
                L"k" + std::to_wstring(i),
                L"Project-" + std::to_wstring(i),
                L"Project-" + std::to_wstring(i),
                L"",
                (i % 2 == 0) ? L"node.exe" : L"python.exe",
                (i % 2 == 0) ? L"Node.js" : L"Python",
                (i % 3 == 0) ? L"Vite" : L"FastAPI",
                L"Dashboard",
                L"http", L"tcp", L"web dev", L"tcp 127.0.0.1", L"Unverified",
                static_cast<uint16_t>(10000 + i), static_cast<uint32_t>(5000 + i), true, false, (i % 5 == 0)
            });
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto hits = SearchServices(thousand, ParseSearchQuery(L"framework:vite Project-99"));
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        B3_CHECK(!hits.empty());
        B3_CHECK(ms < 50.0);
    }
}

void TestActionRegistry() {
    using namespace PortPeekCore;

    auto hasAction = [](const std::vector<ActionDefinition>& list, ActionId id) {
        for (const auto& a : list) if (a.id == id) return true;
        return false;
    };
    auto findAction = [](const std::vector<ActionDefinition>& list, ActionId id) -> const ActionDefinition* {
        for (const auto& a : list) if (a.id == id) return &a;
        return nullptr;
    };

    // 1. Web dev service on wildcard with verified docs and stable identity
    {
        ServiceActionCapabilities c;
        c.port = 8000; c.pid = 100; c.hasWebUrl = true; c.canVerifyHttp = true;
        c.hasVerifiedDocs = true; c.hasLanUrl = true; c.hasExecutablePath = true;
        c.hasProjectFolder = true; c.hasStableIdentity = true;
        auto list = BuildServiceActions(c);
        B3_CHECK(hasAction(list, ActionId::OpenInBrowser));
        B3_CHECK(hasAction(list, ActionId::OpenApiDocs));
        B3_CHECK(hasAction(list, ActionId::CopyLanUrl));
        B3_CHECK(hasAction(list, ActionId::TestOnPhone));
        B3_CHECK(findAction(list, ActionId::ReviewStop)->isDestructive);
        B3_CHECK(findAction(list, ActionId::ReviewStop)->requiresConfirmation);
        B3_CHECK(findAction(list, ActionId::ReviewStop)->enabled);
        B3_CHECK(list.back().id == ActionId::ReviewStop); // Destructive separated at bottom!
    }

    // 2. UDP binding: NO web actions, NO stop action, NO phone QR
    {
        ServiceActionCapabilities c;
        c.port = 5353; c.pid = 200; c.isUdp = true; c.hasWebUrl = true; c.hasLanUrl = true;
        auto list = BuildServiceActions(c);
        B3_CHECK(!hasAction(list, ActionId::OpenInBrowser));
        B3_CHECK(!hasAction(list, ActionId::CopyUrl));
        B3_CHECK(!hasAction(list, ActionId::TestOnPhone));
        B3_CHECK(!hasAction(list, ActionId::PublicTunnel));
        B3_CHECK(!hasAction(list, ActionId::ReviewStop));
        B3_CHECK(hasAction(list, ActionId::CopyPort));
        B3_CHECK(hasAction(list, ActionId::ServiceDetails));
    }

    // 3. Database service: NO web actions
    {
        ServiceActionCapabilities c;
        c.port = 5432; c.pid = 300; c.isDatabase = true; c.hasWebUrl = true; c.hasStableIdentity = true;
        auto list = BuildServiceActions(c);
        B3_CHECK(!hasAction(list, ActionId::OpenInBrowser));
        B3_CHECK(!hasAction(list, ActionId::OpenMobileCanvas));
        B3_CHECK(!hasAction(list, ActionId::TestOnPhone));
        B3_CHECK(hasAction(list, ActionId::ReviewStop));
    }

    // 4. Loopback-only web service: TestOnPhone disabled with honest reason
    {
        ServiceActionCapabilities c;
        c.port = 4321; c.pid = 400; c.hasWebUrl = true; c.hasLanUrl = false; c.hasStableIdentity = true;
        auto list = BuildServiceActions(c);
        const auto* phone = findAction(list, ActionId::TestOnPhone);
        B3_CHECK(phone != nullptr && !phone->enabled && !phone->disabledReason.empty());
    }

    // 5. Missing stable identity: ReviewStop disabled
    {
        ServiceActionCapabilities c;
        c.port = 3000; c.pid = 500; c.hasWebUrl = true; c.hasStableIdentity = false;
        auto list = BuildServiceActions(c);
        const auto* stop = findAction(list, ActionId::ReviewStop);
        B3_CHECK(stop != nullptr && !stop->enabled);
    }

    // 6. Discovery error disables open/copy URL
    {
        ServiceActionCapabilities c;
        c.port = 3000; c.pid = 600; c.hasWebUrl = true; c.discoveryError = true;
        auto list = BuildServiceActions(c);
        B3_CHECK(!findAction(list, ActionId::OpenInBrowser)->enabled);
        B3_CHECK(!findAction(list, ActionId::CopyUrl)->enabled);
    }
}

void TestPinStore() {
    using namespace PortPeekCore;

    PinStore store;
    PinMatchInput appA;
    appA.port = 5173;
    appA.projectFolder = L"C:\\Projects\\AppA";
    appA.processName = L"node.exe";
    appA.displayName = L"App A";

    // Different app reusing the SAME port 5173 must NOT match pin for App A!
    PinMatchInput appB;
    appB.port = 5173;
    appB.projectFolder = L"C:\\Projects\\AppB";
    appB.processName = L"node.exe";
    appB.displayName = L"App B";

    B3_CHECK(store.TogglePin(appA));
    B3_CHECK(store.IsPinned(appA));
    B3_CHECK(!store.IsPinned(appB));

    // Serialization round-trip preserves pin without PID.
    const std::wstring saved = store.Serialize();
    B3_CHECK(saved.find(L"v1\n") == 0);
    PinStore loaded;
    B3_CHECK(loaded.Deserialize(saved) == 1);
    B3_CHECK(loaded.IsPinned(appA));
    B3_CHECK(!loaded.IsPinned(appB));

    // Corrupt / malformed config handled safely without crashing.
    PinStore bad;
    B3_CHECK(bad.Deserialize(L"garbage\tcontent\n12345") == 0);
    B3_CHECK(bad.Deserialize(L"v1\nincomplete\trow\n") == 0);
    B3_CHECK(bad.Deserialize(L"v1\nid\tName\tC:\\x\tnode.exe\tVite\t99999\ttcp\n") == 0);

    // Toggle off unpins.
    B3_CHECK(!loaded.TogglePin(appA));
    B3_CHECK(!loaded.IsPinned(appA));
}

void TestNavigationAndAnimations() {
    using namespace PortPeekCore;

    NavigationStack nav;
    B3_CHECK(nav.CurrentPanel() == PanelId::Main);
    B3_CHECK(nav.ResolveEscape(false) == EscapeAction::DismissFlyout);
    B3_CHECK(nav.ResolveEscape(true) == EscapeAction::ClearSearch);

    NavSnapshot leaving;
    leaving.panel = PanelId::Main;
    leaving.searchQuery = L"vite";
    leaving.selectedServiceKey = L"svc-1";
    leaving.scrollY = 120;
    leaving.focusIndex = 3;
    nav.Push(PanelId::ServiceDetails, leaving);
    B3_CHECK(nav.ResolveEscape(true) == EscapeAction::NavigateBack);

    NavSnapshot ctxLeave = nav.Current();
    nav.Push(PanelId::ContextualActions, ctxLeave);
    B3_CHECK(nav.ResolveEscape(false) == EscapeAction::ClosePopup);

    NavSnapshot restored;
    B3_CHECK(nav.Pop(restored));
    B3_CHECK(nav.CurrentPanel() == PanelId::ServiceDetails);
    B3_CHECK(nav.Pop(restored));
    B3_CHECK(restored.panel == PanelId::Main);
    B3_CHECK(restored.searchQuery == L"vite");
    B3_CHECK(restored.selectedServiceKey == L"svc-1");
    B3_CHECK(restored.scrollY == 120);
    B3_CHECK(restored.focusIndex == 3);

    // Animations: elapsed-time, interruptible, reduced-motion aware.
    AnimatedScalar anim;
    anim.Snap(0.0);
    anim.AnimateTo(1.0, 0.0, 160.0, EasingCurve::EaseOutCubic, false);
    B3_CHECK(anim.active);
    B3_CHECK(anim.Step(80.0));
    B3_CHECK(anim.current > 0.5 && anim.current < 1.0); // EaseOutCubic > linear midpoint
    // Interrupt mid-flight
    anim.AnimateTo(0.0, 80.0, 100.0, EasingCurve::EaseInCubic, false);
    B3_CHECK(anim.active);
    B3_CHECK(!anim.Step(200.0));
    B3_CHECK(std::fabs(anim.current - 0.0) < 0.001);

    // Reduced motion snaps immediately
    anim.AnimateTo(1.0, 300.0, 160.0, EasingCurve::EaseOutCubic, true);
    B3_CHECK(!anim.active);
    B3_CHECK(std::fabs(anim.current - 1.0) < 0.001);

    // Inline feedback fade/expiry
    InlineFeedback fb;
    fb.Show(FeedbackTone::Success, L"Copied", 100.0, 1000.0);
    B3_CHECK(fb.IsActive(200.0));
    B3_CHECK(fb.Opacity(500.0, false) > 0.99);
    B3_CHECK(!fb.IsActive(1200.0));
    B3_CHECK(fb.Opacity(1200.0, false) == 0.0);
}

void TestContrastTokens() {
    using namespace PortPeekUi;
    const auto dark = GetDarkPalette();
    const auto light = GetLightPalette();

    // Primary text >= 7:1, secondary text >= 4.5:1 (WCAG AA)
    B3_CHECK(ComputeContrastRatio(dark.textPrimary, dark.background) >= 10.0f);
    B3_CHECK(ComputeContrastRatio(dark.textSecondary, dark.background) >= 4.5f);
    B3_CHECK(ComputeContrastRatio(light.textPrimary, light.background) >= 10.0f);
    B3_CHECK(ComputeContrastRatio(light.textSecondary, light.background) >= 4.5f);
}

} // namespace

int RunBatch3Tests() {
    g_b3Checks = 0;
    g_b3Failures = 0;

    std::wcout << L"\n============================================================\n";
    std::wcout << L"  Batch 3 (Phases 4–6) Presentation & Interaction Suite\n";
    std::wcout << L"============================================================\n";

    TestPlacementMatrix();
    TestSearchAndRanking();
    TestActionRegistry();
    TestPinStore();
    TestNavigationAndAnimations();
    TestContrastTokens();

    std::wcout << L"[Batch 3] " << g_b3Checks << L" checks, " << g_b3Failures << L" failures\n";
    return g_b3Failures == 0 ? 0 : 1;
}
