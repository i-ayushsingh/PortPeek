#include "batch6_tests.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "config.h"
#include "core/dev_history.h"
#include "core/editor_integration.h"
#include "core/free_port.h"
#include "core/port_watch.h"
#include "core/search_and_actions.h"
#include "core/service_share.h"
#include "core/tunnel_policy.h"
#include "core/user_preferences.h"
#include "free_port_win32.h"
#include "tunnel.h"
#include "ui/design_tokens.h"

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const wchar_t* label) {
    if (cond) ++g_pass;
    else {
        ++g_fail;
        std::wcerr << L"  [FAIL] Batch6: " << label << std::endl;
    }
}

class FakeBindChecker : public PortPeekCore::ILocalPortBindChecker {
public:
    std::map<std::uint16_t, PortPeekCore::PortAvailability> map;
    PortPeekCore::PortAvailability fallback = PortPeekCore::PortAvailability::AvailableAtCheckTime;
    int calls = 0;
    PortPeekCore::PortAvailability CheckTcpBind(const std::wstring&, std::uint16_t port) override {
        ++calls;
        auto it = map.find(port);
        return (it != map.end()) ? it->second : fallback;
    }
};

void TestFreePortFinder() {
    using namespace PortPeekCore;
    FakeBindChecker fake;
    fake.map[3000] = PortAvailability::Occupied;
    fake.map[3001] = PortAvailability::Occupied;
    fake.map[3002] = PortAvailability::AccessDenied;

    auto inv0 = QueryFreePort(0, L"127.0.0.1", fake);
    Check(inv0.requested.status == PortAvailability::InvalidPort, L"Port 0 invalid");
    auto invHi = QueryFreePort(70000, L"127.0.0.1", fake);
    Check(invHi.requested.status == PortAvailability::InvalidPort, L"Port >65535 invalid");

    auto occ = QueryFreePort(3000, L"127.0.0.1", fake, L"node.exe", 3, 16);
    Check(occ.requested.status == PortAvailability::Occupied, L"3000 reported Occupied");
    Check(occ.requested.ownerHint == L"node.exe", L"Owner hint preserved");
    Check(occ.alternatives.size() == 3 && occ.alternatives[0].port == 3003, L"Skipped occupied/denied to find 3003..3005");

    // Near boundary 65535 searches downward cleanly
    fake.map.clear();
    fake.map[65535] = PortAvailability::ReservedOrExcluded;
    auto edge = QueryFreePort(65535, L"127.0.0.1", fake, L"", 3, 10);
    Check(edge.requested.status == PortAvailability::ReservedOrExcluded, L"Reserved status reported");
    Check(edge.alternatives.size() == 3 && edge.alternatives[0].port == 65534, L"Boundary wraps downward safely");

    // Unsupported binding
    FakeBindChecker unsup;
    unsup.fallback = PortAvailability::UnsupportedBinding;
    auto u = QueryFreePort(4000, L"bad-addr", unsup, L"", 2, 4);
    Check(u.requested.status == PortAvailability::UnsupportedBinding && u.alternatives.empty(),
          L"Unsupported binding stops cleanly");

    // Live Win32 ephemeral bind check + immediate socket release
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    if (s != INVALID_SOCKET && bind(s, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) == 0 && listen(s, 1) == 0) {
        int len = sizeof(sa);
        getsockname(s, reinterpret_cast<sockaddr*>(&sa), &len);
        const std::uint16_t boundPort = ntohs(sa.sin_port);
        PortPeekPlatform::Win32LocalPortBindChecker real;
        Check(real.CheckTcpBind(L"127.0.0.1", boundPort) == PortAvailability::Occupied,
              L"Live Win32 checker detects occupied loopback port");
        closesocket(s);
        Check(real.CheckTcpBind(L"127.0.0.1", boundPort) == PortAvailability::AvailableAtCheckTime,
              L"Live Win32 checker sees released port available immediately");
        // Call twice to prove temporary test socket was released immediately!
        Check(real.CheckTcpBind(L"127.0.0.1", boundPort) == PortAvailability::AvailableAtCheckTime,
              L"Temporary socket released immediately after check");
    } else if (s != INVALID_SOCKET) {
        closesocket(s);
    }
}

