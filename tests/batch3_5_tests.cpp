#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "batch3_5_tests.h"

#include <iostream>
#include <string>
#include <vector>

#include "config.h"
#include "core/background_grouping.h"
#include "core/discovery_engine.h"
#include "core/discovery_model.h"
#include "core/placement.h"
#include "core/stop_policy.h"
#include "platform/win32_discovery_source.h"

namespace {

using namespace PortPeekCore;

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const wchar_t* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::wcerr << L"  [FAIL] " << name << std::endl;
    }
}

ObservedService MakeObs(TransportProtocol trans, AddressFamily fam, const std::wstring& addr,
                        std::uint16_t port, Pid pid, CreationTime ct,
                        const std::wstring& exeName, OwnershipStatus ownership) {
    ObservedService s;
    s.endpoint.transport = trans;
    s.endpoint.addressFamily = fam;
    s.endpoint.address = addr;
    s.endpoint.port = port;
    s.endpoint.bindingType = (trans == TransportProtocol::Udp) ? BindingType::UdpLocalBinding : BindingType::TcpListener;
    s.owner.pid = pid;
    s.owner.creationTime = ct;
    s.owner.name = exeName;
    s.ownership = ownership;
    return s;
}

} // namespace

int RunBatch35Tests() {
    g_pass = 0;
    g_fail = 0;
    std::wcout << L"\n============================================================" << std::endl;
    std::wcout << L" Batch 3.5 Process Identification, Grouping & Polish Tests" << std::endl;
    std::wcout << L"============================================================" << std::endl;

    // 1. Snapshot fallback retains filename while NEVER setting creationTime
    {
        auto s = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"0.0.0.0", 1900, 2180, 0, L"", OwnershipStatus::Inaccessible);
        s.process.snapshotExeName = L"svchost.exe";
        s.process.hasSnapshotOnlyName = true;
        s.process.identityConfidence = IdentityConfidence::ObservedFilename;
        const auto d = FormatObservationDisplayText(s);
        Check(d.title == L"svchost.exe", L"Snapshot fallback uses exe filename as title");
        Check(d.subtitle.find(L"Limited access") != std::wstring::npos, L"Snapshot fallback marks limited access");
        Check(d.isRestricted, L"Snapshot fallback marks restricted flag");
        Check(s.owner.creationTime == 0, L"Snapshot fallback keeps creationTime zero");
        Check(!s.owner.HasStableIdentity(), L"Snapshot-only identity is not stable for termination");
        Check(d.title != L"Unknown process" && d.subtitle != L"Unknown process", L"Never emits Unknown process");
    }

    // 2. Direct process access failure without snapshot name
    {
        auto s = MakeObs(TransportProtocol::Udp, AddressFamily::IPv6, L"::", 2177, 2840, 0, L"", OwnershipStatus::Inaccessible);
        s.process.accessDenied = true;
        const auto d = FormatObservationDisplayText(s);
        Check(d.title == L"Restricted process", L"Restricted process title is honest");
        Check(d.title != d.subtitle, L"Restricted title and subtitle do not duplicate");
        Check(d.subtitle.find(L"2840") != std::wstring::npos, L"Restricted subtitle includes PID");
        Check(ClassifyBackgroundCategory(s) == BackgroundCategory::LimitedAccessProcesses, L"Classifies as LimitedAccessProcesses");
    }

    // 3. Restricted identity remains non-actionable in BuildStopPlan
    {
        StopTarget t;
        t.process.pid = 2840;
        t.process.creationTime = 0; // No verified creation time!
        t.process.name = L"svchost.exe"; // Display-only snapshot name must NOT authorize stop
        t.listeners.push_back({ L"udp", L"IPv6", L"::", 2177, 0 });
        const auto plan = BuildStopPlan({ t }, 99999);
        Check(plan.targets.empty(), L"BuildStopPlan refuses snapshot-only identity without creationTime");
        Check(!plan.refusals.empty(), L"BuildStopPlan records explicit refusal reason");
    }

    // 4. Exited process fallback
    {
        auto s = MakeObs(TransportProtocol::Tcp, AddressFamily::IPv4, L"127.0.0.1", 50000, 7777, 0, L"", OwnershipStatus::ProcessExited);
        const auto d = FormatObservationDisplayText(s);
        Check(d.title == L"Exited process", L"Exited process displays honestly");
        Check(d.confidence == IdentityConfidence::ProcessExited, L"Exited confidence set");
    }

    // 5. Unidentified endpoint (owner PID 0) never collapses unrelated addresses
    {
        auto a = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"127.0.0.1", 5353, 0, 0, L"", OwnershipStatus::Unavailable);
        auto b = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"192.168.1.5", 5353, 0, 0, L"", OwnershipStatus::Unavailable);
        const auto da = FormatObservationDisplayText(a);
        Check(da.title == L"Unidentified endpoint", L"Owner-0 displays Unidentified endpoint");
        Check(da.subtitle.find(L"Owner unavailable") != std::wstring::npos, L"Owner-0 subtitle notes Owner unavailable");
        const auto groups = BuildGroupedBackgroundEntries({ a, b }, false);
        Check(groups.size() == 2, L"Unrelated unidentified owners do NOT collapse");
    }

    // 6. Single Windows service vs Shared Windows service host (multiple services per PID)
    {
        auto single = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"127.0.0.1", 1900, 2180, 0, L"", OwnershipStatus::Inaccessible);
        single.process.snapshotExeName = L"svchost.exe";
        single.process.windowsServices.push_back({ L"SSDPSRV", L"SSDP Discovery", L"", L"Running", L"Shared process" });
        const auto ds = FormatObservationDisplayText(single);
        Check(ds.title == L"SSDP Discovery", L"Single SCM service uses display name");
        Check(ds.confidence == IdentityConfidence::ServiceAssociated, L"ServiceAssociated confidence");
        Check(ClassifyBackgroundCategory(single) == BackgroundCategory::NetworkDiscovery, L"SSDPSRV classifies as NetworkDiscovery");

        auto shared = MakeObs(TransportProtocol::Tcp, AddressFamily::IPv4, L"0.0.0.0", 135, 1148, 0, L"", OwnershipStatus::Inaccessible);
        shared.process.snapshotExeName = L"svchost.exe";
        shared.process.windowsServices.push_back({ L"RpcEptMapper", L"RPC Endpoint Mapper", L"", L"Running", L"Shared process" });
        shared.process.windowsServices.push_back({ L"DcomLaunch", L"DCOM Server Process Launcher", L"", L"Running", L"Shared process" });
        shared.process.windowsServices.push_back({ L"RpcSs", L"Remote Procedure Call", L"", L"Running", L"Shared process" });
        const auto dsh = FormatObservationDisplayText(shared);
        Check(dsh.title == L"Windows Service Host", L"Shared svchost never falsely picks one service");
        Check(dsh.subtitle.find(L"3 associated services") != std::wstring::npos, L"Shared svchost displays service count");
        Check(ClassifyBackgroundCategory(shared) == BackgroundCategory::WindowsServices, L"Shared svchost classifies as WindowsServices");
    }

    // 7. IPv4 + IPv6 grouping on same owner/port/transport, while keeping distinct owners/PID reuse separate
    {
        auto v4 = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"127.0.0.1", 1900, 2180, 0, L"", OwnershipStatus::Inaccessible);
        v4.process.snapshotExeName = L"svchost.exe";
        v4.process.windowsServices.push_back({ L"SSDPSRV", L"SSDP Discovery", L"", L"Running", L"Shared process" });

        auto v6 = MakeObs(TransportProtocol::Udp, AddressFamily::IPv6, L"::1", 1900, 2180, 0, L"", OwnershipStatus::Inaccessible);
        v6.process.snapshotExeName = L"svchost.exe";
        v6.process.windowsServices.push_back({ L"SSDPSRV", L"SSDP Discovery", L"", L"Running", L"Shared process" });

        auto otherOwner = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"192.168.1.9", 1900, 3333, 500, L"other.exe", OwnershipStatus::Verified);
        auto pidReuse = MakeObs(TransportProtocol::Udp, AddressFamily::IPv4, L"192.168.1.9", 1900, 3333, 999, L"reused.exe", OwnershipStatus::Verified);

        const auto groups = BuildGroupedBackgroundEntries({ v4, v6, otherOwner, pidReuse }, false);
        Check(groups.size() == 3, L"IPv4+IPv6 same owner groups; distinct owner and PID reuse stay separate");
        bool foundSsdpGroup = false;
        for (const auto& g : groups) {
            if (g.pid == 2180) {
                foundSsdpGroup = (g.serviceKeys.size() == 2 && g.subtitle.find(L"2 bindings") != std::wstring::npos);
            }
        }
        Check(foundSsdpGroup, L"Grouped SSDP row retains both binding keys and shows count");
    }

    // 8. Missing/invalid PE metadata fallback & friendly-name precedence
    {
        auto s = MakeObs(TransportProtocol::Tcp, AddressFamily::IPv4, L"127.0.0.1", 9222, 14320, 5500, L"chrome.exe", OwnershipStatus::Verified);
        s.process.exeMetadata.available = false; // Missing/invalid PE resource
        Check(FormatObservationDisplayText(s).title == L"chrome.exe", L"Missing PE metadata falls back to exe name");

        s.process.exeMetadata = { true, L"Google Chrome", L"Google Chrome", L"Google LLC", L"135.0", L"135.0", L"chrome.exe" };
        Check(FormatObservationDisplayText(s).title == L"Google Chrome", L"PE metadata enriches friendly name");

        s.process.packagedApp = { true, L"PkgFull", L"AUMID", L"Packaged Browser" };
        Check(FormatObservationDisplayText(s).title == L"Packaged Browser", L"Packaged app overrides PE metadata");

        s.process.project.projectName = L"My Workspace App";
        Check(FormatObservationDisplayText(s).title == L"My Workspace App", L"Project name overrides app metadata");

        s.searchFields.alias = L"Custom Alias";
        Check(FormatObservationDisplayText(s).title == L"Custom Alias", L"User alias has highest precedence");
    }

    // 9. Weak protocol hints are strictly marked as hints
    {
        const std::wstring h1900 = WeakProtocolHint(TransportProtocol::Udp, 1900);
        const std::wstring h135 = WeakProtocolHint(TransportProtocol::Tcp, 135);
        const std::wstring hNone = WeakProtocolHint(TransportProtocol::Tcp, 54321);
        Check(h1900.find(L"SSDP") != std::wstring::npos && h1900.find(L"hint only") != std::wstring::npos, L"UDP 1900 hint marked hint only");
        Check(h135.find(L"RPC") != std::wstring::npos && h135.find(L"hint only") != std::wstring::npos, L"TCP 135 hint marked hint only");
        Check(hNone.empty(), L"Unknown ephemeral port has empty hint");
    }

    // 10. Search text includes service names, publisher, exe, PID, port
    {
        auto s = MakeObs(TransportProtocol::Tcp, AddressFamily::IPv4, L"127.0.0.1", 9222, 14320, 5500, L"chrome.exe", OwnershipStatus::Verified);
        s.process.exeMetadata = { true, L"Google Chrome", L"Google Chrome", L"Google LLC", L"135.0", L"135.0", L"chrome.exe" };
        const auto groups = BuildGroupedBackgroundEntries({ s }, false);
        Check(!groups.empty(), L"Background group created for Chrome");
        if (!groups.empty()) {
            Check(groups[0].searchTextLower.find(L"google llc") != std::wstring::npos, L"Search index includes publisher");
            Check(groups[0].searchTextLower.find(L"14320") != std::wstring::npos, L"Search index includes PID");
            Check(groups[0].searchTextLower.find(L"9222") != std::wstring::npos, L"Search index includes port");
            Check(groups[0].searchTextLower.find(L"chrome.exe") != std::wstring::npos, L"Search index includes exe");
        }
    }

    // 11. Tray positioning modes (Automatic overflow gap fix, FollowIcon, RememberPosition + negative coords)
    {
        PlacementRequest req;
        req.monitorRect = { 0, 0, 1920, 1080 };
        req.workAreaRect = { 0, 0, 1920, 1032 };
        req.widthPx = 416;
        req.desiredHeightPx = 420;
        req.anchor.source = AnchorSource::ClickPoint;
        req.anchor.isOverflowInvocation = true;
        req.anchor.clickPoint = { 1600, 820 }; // High up inside Windows overflow popup!
        req.anchor.taskbarEdge = TaskbarEdge::Bottom;
        req.edgeMarginPx = 12;
        req.anchorGapPx = 10;
        req.enablePointer = false;

        // Automatic mode: MUST align above taskbar edge (no giant gap to y=820!)
        req.mode = AnchorMode::Automatic;
        const auto autoRes = ComputeFlyoutPlacement(req);
        const int gapToTaskbar = req.workAreaRect.bottom - autoRes.windowRect.bottom;
        Check(gapToTaskbar >= 0 && gapToTaskbar <= 24, L"Automatic overflow aligns tightly above taskbar edge");
        Check(autoRes.windowRect.Contains(1600, autoRes.windowRect.CenterY()), L"Automatic overflow preserves horizontal click X");

        // FollowIcon mode: anchors directly near clickPoint y=820
        req.mode = AnchorMode::FollowIcon;
        const auto followRes = ComputeFlyoutPlacement(req);
        Check(followRes.windowRect.bottom < 820, L"FollowIcon anchors directly above click Y");

        // RememberPosition mode on negative-coordinate secondary monitor
        req.mode = AnchorMode::RememberPosition;
        req.monitorRect = { -1920, 0, 0, 1080 };
        req.workAreaRect = { -1920, 0, 0, 1040 };
        req.hasRememberedPosition = true;
        req.rememberedNormX = 0.25;
        req.rememberedNormY = 0.20;
        const auto memRes = ComputeFlyoutPlacement(req);
        Check(memRes.windowRect.left >= req.workAreaRect.left && memRes.windowRect.right <= req.workAreaRect.right, L"RememberPosition stays within negative monitor X");
        Check(memRes.windowRect.top >= req.workAreaRect.top && memRes.windowRect.bottom <= req.workAreaRect.bottom, L"RememberPosition stays within negative monitor Y");
    }

    // 12. ConfigManager persists AnchorMode and remembered coordinates in scoped registry key
    {
        const std::wstring cfgKey = L"Software\\PortPeek_Batch35_TestConfig";
        const std::wstring runKey = L"Software\\PortPeek_Batch35_TestRun";
        ConfigManager::SetRegistryKeysForTesting(cfgKey, runKey);
        Check(ConfigManager::SetAnchorMode(static_cast<int>(AnchorMode::FollowIcon)), L"SetAnchorMode succeeds");
        Check(ConfigManager::GetAnchorMode() == static_cast<int>(AnchorMode::FollowIcon), L"GetAnchorMode round-trips");
        Check(ConfigManager::SetRememberedPosition(0.375, 0.625), L"SetRememberedPosition succeeds");
        double rx = 0.0, ry = 0.0;
        Check(ConfigManager::GetRememberedPosition(rx, ry), L"GetRememberedPosition succeeds");
        Check(rx > 0.37 && rx < 0.38 && ry > 0.62 && ry < 0.63, L"Remembered normalized coords round-trip");
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, cfgKey.c_str());
        RegDeleteTreeW(HKEY_CURRENT_USER, runKey.c_str());
    }

    // 13. Live read-only discovery source aggregate identification stats (never mutates OS)
    {
        auto src = PortPeekPlatform::CreateWin32DiscoverySource();
        AliasCatalog emptyCatalog;
        StaticAliasSource aliases(emptyCatalog);
        DiscoveryEngine engine(*src, aliases, nullptr, nullptr);
        DiscoveryRequest req;
        req.requestGeneration = 1;
        req.reason = RefreshReason::Initial;
        req.maxProbeTargets = 0; // Passive only — zero HTTP probes
        std::atomic<bool> cancel{ false };
        const auto res = engine.BuildSnapshot(req, cancel);
        Check(!res.failed && res.snapshot != nullptr, L"Live passive discovery snapshot built");
        if (res.snapshot) {
            const auto& snap = *res.snapshot;
            const auto stats = ComputeIdentificationStats(snap);
            std::wcout << L"  -> Live read-only desktop stats: "
                       << L"rawEndpoints=" << stats.rawEndpointCount
                       << L", uniqueProcs=" << stats.uniqueProcessCount
                       << L", verifiedOwners=" << stats.verifiedOwnerCount
                       << L", snapshotOnly=" << stats.snapshotOnlyCount
                       << L", serviceAssociated=" << stats.serviceAssociatedCount
                       << L", restricted=" << stats.restrictedOwnerCount
                       << L", unidentified=" << stats.unidentifiedCount
                       << L", groupedRows=" << stats.groupedRowCount
                       << L", identifiedPct=" << stats.IdentifiedPercent() << L"%"
                       << std::endl;
            Check(snap.diagnostics.tcpIpv4.succeeded, L"Live IPv4 TCP snapshot succeeded");
            Check(stats.groupedRowCount <= stats.rawEndpointCount, L"Grouped rows <= raw endpoints");
        }
    }

    std::wcout << L"  [RESULT] Batch 3.5 checks: " << g_pass << L" passed, " << g_fail << L" failed." << std::endl;
    return g_fail == 0 ? 0 : 1;
}
