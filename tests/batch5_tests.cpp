#include "batch5_tests.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "alias.h"
#include "app_discovery.h"
#include "config.h"
#include "core/lan_policy.h"
#include "core/tunnel_policy.h"
#include "ports.h"
#include "qrcode.h"
#include "radar.h"
#include "tunnel.h"

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const wchar_t* label) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::wcerr << L"  [FAIL] Batch5: " << label << std::endl;
    }
}

void WriteUtf8File(const std::filesystem::path& p, const std::string& content) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void TestLanPolicy() {
    using namespace PortPeekCore;

    // 1. Classification
    Check(ClassifyLanInterface(L"Wi-Fi", L"Intel Wi-Fi 6 AX201", 71, true) == LanInterfaceKind::PhysicalWifi,
          L"Wi-Fi classified as PhysicalWifi");
    Check(ClassifyLanInterface(L"Ethernet", L"Realtek PCIe GbE", 6, true) == LanInterfaceKind::PhysicalEthernet,
          L"Ethernet classified as PhysicalEthernet");
    Check(ClassifyLanInterface(L"Tailscale", L"Tailscale Tunnel", 131, true) == LanInterfaceKind::Vpn,
          L"Tailscale classified as Vpn");
    Check(ClassifyLanInterface(L"vEthernet (WSL)", L"Hyper-V Virtual Ethernet", 6, true) == LanInterfaceKind::DockerOrWsl,
          L"WSL adapter classified as DockerOrWsl");
    Check(ClassifyLanInterface(L"Wi-Fi", L"Disconnected adapter", 71, false) == LanInterfaceKind::Disconnected,
          L"Down adapter classified as Disconnected");
    Check(ClassifyLanInterface(L"Loopback", L"Software Loopback", 24, true) == LanInterfaceKind::Loopback,
          L"Loopback adapter classified as Loopback");

    // 2. Candidate ranking excludes loopback, link-local, disconnected; prefers Wi-Fi > Ethernet > VPN > WSL
    std::vector<LanCandidate> raw = {
        { L"WSL", L"WSL", L"172.24.0.1", false, true, false, false, LanInterfaceKind::DockerOrWsl, 0 },
        { L"Tailscale", L"VPN", L"100.64.0.5", false, true, false, false, LanInterfaceKind::Vpn, 0 },
        { L"Ethernet", L"Eth", L"192.168.1.20", false, true, false, false, LanInterfaceKind::PhysicalEthernet, 0 },
        { L"Wi-Fi", L"Wifi", L"192.168.1.45", false, true, false, false, LanInterfaceKind::PhysicalWifi, 0 },
        { L"Wi-Fi-LL", L"LL", L"169.254.1.2", false, true, true, false, LanInterfaceKind::PhysicalWifi, 0 },
        { L"Wi-Fi-V6LL", L"LL6", L"fe80::1234", true, true, true, false, LanInterfaceKind::PhysicalWifi, 0 },
        { L"Loop", L"Loop", L"127.0.0.1", false, true, false, true, LanInterfaceKind::Loopback, 0 },
        { L"Down", L"Down", L"10.0.0.99", false, false, false, false, LanInterfaceKind::Disconnected, 0 }
    };
    const auto ranked = RankLanCandidates(raw);
    Check(ranked.size() == 4, L"RankLanCandidates filters invalid/loopback/link-local/down");
    Check(ranked[0].address == L"192.168.1.45", L"Wi-Fi ranked first");
    Check(ranked[1].address == L"192.168.1.20", L"Ethernet ranked second");
    Check(ranked[2].address == L"100.64.0.5", L"VPN ranked third");
    Check(ranked[3].address == L"172.24.0.1", L"WSL ranked fourth");

    // 3. Loopback-only rejection (IPv4 & IPv6)
    auto loopV4 = EvaluateLanShare(L"127.0.0.1", 5173, false, L"Vite", raw);
    Check(loopV4.status == LanShareStatus::LocalhostOnly, L"127.0.0.1 rejected as LocalhostOnly");
    Check(loopV4.url.empty(), L"Loopback IPv4 yields no misleading LAN URL");
    Check(loopV4.headline == L"This server is only available on this computer.", L"Honest loopback headline");
    Check(loopV4.guidance.recognized && loopV4.guidance.exampleCommand.find(L"vite") != std::wstring::npos,
          L"Vite guidance provided when reliably recognized");

    auto loopV6 = EvaluateLanShare(L"::1", 8000, false, L"", raw);
    Check(loopV6.status == LanShareStatus::LocalhostOnly, L"::1 rejected as LocalhostOnly");
    Check(!loopV6.guidance.recognized, L"No framework guidance guessed when framework unknown");

    // 4. Wildcard binding selects top Wi-Fi candidate and supports preferred interface override
    auto wild = EvaluateLanShare(L"0.0.0.0", 3000, false, L"Next.js", raw);
    Check(wild.status == LanShareStatus::EligibleLan, L"Wildcard binding eligible");
    Check(wild.url == L"http://192.168.1.45:3000", L"Wildcard selects top Wi-Fi URL");
    Check(!wild.reachabilityVerified, L"Reachability never claimed verified");

    auto pref = EvaluateLanShare(L"::", 3000, true, L"Next.js", raw, L"192.168.1.20");
    Check(pref.status == LanShareStatus::EligibleLan, L"IPv6 wildcard eligible");
    Check(pref.url == L"https://192.168.1.20:3000", L"Preferred Ethernet interface honored");
    Check(pref.hasHttpsNotice, L"HTTPS certificate notice set");

    // 5. No suitable interface
    auto noNet = EvaluateLanShare(L"0.0.0.0", 3000, false, L"", {});
    Check(noNet.status == LanShareStatus::NetworkUnavailable, L"No adapters -> NetworkUnavailable");
    Check(noNet.url.empty(), L"No fake 127.0.0.1 fallback URL");

    // 6. Specific bound interface unavailable
    auto goneIf = EvaluateLanShare(L"10.20.30.40", 3000, false, L"", raw);
    Check(goneIf.status == LanShareStatus::InterfaceUnavailable, L"Missing specific bind -> InterfaceUnavailable");

    // 7. IPv6 URL bracket formatting and zone stripping
    Check(FormatLanShareUrl(L"http", L"2001:db8::1", 4321, true) == L"http://[2001:db8::1]:4321",
          L"IPv6 URL properly bracketed");
    Check(FormatLanShareUrl(L"https", L"2001:db8::1%12", 4321, true) == L"https://[2001:db8::1]:4321",
          L"IPv6 URL strips zone id");

    // 8. QR integer scaling & quiet zone layout
    const auto qr = QrCode::Generate("http://192.168.1.45:5173");
    Check(qr.size >= 21, L"QR matrix generated cleanly");
    const auto ql = ComputeQrLayout(qr.size, 224.0f, 224.0f, 4);
    Check(ql.valid, L"QR layout valid");
    Check(ql.moduleSizePx >= 1, L"QR module size is positive integer");
    Check(ql.quietZoneModules >= 4, L"QR quiet zone >= 4 modules");
    Check(ql.totalDrawSize <= 224.0f, L"QR layout fits within box");
}