void TestPortWatch() {
    using namespace PortPeekCore;
    PortWatchManager wm;
    const auto idAvail = wm.AddWatch(5173, false, WatchEventKind::BecomesAvailable, false);
    const auto idOcc = wm.AddWatch(8000, false, WatchEventKind::BecomesOccupied, true);
    const auto idOwner = wm.AddWatch(3000, false, WatchEventKind::OwnerChanges, false);
    Check(idAvail && idOcc && idOwner, L"Watches added");

    // Initial evaluation establishes baseline silently (no spam!)
    std::vector<WatchSnapshotEntry> s1 = {
        { 5173, false, 100, 1000, L"Vite" },
        { 3000, false, 200, 2000, L"Next" }
    };
    Check(wm.Evaluate(s1, false, 10000, 60000).empty(), L"Initial baseline produces zero notification spam");

    // Partial/failed discovery snapshot MUST NOT trigger BecomesAvailable!
    Check(wm.Evaluate({}, true, 15000, 60000).empty(), L"Partial snapshot ignored safely");

    // Transition: 5173 gone, 8000 occupied (one-time!), 3000 owner replaced (PID reuse/ct change)
    std::vector<WatchSnapshotEntry> s2 = {
        { 8000, false, 300, 3000, L"FastAPI" },
        { 3000, false, 200, 9999, L"NewApp" }
    };
    const auto notes = wm.Evaluate(s2, false, 20000, 60000);
    Check(notes.size() == 3, L"All 3 watch events fired accurately");
    bool sawOneTimeExpired = false;
    bool honestWord = false;
    for (const auto& n : notes) {
        if (n.watchId == idOcc && n.expiredAfterFire) sawOneTimeExpired = true;
        if (n.watchId == idAvail && n.body.find(L"not guaranteed") != std::wstring::npos) honestWord = true;
    }
    Check(sawOneTimeExpired, L"One-time watch auto-expired after event");
    Check(honestWord, L"Available notification uses honest non-guaranteed wording");

    // Cooldown suppresses rapid duplicate notifications
    std::vector<WatchSnapshotEntry> s3 = { { 5173, false, 101, 1001, L"Vite" } };
    wm.Evaluate(s3, false, 25000, 60000);
    Check(wm.Evaluate({}, false, 30000, 60000).empty(), L"Cooldown suppresses rapid restart spam");

    // Pause/resume
    Check(wm.SetPaused(idAvail, true), L"Watch paused");
    const std::wstring ser = wm.Serialize();
    PortWatchManager wm2;
    Check(wm2.Deserialize(ser) == 2, L"Persistent non-expired watches restored (expired one-time omitted)");
    Check(wm2.Rules()[0].paused, L"Paused state persisted");
}

void TestDevHistory() {
    using namespace PortPeekCore;
    DevHistoryStore hs;
    Check(!hs.IsEnabled(), L"History disabled by default");
    hs.RecordObservation(L"k1", L"SecretApp?token=abc", 4321, L"Astro", 1000000);
    Check(hs.Entries().empty(), L"Disabled history records nothing");

    hs.SetEnabled(true);
    hs.SetRetention(5, 7);
    hs.RecordObservation(L"k1", L"Docs?token=secret", 4321, L"Astro", 1000000);
    Check(hs.Entries().size() == 1, L"Enabled history records dev service");
    Check(hs.Entries()[0].friendlyName == L"Docs", L"Query/token stripped from history name");

    // Dedupe
    hs.RecordObservation(L"k1", L"Docs", 4321, L"Astro", 1000100);
    Check(hs.Entries().size() == 1, L"Duplicate observation deduplicated");

    // Age expiry (8 days old removed on prune)
    hs.RecordObservation(L"old", L"OldApp", 5000, L"Vite", 1000000 - (8 * 86400));
    hs.PruneExpired(1000100);
    Check(hs.Entries().size() == 1, L"Expired >7d entry pruned automatically");

    // Retention cap (5 max)
    for (int i = 0; i < 8; ++i) {
        hs.RecordObservation(L"r" + std::to_wstring(i), L"Proj" + std::to_wstring(i),
                             static_cast<uint16_t>(3000 + i), L"Node", 1000200 + i);
    }
    Check(hs.Entries().size() == 5, L"History capped at retention limit 5");
    Check(hs.Search(L"Proj7").size() == 1, L"History search works");

    // Persistence round-trip + clear
    const std::wstring ser = hs.Serialize();
    DevHistoryStore hs2;
    Check(hs2.Deserialize(ser, 1000300) == 5, L"History persistence round-trip");
    hs2.Clear();
    Check(hs2.Entries().empty(), L"History cleared completely");
}

void TestEditorAndQuickShare() {
    using namespace PortPeekCore;
    std::wstring reason;
    Check(IsValidWorkspacePath(L"C:\\Projects\\My App (v2) - café", reason),
          L"Unicode, spaces, and parentheses accepted in workspace path");
    Check(!IsValidWorkspacePath(L"", reason), L"Empty workspace rejected");
    Check(!IsValidWorkspacePath(L"relative\\dir", reason), L"Relative workspace rejected");
    Check(!IsValidWorkspacePath(L"C:\\Bad\"Path&cmd", reason), L"Shell metacharacters rejected");
    Check(QuoteProcessPathArgument(L"C:\\My App\\") == L"\"C:\\My App\"",
          L"Trailing backslash safely stripped before quoting");
    Check(BuildTerminalArguments(L"wt.exe", L"C:\\My App") == L"-d \"C:\\My App\"",
          L"Windows Terminal uses -d without injecting commands");

    QuickShareDetailsInput web;
    web.displayName = L"OSS Discovery";
    web.localUrl = L"http://localhost:4321?secret=1";
    web.framework = L"Astro";
    web.runtime = L"Node.js";
    web.port = 4321;
    web.isWebEligible = true;
    web.verificationStatus = L"HTTP verified";
    const std::wstring wTxt = FormatQuickShareDetails(web);
    Check(wTxt.find(L"URL: http://localhost:4321\n") != std::wstring::npos, L"Query stripped from Quick Share URL");
    Check(wTxt.find(L"secret") == std::wstring::npos, L"No token leaked in Quick Share");

    QuickShareDetailsInput db;
    db.displayName = L"PostgreSQL";
    db.transport = L"TCP";
    db.port = 5432;
    db.isWebEligible = false;
    const std::wstring dTxt = FormatQuickShareDetails(db);
    Check(dTxt.find(L"URL:") == std::wstring::npos && dTxt.find(L"Protocol: TCP") != std::wstring::npos,
          L"Non-web service has no fake HTTP URL");
}