void TestTunnelPolicyAndLifecycle() {
    using namespace PortPeekCore;

    // 1. Eligibility
    Check(EvaluateTunnelEligibility(5173, false, false, false, true).eligible, L"HTTP TCP service eligible");
    Check(!EvaluateTunnelEligibility(5173, true, false, false, true).eligible, L"UDP rejected");
    Check(!EvaluateTunnelEligibility(5432, false, true, false, true).eligible, L"Database rejected");
    Check(!EvaluateTunnelEligibility(135, false, false, true, true).eligible, L"Windows system rejected");
    Check(!EvaluateTunnelEligibility(9999, false, false, false, false).eligible, L"Unknown non-web rejected");
    Check(!EvaluateTunnelEligibility(0, false, false, false, true).eligible, L"Port 0 rejected");

    // 2. Strict URL validation
    Check(ValidateTunnelPublicUrl("https://happy-cat-123.trycloudflare.com", TunnelProviderKind::Cloudflare),
          L"Valid trycloudflare URL accepted");
    Check(ValidateTunnelPublicUrl("https://cool-dog-42.loca.lt", TunnelProviderKind::Localtunnel),
          L"Valid localtunnel URL accepted");
    Check(!ValidateTunnelPublicUrl("http://happy-cat-123.trycloudflare.com", TunnelProviderKind::Cloudflare),
          L"Plain HTTP tunnel URL rejected");
    Check(!ValidateTunnelPublicUrl("https://evil.example.com", TunnelProviderKind::Cloudflare),
          L"Wrong domain rejected");
    Check(!ValidateTunnelPublicUrl("https://happy.trycloudflare.com@evil.com", TunnelProviderKind::Cloudflare),
          L"Credential/@ injection rejected");
    Check(!ValidateTunnelPublicUrl("https://happy.trycloudflare.com?next=http://evil", TunnelProviderKind::Cloudflare),
          L"Query string rejected");
    Check(!ValidateTunnelPublicUrl("https://.trycloudflare.com", TunnelProviderKind::Cloudflare),
          L"Empty subdomain rejected");
    Check(!ValidateTunnelPublicUrl("https://bad\n.trycloudflare.com", TunnelProviderKind::Cloudflare),
          L"Control char rejected");
    Check(!ValidateTunnelPublicUrl("https://happy-cat.loca.lt", TunnelProviderKind::Cloudflare),
          L"Cross-provider URL rejected");

    // 3. Trusted executable path validation (rejects workspace-local exe & relative paths)
    Check(IsTrustedTunnelExecutablePath(L"C:\\Program Files\\cloudflared\\cloudflared.exe", L"C:\\Projects\\MyApp"),
          L"Program Files executable trusted");
    Check(!IsTrustedTunnelExecutablePath(L"C:\\Projects\\MyApp\\cloudflared.exe", L"C:\\Projects\\MyApp"),
          L"Workspace-local executable rejected");
    Check(!IsTrustedTunnelExecutablePath(L"cloudflared.exe", L""),
          L"Relative executable rejected");
    Check(!IsTrustedTunnelExecutablePath(L"C:\\Tools\\..\\App\\cloudflared.exe", L""),
          L"Traversal path rejected");
    Check(!IsTrustedTunnelExecutablePath(L"C:\\Tools\\cloudflared.bat", L""),
          L"Non-.exe rejected");

    // 4. Incremental partial-chunk output parser + bounded buffer
    TunnelOutputParser parser;
    const char* c1 = "INF Requesting new quick Tunnel on trycloudflare.com...\nINF +-------+\n|  https://alpha-";
    const char* c2 = "beta-99.trycloudflare.com  |\n";
    Check(!parser.Feed(c1, strlen(c1), TunnelProviderKind::Cloudflare), L"Partial URL chunk does not emit yet");
    Check(parser.Feed(c2, strlen(c2), TunnelProviderKind::Cloudflare), L"Completed URL chunk detected");
    Check(parser.PublicUrl() == L"https://alpha-beta-99.trycloudflare.com", L"Reassembled URL exact");
    Check(!parser.ConnectionEstablished(), L"URL alone does not claim connection established");
    const char* c3 = "INF Registered tunnel connection connIndex=0";
    Check(parser.Feed(c3, strlen(c3), TunnelProviderKind::Cloudflare), L"Connection established detected");
    Check(parser.ConnectionEstablished(), L"Connection established flag true");

    // Flood parser with >32 KiB noise to prove bounded buffer stability
    std::string flood(32768, 'X');
    parser.Reset();
    parser.Feed(flood.data(), flood.size(), TunnelProviderKind::Cloudflare);
    const char* tail = "https://after-flood.trycloudflare.com\n";
    Check(parser.Feed(tail, strlen(tail), TunnelProviderKind::Cloudflare), L"Parser works after bounded flood");

    // 5. State machine full lifecycle
    TunnelStateMachine sm;
    sm.SetProviderAvailability(false);
    Check(sm.Snapshot().state == TunnelLifecycleState::Unavailable, L"Starts Unavailable when missing");
    Check(!sm.BeginStart(5173, L"k", L"App", L"http://127.0.0.1:5173", 10, 100, TunnelProviderKind::Cloudflare, 1000),
          L"Cannot start when unavailable");

    sm.SetProviderAvailability(true);
    Check(sm.Snapshot().state == TunnelLifecycleState::Ready, L"Ready when installed");
    Check(sm.BeginStart(5173, L"k", L"App", L"http://127.0.0.1:5173", 10, 100, TunnelProviderKind::Cloudflare, 1000),
          L"BeginStart succeeds");
    sm.MarkWaitingForUrl();
    Check(sm.Snapshot().state == TunnelLifecycleState::WaitingForUrl, L"WaitingForUrl state");
    sm.Tick(5000, 25000);
    Check(sm.Snapshot().state == TunnelLifecycleState::WaitingForUrl, L"Not timed out at 4s");
    sm.Tick(27000, 25000);
    Check(sm.Snapshot().state == TunnelLifecycleState::Failed, L"Timed out at 26s");

    // Normal start -> running -> replaced -> stopped
    Check(sm.BeginStart(5173, L"k", L"App", L"http://127.0.0.1:5173", 10, 100, TunnelProviderKind::Cloudflare, 30000),
          L"Restart succeeds");
    Check(sm.ApplyProviderUrl(L"https://good-test.trycloudflare.com", 31000), L"Valid URL transitions to Running");
    Check(sm.Snapshot().state == TunnelLifecycleState::Running, L"Running state");
    Check(!sm.Snapshot().externalReachabilityVerified, L"External reachability never fabricated");
    sm.NotifyLocalServiceReplaced();
    Check(sm.Snapshot().state == TunnelLifecycleState::Failed && sm.Snapshot().publicUrl.empty(),
          L"Service replacement fails closed and clears URL");

    // Reject Localtunnel managed start (manual CLI only — never silent npx!)
    TunnelManager::StartRequest ltReq;
    ltReq.port = 5173;
    ltReq.provider = TunnelProviderKind::Localtunnel;
    std::wstring ltErr;
    Check(!TunnelManager::StartTunnel(ltReq, &ltErr), L"Localtunnel managed start refused (manual only)");

    // 6. Exact destination resolution matrix (never hardcodes 127.0.0.1!)
    {
        auto d1 = ResolveTunnelDestination(false, false, false, L"127.0.0.1", 0, 4321);
        Check(d1.valid && d1.destinationUrl == L"http://127.0.0.1:4321" && d1.isLoopback && !d1.isWildcard,
              L"IPv4 loopback destination exact");
        auto d2 = ResolveTunnelDestination(false, false, false, L"127.0.0.2", 0, 4321);
        Check(d2.valid && d2.destinationUrl == L"http://127.0.0.2:4321",
              L"Distinct IPv4 loopback address preserved");
        auto d3 = ResolveTunnelDestination(false, false, true, L"::1", 0, 5173);
        Check(d3.valid && d3.destinationUrl == L"http://[::1]:5173" && d3.isIpv6 && d3.isLoopback,
              L"IPv6 loopback destination bracketed");
        auto d4 = ResolveTunnelDestination(false, false, false, L"0.0.0.0", 0, 3000);
        Check(d4.valid && d4.destinationUrl == L"http://127.0.0.1:3000" && d4.isWildcard,
              L"IPv4 wildcard resolves explicitly to 127.0.0.1 with wildcard flag");
        auto d5 = ResolveTunnelDestination(true, false, true, L"::", 0, 8443);
        Check(d5.valid && d5.destinationUrl == L"https://[::1]:8443" && d5.isWildcard && d5.isIpv6,
              L"IPv6 wildcard HTTPS resolves explicitly to [::1]");
        auto d6 = ResolveTunnelDestination(false, false, false, L"192.168.1.45", 0, 8000);
        Check(d6.valid && d6.destinationUrl == L"http://192.168.1.45:8000" && !d6.isLoopback,
              L"Specific IPv4 interface binding preserved");
        auto d7 = ResolveTunnelDestination(false, false, true, L"2001:db8::1", 0, 8000);
        Check(d7.valid && d7.destinationUrl == L"http://[2001:db8::1]:8000" && d7.isIpv6,
              L"Specific IPv6 interface binding preserved");
        Check(!ResolveTunnelDestination(false, false, true, L"fe80::1", 12, 8000).valid,
              L"Scoped link-local IPv6 rejected");
        Check(!ResolveTunnelDestination(false, true, false, L"127.0.0.1", 0, 8000).valid,
              L"UDP destination rejected");
        Check(!ResolveTunnelDestination(false, false, false, L"", 0, 8000).valid,
              L"Empty binding address rejected (never guesses 127.0.0.1)");
        Check(!ResolveTunnelDestination(false, false, false, L"not-an-ip", 0, 8000).valid,
              L"Invalid literal rejected");
    }

    // 7. Backend authorization & containment validation guards
    {
        TunnelAuthorizationInput ok;
        ok.serviceKey = L"TCP|4321|127.0.0.1|pid=100|ct=200";
        ok.expectedPid = 100;
        ok.expectedCreationTime = 200;
        ok.port = 4321;
        ok.hasWebProtocol = true;
        ok.explicitConsent = true;
        ok.approvedDestination = L"http://127.0.0.1:4321";
        ok.resolvedDestination = L"http://127.0.0.1:4321";
        Check(ValidateTunnelAuthorization(ok).eligible, L"Valid full authorization accepted");

        auto noConsent = ok; noConsent.explicitConsent = false;
        Check(!ValidateTunnelAuthorization(noConsent).eligible, L"Missing consent rejected");
        auto noKey = ok; noKey.serviceKey.clear();
        Check(!ValidateTunnelAuthorization(noKey).eligible, L"Port-only / missing serviceKey rejected");
        auto noCt = ok; noCt.expectedCreationTime = 0;
        Check(!ValidateTunnelAuthorization(noCt).eligible, L"Missing creationTime rejected");
        auto mismatch = ok; mismatch.resolvedDestination = L"http://127.0.0.1:9999";
        Check(!ValidateTunnelAuthorization(mismatch).eligible, L"Destination mismatch rejected");

        Check(!ValidateProviderContainment(false, false, false).eligible, L"Job create failure caught");
        Check(!ValidateProviderContainment(true, false, false).eligible, L"Job config failure caught");
        Check(!ValidateProviderContainment(true, true, false).eligible, L"Job assign failure caught");
        Check(ValidateProviderContainment(true, true, true).eligible, L"Full containment accepted");
    }

#ifdef PORTPEEK_ENABLE_TEST_HOOKS
    // 8. Real test-owned fake_tunnel_provider.exe integration suite
    wchar_t selfExe[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, selfExe, MAX_PATH);
    const std::filesystem::path fakeExe = std::filesystem::path(selfExe).parent_path() / L"fake_tunnel_provider.exe";
    const auto tempDir = std::filesystem::temp_directory_path() / (L"portpeek_b55_tun_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir);

    auto makeValidReq = [&](uint16_t port, bool ipv6, const std::wstring& bindAddr) {
        TunnelManager::StartRequest r;
        r.port = port;
        r.isIpv6 = ipv6;
        r.bindingAddress = bindAddr;
        r.hasWebProtocol = true;
        r.explicitConsent = true;
        r.serviceKey = L"TCP|" + std::to_wstring(port) + L"|" + bindAddr + L"|pid=999|ct=888";
        r.serviceName = L"FakeTestSvc";
        r.expectedPid = 999;
        r.expectedCreationTime = 888;
        r.provider = TunnelProviderKind::Cloudflare;
        const auto d = ResolveTunnelDestination(false, false, ipv6, bindAddr, 0, port);
        r.approvedDestination = d.destinationUrl;
        return r;
    };

    // Missing executable fails cleanly without silent npx fallback
    {
        auto req = makeValidReq(5173, false, L"127.0.0.1");
        TunnelManager::TestLaunchOptions opts;
        opts.fakeProviderExe = (tempDir / L"nonexistent-cloudflared.exe").wstring();
        std::wstring err;
        Check(!TunnelManager::StartTunnelForTesting(req, opts, &err),
              L"Missing provider fails cleanly with NO silent npx fallback");
    }

    if (std::filesystem::exists(fakeExe)) {
        auto waitState = [](TunnelLifecycleState wanted, DWORD maxMs) {
            const ULONGLONG start = GetTickCount64();
            while (GetTickCount64() - start < maxMs) {
                const auto st = TunnelManager::GetStatus();
                if (st.lifecycle == wanted) return st;
                Sleep(25);
            }
            return TunnelManager::GetStatus();
        };

        // 8a. Job Object containment failure branches (must never resume uncontained child!)
        for (int failKind = 0; failKind < 3; ++failKind) {
            auto req = makeValidReq(5173, false, L"127.0.0.1");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=normal";
            if (failKind == 0) opts.simulateJobCreateFailure = true;
            if (failKind == 1) opts.simulateJobConfigFailure = true;
            if (failKind == 2) opts.simulateJobAssignFailure = true;
            std::wstring err;
            Check(!TunnelManager::StartTunnelForTesting(req, opts, &err),
                  L"Containment failure refuses launch cleanly");
            Check(!TunnelManager::GetStatus().isRunning, L"No running tunnel after containment failure");
        }

        // 8b. Normal startup + exact IPv6 destination forwarding + invalid replacement preserves active tunnel!
        {
            const auto recFile = tempDir / L"url_v6.txt";
            auto req = makeValidReq(5173, true, L"::1");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=normal --record=" + recFile.wstring();
            std::wstring err;
            Check(TunnelManager::StartTunnelForTesting(req, opts, &err), L"Fake provider IPv6 launch succeeded");
            const auto st = waitState(TunnelLifecycleState::Running, 3000);
            Check(st.lifecycle == TunnelLifecycleState::Running && st.publicUrl == L"https://fake-unit-test.trycloudflare.com",
                  L"Fake provider reached Running with validated URL");
            Check(st.localDestination == L"http://[::1]:5173", L"Exact IPv6 destination preserved in state");

            std::ifstream recIn(recFile);
            std::string recorded;
            std::getline(recIn, recorded);
            Check(recorded == "http://[::1]:5173", L"Provider actually received exact --url http://[::1]:5173");

            // Invalid replacement request MUST NOT stop the active healthy tunnel!
            TunnelManager::StartRequest badReq;
            badReq.port = 9999; // missing serviceKey, consent, identity!
            std::wstring badErr;
            Check(!TunnelManager::StartTunnel(badReq, &badErr), L"Invalid replacement rejected");
            Check(TunnelManager::GetStatus().lifecycle == TunnelLifecycleState::Running,
                  L"Invalid replacement did NOT stop active healthy tunnel");

            // Revalidator failure MUST NOT stop the active healthy tunnel!
            auto staleReq = makeValidReq(4321, false, L"127.0.0.1");
            staleReq.revalidateBeforeLaunch = [](std::wstring& r) { r = L"Stale owner"; return false; };
            Check(!TunnelManager::StartTunnelForTesting(staleReq, opts, &badErr), L"Stale revalidation rejected");
            Check(TunnelManager::GetStatus().lifecycle == TunnelLifecycleState::Running,
                  L"Stale revalidation did NOT stop active healthy tunnel");

            TunnelManager::StopActiveTunnel();
            Check(TunnelManager::GetStatus().lifecycle == TunnelLifecycleState::Stopped, L"StopActiveTunnel -> Stopped");
        }

        // 8c. Partial chunk URL reassembly across reads
        {
            auto req = makeValidReq(4321, false, L"127.0.0.2");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=partial";
            Check(TunnelManager::StartTunnelForTesting(req, opts, nullptr), L"Partial provider launched");
            const auto st = waitState(TunnelLifecycleState::Running, 3000);
            Check(st.publicUrl == L"https://partial-chunk.trycloudflare.com", L"Partial chunk URL reassembled live");
            TunnelManager::StopActiveTunnel();
        }

        // 8d. Crash (exit code 42) transitions to Failed with error message
        {
            auto req = makeValidReq(4321, false, L"127.0.0.1");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=crash";
            Check(TunnelManager::StartTunnelForTesting(req, opts, nullptr), L"Crash provider launched");
            const auto st = waitState(TunnelLifecycleState::Failed, 3000);
            Check(st.lifecycle == TunnelLifecycleState::Failed && !st.errorMessage.empty(),
                  L"Provider crash reports Failed with message");
        }

        // 8e. Malformed/untrusted URLs never enter Running + timeout terminates provider
        {
            auto req = makeValidReq(4321, false, L"127.0.0.1");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=malformed";
            opts.startupTimeoutMs = 500;
            Check(TunnelManager::StartTunnelForTesting(req, opts, nullptr), L"Malformed provider launched");
            const auto st = waitState(TunnelLifecycleState::Failed, 3000);
            Check(st.lifecycle == TunnelLifecycleState::Failed && st.publicUrl.empty(),
                  L"Malformed URL rejected and timed out cleanly");
        }

        // 8f. Job Object kills BOTH provider AND spawned grandchild while leaving unrelated sibling untouched!
        {
            // Spawn unrelated sibling test-owned process
            STARTUPINFOW sibSi{ sizeof(sibSi) };
            PROCESS_INFORMATION sibPi{};
            const std::wstring sibPidFile = (tempDir / L"sib.pid").wstring();
            std::wstring sibCmd = L"\"" + fakeExe.wstring() + L"\" --mode=grandchild --pidfile=" + sibPidFile;
            const BOOL sibOk = CreateProcessW(fakeExe.c_str(), &sibCmd[0], nullptr, nullptr, FALSE,
                                              CREATE_NO_WINDOW, nullptr, nullptr, &sibSi, &sibPi);
            Check(sibOk != FALSE, L"Unrelated sibling helper spawned");

            const std::wstring gcPidFile = (tempDir / L"gc.pid").wstring();
            auto req = makeValidReq(4321, false, L"127.0.0.1");
            TunnelManager::TestLaunchOptions opts;
            opts.fakeProviderExe = fakeExe.wstring();
            opts.extraArgs = L"--mode=spawn_child --pidfile=" + gcPidFile;
            Check(TunnelManager::StartTunnelForTesting(req, opts, nullptr), L"spawn_child provider launched");
            const auto st = waitState(TunnelLifecycleState::Running, 3000);
            Check(st.lifecycle == TunnelLifecycleState::Running, L"spawn_child reached Running");

            DWORD gcPid = 0;
            for (int i = 0; i < 40 && gcPid == 0; ++i) {
                if (std::filesystem::exists(gcPidFile)) {
                    std::ifstream pf(gcPidFile);
                    pf >> gcPid;
                }
                if (gcPid == 0) Sleep(25);
            }
            Check(gcPid != 0, L"Grandchild PID recorded");

            // Trigger endpoint replacement stop!
            TunnelManager::ValidateSharedEndpoint(true, 12345, 99999);
            Check(TunnelManager::GetStatus().lifecycle == TunnelLifecycleState::Failed,
                  L"Endpoint replacement stopped active tunnel");

            Sleep(250);
            if (gcPid != 0) {
                HANDLE hGc = OpenProcess(SYNCHRONIZE, FALSE, gcPid);
                const bool gcExited = (!hGc || WaitForSingleObject(hGc, 500) == WAIT_OBJECT_0);
                if (hGc) CloseHandle(hGc);
                Check(gcExited, L"Job Object terminated owned grandchild on stop");
            }
            if (sibOk) {
                DWORD sibEc = 0;
                Check(GetExitCodeProcess(sibPi.hProcess, &sibEc) && sibEc == STILL_ACTIVE,
                      L"Unrelated sibling process remained untouched");
                TerminateProcess(sibPi.hProcess, 0);
                WaitForSingleObject(sibPi.hProcess, 1000);
                CloseHandle(sibPi.hThread);
                CloseHandle(sibPi.hProcess);
            }
        }
    } else {
        Check(false, L"fake_tunnel_provider.exe missing beside test runner");
    }

    std::filesystem::remove_all(tempDir, ec);
#endif
}

void TestRadar() {
    using namespace ToolchainRadar;

    const std::vector<std::pair<std::wstring, std::wstring>> entries = {
        { L"C:\\Tools\\Node\\", L"Machine PATH" },
        { L"c:/tools/node", L"User PATH" },
        { L"C:\\Users\\Demo\\AppData\\Local\\Microsoft\\WindowsApps", L"User PATH" }
    };
    const auto analyzed = AnalyzePathEntries(entries, false);
    Check(analyzed.size() == 3, L"AnalyzePathEntries keeps all entries");
    Check(!analyzed[0].isDuplicate, L"First node entry not duplicate");
    Check(analyzed[1].isDuplicate, L"Case-insensitive normalized duplicate detected");

    Check(IsWindowsStoreAliasPath(L"C:\\Users\\A\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe"),
          L"WindowsApps alias detected");
    Check(IsPackageOrVersionManagerShim(L"C:\\Users\\A\\scoop\\shims\\git.exe"),
          L"Scoop shim detected");
    Check(!IsSafeForVersionProbe(L"C:\\Users\\A\\AppData\\Local\\Microsoft\\WindowsApps\\python.exe"),
          L"Store stub rejected for CLI version probe");
    Check(!IsSafeForVersionProbe(L"C:\\Projects\\Repo\\node.exe", L"C:\\Projects\\Repo"),
          L"Workspace-local binary rejected for CLI version probe");
    Check(IsSafeForVersionProbe(L"C:\\Program Files\\nodejs\\node.exe", L"C:\\Projects\\Repo"),
          L"Program Files node.exe allowed for optional probe");

    RadarScanResult fake;
    fake.totalToolsFound = 1;
    fake.totalMissing = 1;
    fake.summaryText = L"1 tools found";
    ToolchainEntry t1;
    t1.name = L"Git";
    t1.isInstalled = true;
    t1.activePath = L"C:\\Program Files\\Git\\cmd\\git.exe";
    t1.status = ToolResolutionStatus::Active;
    ToolchainEntry t2;
    t2.name = L"Deno";
    t2.primaryBinary = L"deno.exe";
    t2.isInstalled = false;
    t2.status = ToolResolutionStatus::NotFound;
    fake.tools = { t1, t2 };
    const std::wstring md = GenerateAuditMarkdown(fake);
    Check(md.find(L"Not found") != std::wstring::npos, L"Missing tool included in audit report");
    Check(md.find(L"omitted") != std::wstring::npos, L"Audit report notes env vars omitted");
}

void TestAliases() {
    const auto tempRoot = std::filesystem::temp_directory_path() / (L"portpeek_b5_alias_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    const auto userDir = tempRoot / L"user";
    const auto wsDir = tempRoot / L"workspace";
    std::filesystem::create_directories(userDir);
    std::filesystem::create_directories(wsDir);

    AliasManager::SetUserBaseDirForTesting(userDir.wstring());

    // Invalid inputs rejected
    Check(AliasManager::SaveAliasPersistent(0, L"Bad", PortPeekCore::AliasSourceKind::User).status ==
          AliasManager::AliasWriteStatus::InvalidInput, L"Port 0 rejected");
    Check(AliasManager::SaveAliasPersistent(3000, L"   ", PortPeekCore::AliasSourceKind::User).status ==
          AliasManager::AliasWriteStatus::InvalidInput, L"Empty label rejected");
    Check(AliasManager::SaveAliasPersistent(3000, L"WS", PortPeekCore::AliasSourceKind::Workspace,
          (tempRoot / L"missing_ws").wstring()).status ==
          AliasManager::AliasWriteStatus::MissingWorkspace, L"Missing workspace rejected");

    // Atomic save + reload + remove
    const auto s1 = AliasManager::SaveAliasPersistent(4321, L"Docs App", PortPeekCore::AliasSourceKind::User);
    Check(s1.Ok(), L"User alias saved atomically");
    Check(AliasManager::GetAliasForPort(4321) == L"Docs App", L"Saved user alias immediately readable");

    const auto stampBefore = AliasManager::GetFileStamp(s1.targetPath);
    Check(stampBefore.exists, L"Stamp captured for saved alias file");

    // Workspace overrides user
    const auto s2 = AliasManager::SaveAliasPersistent(4321, L"Workspace Docs", PortPeekCore::AliasSourceKind::Workspace, wsDir.wstring());
    Check(s2.Ok(), L"Workspace alias saved atomically");
    PortPeekCore::AliasEntry resolved;
    Check(AliasManager::ResolveAliasForPort(4321, wsDir.wstring(), resolved) &&
          resolved.alias == L"Workspace Docs" &&
          resolved.source == PortPeekCore::AliasSourceKind::Workspace,
          L"Workspace alias takes precedence over user");

    // External modification conflict detection
    AliasManager::FileStamp staleStamp = stampBefore;
    staleStamp.sizeBytes += 99;
    const auto conflict = AliasManager::SaveAliasPersistent(4321, L"Overwrite?", PortPeekCore::AliasSourceKind::User, L"", &staleStamp);
    Check(conflict.status == AliasManager::AliasWriteStatus::ExternalModificationConflict,
          L"External modification conflict detected");

    // Commented INI file refuses destructive rewrite
    const auto iniWs = tempRoot / L"ini_ws";
    std::filesystem::create_directories(iniWs);
    WriteUtf8File(iniWs / L".portpeek.ini", "# keep my comment\n5173=My Vite\n");
    const auto iniRes = AliasManager::SaveAliasPersistent(5174, L"Another", PortPeekCore::AliasSourceKind::Workspace, iniWs.wstring());
    Check(iniRes.status == AliasManager::AliasWriteStatus::ManualEditRequired,
          L"Commented INI triggers ManualEditRequired instead of destructive rewrite");

    // Remove alias
    const auto rem = AliasManager::RemoveAliasPersistent(4321, PortPeekCore::AliasSourceKind::User);
    Check(rem.Ok(), L"Remove alias succeeded");

    AliasManager::SetUserBaseDirForTesting(L"");
    std::filesystem::remove_all(tempRoot, ec);
}

void TestEpheAndBrowser() {
    // 1. Strict manifest validation
    DiscoveredSession sess;
    std::wstring reason;
    Check(!EpheDiscoveryProvider::ParseAndValidateManifest("{bad json", sess, &reason),
          L"Malformed JSON rejected");
    Check(!EpheDiscoveryProvider::ParseAndValidateManifest(
              R"({"schemaVersion":2,"applicationId":"ephe","status":"active","port":5500,"localUrl":"http://localhost:5500","sessionId":"s1"})",
              sess, &reason),
          L"Unsupported schemaVersion rejected");
    Check(!EpheDiscoveryProvider::ParseAndValidateManifest(
              R"({"schemaVersion":1,"applicationId":"other","status":"active","port":5500,"localUrl":"http://localhost:5500","sessionId":"s1"})",
              sess, &reason),
          L"Non-Ephe manifest rejected");
    Check(!EpheDiscoveryProvider::ParseAndValidateManifest(
              R"({"schemaVersion":1,"applicationId":"ephe","status":"active","port":5500,"localUrl":"https://evil.example.com","sessionId":"s1"})",
              sess, &reason),
          L"Remote localUrl rejected");
    Check(EpheDiscoveryProvider::ParseAndValidateManifest(
              R"({"schemaVersion":1,"applicationId":"ephe","application":"Ephe","status":"active","port":5500,"localUrl":"http://127.0.0.1:5500","hostUrl":"http://127.0.0.1:5500/?role=desktop","sessionId":"abc","sessionName":"Notes","connectedDevices":2})",
              sess, &reason) && sess.port == 5500 && sess.connectedDevices == 2,
          L"Valid Ephe manifest accepted");

    // 2. DiscoverDetailed reports malformed/unsupported/stale accurately
    const auto tempDir = std::filesystem::temp_directory_path() / (L"portpeek_b5_ephe_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir);

    WriteUtf8File(tempDir / L"bad.json", "{not valid json");
    auto repBad = EpheDiscoveryProvider::DiscoverDetailed(tempDir.wstring(), false, false);
    Check(repBad.status == EpheIntegrationStatus::MalformedManifest && repBad.malformedCount == 1,
          L"DiscoverDetailed reports MalformedManifest");

    std::filesystem::remove(tempDir / L"bad.json", ec);
    WriteUtf8File(tempDir / L"v2.json",
                  R"({"schemaVersion":99,"applicationId":"ephe","status":"active","port":5500,"localUrl":"http://localhost:5500","sessionId":"s1"})");
    auto repVer = EpheDiscoveryProvider::DiscoverDetailed(tempDir.wstring(), false, false);
    Check(repVer.status == EpheIntegrationStatus::UnsupportedProtocol && repVer.unsupportedVersionCount == 1,
          L"DiscoverDetailed reports UnsupportedProtocol");

    std::filesystem::remove_all(tempDir, ec);

    // 3. Browser launch safety: rejects non-HTTP schemes and missing custom browser exe
    Check(!OpenUrlInBrowser(L"javascript:alert(1)"), L"Non-HTTP scheme rejected by OpenUrlInBrowser");
    Check(!OpenUrlInBrowser(L"file:///C:/Windows/notepad.exe"), L"file:// scheme rejected by OpenUrlInBrowser");
    Check(!OpenUrlInBrowser(L"http://localhost:3000", L"C:\\NonExistent\\NoBrowser.exe"),
          L"Missing custom browser fails honestly without silent fallback");
}

} // namespace

int RunBatch5Tests() {
    g_pass = 0;
    g_fail = 0;
    std::wcout << L"\n[*] Running Batch 5 Verification Suite (Phases 8 & 9)..." << std::endl;

    TestLanPolicy();
    TestTunnelPolicyAndLifecycle();
    TestRadar();
    TestAliases();
    TestEpheAndBrowser();

    std::wcout << L"  [SUMMARY] Batch 5: " << g_pass << L" passed, " << g_fail << L" failed." << std::endl;
    return g_fail == 0 ? 0 : 1;
}