void TestPreferencesPaletteAndImportExport() {
    using namespace PortPeekCore;

    // 1. Enhanced command palette
    const auto cmds = BuildGlobalCommands(true, true);
    std::vector<SearchableCommand> sc;
    for (const auto& c : cmds) sc.push_back({ c.stableId, c.label, c.disabledReason, c.searchTerms });
    Check(!SearchCommands(sc, L"free").empty(), L"> free command found");
    Check(!SearchCommands(sc, L"watch").empty(), L"> watch command found");
    Check(!SearchCommands(sc, L"history").empty(), L"> history command found");
    Check(!SearchCommands(sc, L"shortcuts").empty(), L"> shortcuts command found");
    Check(!SearchCommands(sc, L"oled").empty(), L"> oled command found");
    Check(!SearchCommands(sc, L"export").empty(), L"> export command found");
    Check(!SearchCommands(sc, L"import").empty(), L"> import command found");
    Check(!SearchCommands(sc, L"reset").empty(), L"> reset command found");

    // 2. OLED palette readability & density/accent
    const auto oled = PortPeekUi::GetOledBlackPalette();
    Check(PortPeekUi::ComputeContrastRatio(oled.textPrimary, oled.background) >= 12.0f,
          L"OLED primary text contrast >= 12:1");
    Check(PortPeekUi::ComputeContrastRatio(oled.textSecondary, oled.background) >= 6.0f,
          L"OLED secondary text contrast >= 6:1");
    Check(PortPeekUi::GetDensityMetrics(DensityMode::Compact).serviceRowHeight <
          PortPeekUi::GetDensityMetrics(DensityMode::Comfortable).serviceRowHeight,
          L"Compact density reduces row height");

    // 3. Shortcut validation
    std::wstring scErr;
    Check(ValidateShortcutBinding(DefaultFlyoutShortcut(), scErr), L"Default Win+Alt+P valid");
    Check(!ValidateShortcutBinding({ 0, 'A', true }, scErr), L"Bare key rejected");
    Check(!ValidateShortcutBinding({ kModShift, 'A', true }, scErr), L"Shift-only rejected");
    Check(!ValidateShortcutBinding({ kModCtrl, 'C', true }, scErr), L"Single-modifier Ctrl+C rejected");

    // 4. Exclusions presentation-only
    std::vector<ExclusionRule> ex = {
        { ExclusionKind::Application, L"steam.exe", 0 },
        { ExclusionKind::Port, L"", 5353 }
    };
    Check(IsExcludedFromPresentation(ex, L"Steam.exe", 9999), L"Case-insensitive app exclusion matches");
    Check(IsExcludedFromPresentation(ex, L"other.exe", 5353), L"Port exclusion matches");
    Check(!IsExcludedFromPresentation(ex, L"node.exe", 3000), L"Unmatched dev server visible");

    // 5. Import / Export round-trip & hostile input validation
    UserPreferences p;
    p.theme = ThemeModeEx::OledBlack;
    p.density = DensityMode::Compact;
    p.accent = AccentPreset::Blue;
    p.refreshPreset = RefreshPreset::Responsive;
    p.sortOrder = ServiceSortOrder::PortNumber;
    p.historyEnabled = true;
    p.historyMaxEntries = 30;
    const std::string exported = ExportPreferencesJson(p);
    const auto imp = ImportPreferencesJson(exported, UserPreferences{});
    Check(imp.valid, L"Exported settings JSON imports cleanly");
    Check(imp.prefs.theme == ThemeModeEx::OledBlack && imp.prefs.density == DensityMode::Compact &&
          imp.prefs.accent == AccentPreset::Blue && imp.prefs.refreshPreset == RefreshPreset::Responsive &&
          imp.prefs.historyMaxEntries == 30,
          L"All imported preferences preserved");

    Check(!ImportPreferencesJson("{bad json", p).valid, L"Malformed JSON rejected");
    Check(!ImportPreferencesJson(R"({"theme":1})", p).valid, L"Missing schemaVersion rejected");
    Check(!ImportPreferencesJson(R"({"schemaVersion":99,"theme":1})", p).valid, L"Newer schemaVersion rejected");
    Check(!ImportPreferencesJson(R"({"schemaVersion":2,"theme":99})", p).valid, L"Out-of-range theme rejected");
    Check(!ImportPreferencesJson(std::string(kMaxSettingsImportBytes + 10, ' '), p).valid, L"Oversized JSON rejected");

    // Hostile unknown executable field ignored safely
    const auto hostile = ImportPreferencesJson(R"({"schemaVersion":2,"theme":1,"customExe":"C:\\evil.exe","token":"secret"})", UserPreferences{});
    Check(hostile.valid && hostile.prefs.preferredEditorId.empty(), L"Unknown/sensitive fields safely ignored");

    // 6. Scoped registry persistence & reset test
    const std::wstring regRoot = L"Software\\PortPeekTests\\B6_" + std::to_wstring(GetCurrentProcessId());
    ConfigManager::SetRegistryKeysForTesting(regRoot + L"\\Cfg", regRoot + L"\\Run");
    Check(ConfigManager::SaveUserPreferences(p), L"SaveUserPreferences succeeded in isolated registry");
    const auto loaded = ConfigManager::LoadUserPreferences();
    Check(loaded.theme == ThemeModeEx::OledBlack && loaded.density == DensityMode::Compact,
          L"Preferences persisted across reload");
    Check(ConfigManager::ResetUserPreferencesToDefaults(false, false), L"Reset preferences succeeded");
    Check(ConfigManager::LoadUserPreferences().theme == ThemeModeEx::FollowWindows,
          L"Reset restored default theme");
    ConfigManager::SetRegistryKeysForTesting(L"", L"");
    RegDeleteTreeW(HKEY_CURRENT_USER, regRoot.c_str());

    // 7. Carry-forward: production StartTunnel refuses missing revalidateBeforeLaunch!
    TunnelManager::StartRequest noReval;
    noReval.port = 4321;
    noReval.bindingAddress = L"127.0.0.1";
    noReval.hasWebProtocol = true;
    noReval.explicitConsent = true;
    noReval.serviceKey = L"TCP|4321|127.0.0.1|pid=100|ct=200";
    noReval.expectedPid = 100;
    noReval.expectedCreationTime = 200;
    noReval.approvedDestination = L"http://127.0.0.1:4321";
    // revalidateBeforeLaunch intentionally null!
    std::wstring err;
    Check(!TunnelManager::StartTunnel(noReval, &err) &&
          err.find(L"revalidation") != std::wstring::npos,
          L"Production StartTunnel refuses missing revalidateBeforeLaunch callback");
}

void TestBatch65WiringAndSafety() {
    using namespace PortPeekCore;

    // 1. Shortcut pair validation & isolated RegisterHotKey conflict check
    std::wstring scErr;
    Check(ValidateShortcutPair(DefaultFlyoutShortcut(), DefaultCanvasShortcut(), scErr),
          L"B6.5 default shortcut pair valid");
    Check(!ValidateShortcutPair(DefaultFlyoutShortcut(), DefaultFlyoutShortcut(), scErr),
          L"B6.5 duplicate enabled shortcut pair rejected");
    ShortcutBinding disabledFly = DefaultFlyoutShortcut();
    disabledFly.enabled = false;
    ShortcutBinding sameCanvas = DefaultFlyoutShortcut();
    Check(ValidateShortcutPair(disabledFly, sameCanvas, scErr),
          L"B6.5 disabled shortcut does not conflict with enabled shortcut");

    // Test isolated RegisterHotKey + conflict detection on an owned hidden HWND (never touches user keys)
    HWND hTestA = CreateWindowExW(0, L"STATIC", L"PPB65TestA", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    HWND hTestB = CreateWindowExW(0, L"STATIC", L"PPB65TestB", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (hTestA && hTestB) {
        const UINT testMod = MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT;
        const UINT testVk = VK_F11;
        const BOOL regA = RegisterHotKey(hTestA, 991, testMod, testVk);
        if (regA) {
            const BOOL regB = RegisterHotKey(hTestB, 992, testMod, testVk);
            Check(regB == FALSE, L"B6.5 OS rejects conflicting RegisterHotKey while first owner keeps binding");
            UnregisterHotKey(hTestA, 991);
            const BOOL regAfter = RegisterHotKey(hTestB, 992, testMod, testVk);
            Check(regAfter != FALSE, L"B6.5 freed hotkey registers cleanly on replacement window");
            if (regAfter) UnregisterHotKey(hTestB, 992);
        }
    }
    if (hTestA) DestroyWindow(hTestA);
    if (hTestB) DestroyWindow(hTestB);

    // 2. Global command palette reflects configurable Canvas shortcut
    const auto customCmds = BuildGlobalCommands(true, true, L"Ctrl+Shift+M");
    bool sawCustomShortcut = false;
    for (const auto& c : customCmds) {
        if (c.id == ActionId::OpenMobileCanvas && c.shortcut == L"Ctrl+Shift+M") {
            sawCustomShortcut = true;
            break;
        }
    }
    Check(sawCustomShortcut, L"B6.5 command palette displays custom Canvas shortcut instead of hardcoded Win+Alt+M");

    // 3. Exclusion rule creation, normalization, and duplicate prevention
    std::vector<ExclusionRule> exRules;
    std::wstring exErr;
    Check(AddExclusionRule(exRules, { ExclusionKind::Application, L"\"C:\\Program Files\\Steam\\Steam.exe\"", 0 }, exErr) &&
          exRules.size() == 1 && exRules[0].appName == L"steam.exe",
          L"B6.5 app exclusion strips path/quotes and lowercases basename");
    Check(!AddExclusionRule(exRules, { ExclusionKind::Application, L"STEAM.EXE", 0 }, exErr),
          L"B6.5 duplicate app exclusion rejected");
    Check(AddExclusionRule(exRules, { ExclusionKind::Port, L"", 5353 }, exErr),
          L"B6.5 valid port exclusion added");
    Check(!AddExclusionRule(exRules, { ExclusionKind::Port, L"", 5353 }, exErr),
          L"B6.5 duplicate port exclusion rejected");
    Check(!AddExclusionRule(exRules, { ExclusionKind::Port, L"", 0 }, exErr),
          L"B6.5 port 0 exclusion rejected");

    // 4. Port Watch duplicates, quiet-mode suppression, one-time preservation & multi-events
    PortWatchManager wm;
    const auto w1 = wm.AddWatch(4321, false, WatchEventKind::BecomesAvailable, true);
    const auto wDup = wm.AddWatch(4321, false, WatchEventKind::BecomesAvailable, false);
    const auto w2 = wm.AddWatch(5173, false, WatchEventKind::BecomesOccupied, false);
    Check(w1 > 0 && wDup == 0 && w2 > 0, L"B6.5 watch duplicate prevented while distinct watch allowed");

    // Baseline: 4321 occupied, 5173 free
    (void)wm.Evaluate({ { 4321, false, 100, 10, L"Astro" } }, false, 1000, 120000, false);
    // Quiet mode transition: 4321 exits AND 5173 starts -> suppressed, NO alert, one-time NOT expired!
    const auto quietNotes = wm.Evaluate({ { 5173, false, 200, 20, L"Vite" } }, false, 5000, 120000, true);
    Check(quietNotes.empty(), L"B6.5 quiet mode suppresses delivery");
    bool w1Expired = false;
    for (const auto& r : wm.Rules()) { if (r.id == w1) w1Expired = r.expired; }
    Check(!w1Expired, L"B6.5 one-time watch does not silently expire while delivery suppressed");
    // Quiet mode ends with identical state -> baseline stayed coherent, NO stale spam!
    const auto afterQuiet = wm.Evaluate({ { 5173, false, 200, 20, L"Vite" } }, false, 9000, 120000, false);
    Check(afterQuiet.empty(), L"B6.5 coherent baseline prevents stale spam when quiet mode ends");
    // Simultaneous events: 4321 returns + watch 5173 exits
    const auto w3 = wm.AddWatch(5173, false, WatchEventKind::BecomesAvailable, false);
    const auto w4 = wm.AddWatch(4321, false, WatchEventKind::BecomesOccupied, false);
    (void)wm.Evaluate({ { 5173, false, 200, 20, L"Vite" } }, false, 10000, 120000, false);
    const auto multi = wm.Evaluate({ { 4321, false, 300, 30, L"Astro" } }, false, 20000, 120000, false);
    Check(w3 > 0 && w4 > 0 && multi.size() == 2, L"B6.5 simultaneous watch events all returned (none silently dropped)");

    // 5. History write coalescing (100 identical sweeps -> 1 write!) & privacy sanitization
    DevHistoryStore hs;
    hs.SetEnabled(true);
    int writes = 0;
    const std::wstring sensitiveKey = L"C:\\Users\\Alice\\secret-project\\server.js?token=XYZ#frag";
    const std::wstring sensitiveName = L"https://user:pass@localhost:4321/api?api_key=SECRET";
    for (int i = 0; i < 100; ++i) {
        if (hs.RecordObservation(sensitiveKey, sensitiveName, 4321, L"Vite \u00B7 node.exe", 1000000 + i * 2)) {
            ++writes;
        }
    }
    Check(writes == 1, L"B6.5 100 identical discovery sweeps trigger exactly 1 history write (coalesced)");
    const std::wstring serialized = hs.Serialize();
    Check(serialized.find(L"Users\\Alice") == std::wstring::npos &&
          serialized.find(L"secret-project") == std::wstring::npos &&
          serialized.find(L"token=") == std::wstring::npos &&
          serialized.find(L"api_key=") == std::wstring::npos &&
          serialized.find(L"user:pass") == std::wstring::npos &&
          serialized.find(L"dev-") != std::wstring::npos,
          L"B6.5 serialized history strips private paths, credentials, and query tokens");
    const bool advancedWrite = hs.RecordObservation(sensitiveKey, sensitiveName, 4321, L"Vite \u00B7 node.exe", 1000000 + DevHistoryStore::kTimestampCoalesceSec + 10);
    Check(advancedWrite, L"B6.5 history timestamp advances and writes after coalesce window");

    // 6. Custom accent contrast checks
    const auto dark = PortPeekUi::GetDarkPalette();
    const auto oled = PortPeekUi::GetOledBlackPalette();
    const auto light = PortPeekUi::GetLightPalette();
    Check(PortPeekUi::ComputeContrastRatio(PortPeekUi::ColorRgba::Hex(0x3B82F6), dark.background) > 3.0f &&
          PortPeekUi::ComputeContrastRatio(PortPeekUi::ColorRgba::Hex(0x3B82F6), oled.background) > 3.0f &&
          PortPeekUi::ComputeContrastRatio(PortPeekUi::ColorRgba::Hex(0x1D4ED8), light.background) > 4.5f,
          L"B6.5 accent contrast verified across Dark, OLED, and Light themes");
}

} // namespace

int RunBatch6Tests() {
    g_pass = 0;
    g_fail = 0;
    std::wcout << L"\n[*] Running Batch 6 Verification Suite (Phases 10 & 11)..." << std::endl;
    TestFreePortFinder();
    TestPortWatch();
    TestDevHistory();
    TestEditorAndQuickShare();
    TestPreferencesPaletteAndImportExport();
    TestBatch65WiringAndSafety();
    std::wcout << L"  [SUMMARY] Batch 6: " << g_pass << L" passed, " << g_fail << L" failed." << std::endl;
    return g_fail == 0 ? 0 : 1;
}
