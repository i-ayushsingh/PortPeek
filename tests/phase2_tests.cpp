#define WIN32_LEAN_AND_MEAN
#include "phase2_tests.h"

#include "core/notification_policy.h"
#include "core/stop_executor.h"
#include "core/stop_policy.h"
#include "platform/win32_process.h"
#include "fake_process_platform.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "user32.lib")

namespace {

using namespace PortPeekCore;
using namespace FakePlatform;

int g_failures = 0;
int g_checks = 0;

void Check(bool condition, const char* expression, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::cerr << "[PHASE2 FAIL] line " << line << ": " << expression << std::endl;
    }
}

#define PP_CHECK(expr) Check((expr), #expr, __LINE__)

bool ReadTextFile(const std::wstring& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool Contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

// ---------------------------------------------------------------------------
// Owned helper process mode (only used by the live integration test below)
// ---------------------------------------------------------------------------

LRESULT CALLBACK OwnedHelperWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunHelperSocketLoop(uint16_t port, bool createWindow) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 2;

    HWND hwnd = nullptr;
    if (createWindow) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = OwnedHelperWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PortPeekOwnedHelperWindowClass";
        RegisterClassW(&wc);
        hwnd = CreateWindowExW(0, wc.lpszClassName, L"PortPeek owned helper",
                               WS_OVERLAPPED, 0, 0, 120, 80,
                               nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) {
            WSACleanup();
            return 3;
        }
    }

    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        if (hwnd) DestroyWindow(hwnd);
        WSACleanup();
        return 4;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    addr.sin_port = htons(port);
    if (bind(listener, reinterpret_cast<SOCKADDR*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
        listen(listener, SOMAXCONN) == SOCKET_ERROR) {
        closesocket(listener);
        if (hwnd) DestroyWindow(hwnd);
        WSACleanup();
        return 5;
    }

    if (createWindow) {
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    } else {
        for (;;) Sleep(1000);
    }

    closesocket(listener);
    if (hwnd) DestroyWindow(hwnd);
    WSACleanup();
    return 0;
}

struct OwnedChild {
    PROCESS_INFORMATION pi{};
    bool active = false;

    ~OwnedChild() { Cleanup(); }

    void Cleanup() {
        if (!active) return;
        if (pi.hProcess) {
            DWORD exitCode = STILL_ACTIVE;
            if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode == STILL_ACTIVE) {
                // Owned disposable fixture cleanup only.
                TerminateProcess(pi.hProcess, 99);
                WaitForSingleObject(pi.hProcess, 2000);
            }
            CloseHandle(pi.hProcess);
            pi.hProcess = nullptr;
        }
        if (pi.hThread) {
            CloseHandle(pi.hThread);
            pi.hThread = nullptr;
        }
        active = false;
    }
};

uint16_t PickFreeLoopbackPort() {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return 0;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    addr.sin_port = 0;
    uint16_t port = 0;
    if (bind(s, reinterpret_cast<SOCKADDR*>(&addr), sizeof(addr)) == 0) {
        int len = sizeof(addr);
        if (getsockname(s, reinterpret_cast<SOCKADDR*>(&addr), &len) == 0) {
            port = ntohs(addr.sin_port);
        }
    }
    closesocket(s);
    return port;
}

bool SpawnSelfHelper(const wchar_t* mode, uint16_t port, OwnedChild& child) {
    wchar_t exePath[MAX_PATH * 2] = { 0 };
    DWORD len = GetModuleFileNameW(nullptr, exePath,
                                   static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
    if (len == 0 || len >= sizeof(exePath) / sizeof(exePath[0])) return false;

    std::wstring cmd = L"\"" + std::wstring(exePath) + L"\" " + mode + L" " +
                       std::to_wstring(port);
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    if (!CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &child.pi)) {
        return false;
    }
    child.active = true;
    return true;
}

bool WaitForOwnedListener(PortPeekCore::IProcessPlatform& platform, DWORD expectedPid,
                          uint16_t port, std::vector<ObservedListener>& out) {
    for (int i = 0; i < 150; ++i) {
        ListenerProbeResult probe = platform.InspectListeners(port);
        if (probe.available) {
            for (const auto& listener : probe.listeners) {
                if (listener.owner.pid == expectedPid && listener.owner.creationTime != 0) {
                    ProcessObservation observation = platform.Inspect(expectedPid);
                    if (observation.exists &&
                        SameProcessIdentity(observation.identity, listener.owner)) {
                        out.push_back(listener);
                        return true;
                    }
                }
            }
        }
        Sleep(20);
    }
    return false;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

void TestIdentityModel() {
    std::wcout << L"\n[PHASE2 1] Identity model & case-insensitive comparison..." << std::endl;
    ProcessIdentity a = MakeIdentity(1234, 777, L"node.exe", L"C:\\Work\\Node.exe");
    ProcessIdentity b = MakeIdentity(1234, 777, L"NODE.EXE", L"c:\\work\\node.exe");
    ProcessIdentity reused = MakeIdentity(1234, 888, L"node.exe", L"C:\\Work\\Node.exe");
    PP_CHECK(a.HasStableIdentity());
    PP_CHECK(SameProcessIdentity(a, b));
    PP_CHECK(!SameProcessIdentity(a, reused));
    PP_CHECK(!ProcessIdentity{}.HasStableIdentity());
    ProcessIdentity pid4 = MakeIdentity(4, 0, L"System");
    PP_CHECK(!pid4.HasStableIdentity());
}

void TestStopPolicy() {
    std::wcout << L"\n[PHASE2 2] Stop policy protection, dedupe and impact preview..." << std::endl;
    const Pid selfPid = 5000;
    std::wstring detail;

    ProcessIdentity system = MakeIdentity(4, 0, L"System");
    PP_CHECK(ValidateTargetForStop(system, selfPid, detail) == StopStatus::ProtectedTarget);
    ProcessIdentity self = MakeIdentity(selfPid, 100, L"PortPeek.exe");
    PP_CHECK(ValidateTargetForStop(self, selfPid, detail) == StopStatus::ProtectedTarget);
    ProcessIdentity otherPeek = MakeIdentity(6000, 100, L"PortPeek-phase2.exe");
    PP_CHECK(ValidateTargetForStop(otherPeek, selfPid, detail) == StopStatus::ProtectedTarget);
    ProcessIdentity explorer = MakeIdentity(7000, 100, L"explorer.exe");
    PP_CHECK(ValidateTargetForStop(explorer, selfPid, detail) == StopStatus::ProtectedTarget);
    ProcessIdentity missingCreation = MakeIdentity(8000, 0, L"node.exe");
    PP_CHECK(ValidateTargetForStop(missingCreation, selfPid, detail) == StopStatus::MissingIdentity);

    ProcessIdentity node = MakeIdentity(9000, 123456, L"node.exe", L"C:\\dev\\node.exe");
    PP_CHECK(ValidateTargetForStop(node, selfPid, detail) == StopStatus::Stopped);
    PP_CHECK(ClassifyProcessProtection(node, selfPid) == ProtectionKind::None);

    StopTarget rowA = MakeStopTarget(node, { MakeEndpoint(3000), MakeEndpoint(5173) }, L"web", 1);
    rowA.otherListenerPids = { 7777 };
    StopTarget rowB = MakeStopTarget(node, { MakeEndpoint(5173), MakeEndpoint(3000) }, L"web", 2);
    rowB.otherListenerPids = { 8888 };
    StopTarget protectedTarget = MakeStopTarget(explorer, { MakeEndpoint(4000) }, L"shell", 1);
    StopTarget conflicting = MakeStopTarget(MakeIdentity(9000, 999999, L"node.exe"), { MakeEndpoint(3001) });

    StopPlan plan = BuildStopPlan({ rowA, rowB, protectedTarget, conflicting }, selfPid);
    PP_CHECK(plan.targets.size() == 1);
    PP_CHECK(plan.targets[0].listeners.size() == 2);
    PP_CHECK(plan.targets[0].otherListenerPids.size() == 2);
    PP_CHECK(plan.targets[0].snapshotGeneration == 2);
    PP_CHECK(plan.refusals.size() == 2);
    bool sawProtected = false;
    bool sawConflict = false;
    for (const auto& refusal : plan.refusals) {
        if (refusal.status == StopStatus::ProtectedTarget) sawProtected = true;
        if (refusal.status == StopStatus::IdentityMismatch) sawConflict = true;
    }
    PP_CHECK(sawProtected);
    PP_CHECK(sawConflict);

    // Generation change alone must not invalidate an otherwise identical target.
    StopPlan generationPlan = BuildStopPlan({ MakeStopTarget(node, { MakeEndpoint(3000) }, L"web", 99) }, selfPid);
    PP_CHECK(generationPlan.targets.size() == 1);
    PP_CHECK(generationPlan.targets[0].snapshotGeneration == 99);

    std::wstring impact = FormatStopPlanImpact(plan, StopMode::Graceful);
    PP_CHECK(impact.find(L"PID 9000") != std::wstring::npos);
    PP_CHECK(impact.find(L":3000") != std::wstring::npos);
    PP_CHECK(impact.find(L"Other listener") != std::wstring::npos);
    PP_CHECK(impact.find(L"Related parent/child processes are not stopped") != std::wstring::npos);
    PP_CHECK(impact.find(L"Refused targets") != std::wstring::npos);
    std::wstring forcedImpact = FormatStopPlanImpact(plan, StopMode::Forced);
    PP_CHECK(forcedImpact.find(L"FORCE STOP") != std::wstring::npos);
}

void TestStopExecutorMatrix() {
    std::wcout << L"\n[PHASE2 3] Stop executor matrix with deterministic fakes..." << std::endl;

    auto setup = [](FakeProcessPlatform& platform, Pid pid, CreationTime creation,
                    const std::wstring& name, uint16_t port,
                    ListenerEndpoint& outEndpoint, ProcessIdentity& outIdentity) {
        outIdentity = MakeIdentity(pid, creation, name);
        platform.AddProcess(outIdentity);
        outEndpoint = MakeEndpoint(port);
        platform.AddListener(outEndpoint, outIdentity);
    };

    // 1. Graceful success + listener release.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1001, 111, L"node.exe", 3000, endpoint, identity);
        StopTarget target = MakeStopTarget(identity, { endpoint }, L"web", 1);
        target.otherListenerPids = { 4242 };
        StopBatchResult result = ExecuteStopBatch(platform, { target }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.outcome == StopBatchOutcome::Completed);
        PP_CHECK(result.results.size() == 1);
        PP_CHECK(result.results[0].status == StopStatus::Stopped);
        PP_CHECK(result.results[0].forced == false);
        PP_CHECK(result.results[0].portReleased == true);
        PP_CHECK(result.AllSucceeded());
        PP_CHECK(platform.GetProcess(1001)->exited);
        PP_CHECK(platform.GetProcess(1001)->gracefulRequests == 1);
        PP_CHECK(platform.GetProcess(1001)->forceRequests == 0);
        PP_CHECK(platform.InspectListeners(3000).listeners.empty());
    }

    // 2. Graceful unsupported: honest result, no automatic force.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1002, 112, L"node.exe", 3001, endpoint, identity);
        platform.GetProcess(1002)->gracefulSupported = false;
        StopTarget target = MakeStopTarget(identity, { endpoint });
        StopBatchResult result = ExecuteStopBatch(platform, { target }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.outcome == StopBatchOutcome::Failed);
        PP_CHECK(result.results[0].status == StopStatus::GracefulShutdownUnsupported);
        PP_CHECK(!result.results[0].forced);
        PP_CHECK(!platform.GetProcess(1002)->exited);
        PP_CHECK(platform.GetProcess(1002)->forceRequests == 0);
        PP_CHECK(platform.InspectListeners(3001).listeners.size() == 1);

        // Explicit forced pass succeeds and re-verifies release.
        StopBatchResult forced = ExecuteStopBatch(platform, { target }, StopMode::Forced, platform.SelfPid());
        PP_CHECK(forced.outcome == StopBatchOutcome::Completed);
        PP_CHECK(forced.results[0].status == StopStatus::Stopped);
        PP_CHECK(forced.results[0].forced);
        PP_CHECK(forced.results[0].portReleased);
        PP_CHECK(platform.GetProcess(1002)->exited);
        PP_CHECK(platform.InspectListeners(3001).listeners.empty());
    }

    // 3. Graceful timeout does not escalate.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1003, 113, L"python.exe", 8000, endpoint, identity);
        platform.GetProcess(1003)->gracefulExits = false;
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid(), nullptr, 10);
        PP_CHECK(result.results[0].status == StopStatus::TimedOut);
        PP_CHECK(platform.GetProcess(1003)->gracefulRequests == 1);
        PP_CHECK(platform.GetProcess(1003)->forceRequests == 0);
        PP_CHECK(!platform.GetProcess(1003)->exited);
    }

    // 4. PID reuse / identity mismatch results in zero action.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity capturedIdentity;
        setup(platform, 1004, 114, L"node.exe", 3002, endpoint, capturedIdentity);
        // Simulate PID reuse: same PID now has a different creation time.
        platform.GetProcess(1004)->identity.creationTime = 914;
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(capturedIdentity, { endpoint }) }, StopMode::Forced, platform.SelfPid());
        PP_CHECK(result.results[0].status == StopStatus::IdentityMismatch);
        PP_CHECK(platform.GetProcess(1004)->gracefulRequests == 0);
        PP_CHECK(platform.GetProcess(1004)->forceRequests == 0);
        PP_CHECK(!platform.GetProcess(1004)->exited);
    }

    // 5. Protected, missing identity, access denied.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1005, 115, L"node.exe", 3003, endpoint, identity);
        ProcessIdentity protectedId = MakeIdentity(4, 0, L"System");
        StopBatchResult protectedResult = ExecuteStopBatch(
            platform, { MakeStopTarget(protectedId, { MakeEndpoint(445) }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(protectedResult.results[0].status == StopStatus::ProtectedTarget);

        ProcessIdentity noIdentity = MakeIdentity(1006, 0, L"node.exe");
        StopBatchResult missingResult = ExecuteStopBatch(
            platform, { MakeStopTarget(noIdentity, { MakeEndpoint(3004) }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(missingResult.results[0].status == StopStatus::MissingIdentity);

        platform.GetProcess(1005)->accessDenied = true;
        StopBatchResult denied = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(denied.results[0].status == StopStatus::AccessDenied);
        PP_CHECK(platform.GetProcess(1005)->gracefulRequests == 0);

        platform.GetProcess(1005)->accessDenied = false;
        platform.GetProcess(1005)->openAccessDenied = true;
        StopBatchResult openDenied = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(openDenied.results[0].status == StopStatus::AccessDenied);

        platform.GetProcess(1005)->openAccessDenied = false;
        platform.GetProcess(1005)->forceAccessDenied = true;
        StopBatchResult forceDenied = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Forced, platform.SelfPid());
        PP_CHECK(forceDenied.results[0].status == StopStatus::AccessDenied);
        PP_CHECK(!platform.GetProcess(1005)->exited);
    }

    // 6. Listener ownership changed / already released before action.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1007, 117, L"node.exe", 3005, endpoint, identity);
        ProcessIdentity other = MakeIdentity(1008, 118, L"node.exe");
        // Replace listener owner with another process.
        platform.ClearListeners();
        platform.AddListener(endpoint, other);
        StopBatchResult changed = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(changed.results[0].status == StopStatus::OwnershipChanged);
        PP_CHECK(platform.GetProcess(1007)->gracefulRequests == 0);
        PP_CHECK(!platform.GetProcess(1007)->exited);

        platform.ClearListeners();
        StopBatchResult released = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(released.results[0].status == StopStatus::PortReleased);
        PP_CHECK(released.results[0].portReleased);
        PP_CHECK(platform.GetProcess(1007)->gracefulRequests == 0);
        PP_CHECK(!platform.GetProcess(1007)->exited);
    }

    // 7. Process exits but port stays occupied (e.g. inherited socket elsewhere).
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1009, 119, L"node.exe", 3006, endpoint, identity);
        platform.SetKeepListenersOnExit(true);
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.results[0].status == StopStatus::PortStillOccupied);
        PP_CHECK(!result.results[0].portReleased);
        PP_CHECK(!IsStopSuccess(result.results[0].status));
    }

    // 8. Already exited before action.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1010, 120, L"node.exe", 3007, endpoint, identity);
        platform.GetProcess(1010)->exists = false;
        platform.GetProcess(1010)->exited = true;
        platform.ClearListeners();
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.results[0].status == StopStatus::AlreadyExited);
        PP_CHECK(result.outcome == StopBatchOutcome::Completed);
    }

    // 9. Forced timeout.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1011, 121, L"node.exe", 3008, endpoint, identity);
        platform.GetProcess(1011)->forceExits = false;
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Forced, platform.SelfPid(), nullptr, 10, 10);
        PP_CHECK(result.results[0].status == StopStatus::TimedOut);
        PP_CHECK(result.results[0].forced);
        PP_CHECK(!platform.GetProcess(1011)->exited);
    }

    // 10. Cancellation before action and during graceful wait.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1012, 122, L"node.exe", 3009, endpoint, identity);
        std::atomic<bool> cancel{ true };
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid(), &cancel);
        PP_CHECK(result.results[0].status == StopStatus::Cancelled);
        PP_CHECK(result.outcome == StopBatchOutcome::Cancelled);
        PP_CHECK(platform.GetProcess(1012)->gracefulRequests == 0);
        PP_CHECK(!platform.GetProcess(1012)->exited);

        std::atomic<bool> cancelDuring{ false };
        platform.SetCancelFlag(&cancelDuring);
        platform.GetProcess(1012)->cancelDuringGracefulWait = true;
        StopBatchResult second = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid(), &cancelDuring);
        PP_CHECK(second.results[0].status == StopStatus::Cancelled);
        PP_CHECK(second.outcome == StopBatchOutcome::Cancelled);
        PP_CHECK(cancelDuring.load());
        PP_CHECK(!platform.GetProcess(1012)->exited);
    }

    // 11. Partially completed bulk with shared process dedupe and cancelled tail.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint e1, e2, e3; ProcessIdentity id1, id2, id3;
        setup(platform, 1013, 123, L"node.exe", 3010, e1, id1);
        setup(platform, 1014, 124, L"python.exe", 3011, e2, id2);
        setup(platform, 1015, 125, L"ruby.exe", 3012, e3, id3);
        platform.AddListener(MakeEndpoint(3010, L"::1", L"IPv6"), id1);
        platform.GetProcess(1013)->gracefulSupported = false;
        StopTarget t1 = MakeStopTarget(id1, { e1, MakeEndpoint(3010, L"::1", L"IPv6") });
        StopTarget t2 = MakeStopTarget(id2, { e2 });
        StopTarget t3 = MakeStopTarget(id3, { e3 });
        StopBatchResult result = ExecuteStopBatch(
            platform, { t1, t1, t2, t3 }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.results.size() == 3); // duplicate same process row merged
        PP_CHECK(result.outcome == StopBatchOutcome::PartiallyCompleted);
        bool sawUnsupported = false, sawStopped = false;
        for (const auto& r : result.results) {
            if (r.process.pid == 1013) sawUnsupported = (r.status == StopStatus::GracefulShutdownUnsupported);
            if (r.process.pid == 1014) sawStopped = (r.status == StopStatus::Stopped);
        }
        PP_CHECK(sawUnsupported);
        PP_CHECK(sawStopped);
        PP_CHECK(!result.AllSucceeded());
    }

    // 12. Cancel after first target completes -> remaining marked cancelled, partial result.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint e1, e2; ProcessIdentity id1, id2;
        setup(platform, 1016, 126, L"node.exe", 3013, e1, id1);
        setup(platform, 1017, 127, L"node.exe", 3014, e2, id2);
        std::atomic<bool> cancel{ false };
        platform.SetCancelFlag(&cancel);
        platform.SetCancelAfterGracefulExit(true);
        StopBatchResult result = ExecuteStopBatch(
            platform,
            { MakeStopTarget(id1, { e1 }), MakeStopTarget(id2, { e2 }) },
            StopMode::Graceful, platform.SelfPid(), &cancel);
        PP_CHECK(result.results.size() == 2);
        PP_CHECK(result.results[0].status == StopStatus::Stopped);
        PP_CHECK(result.results[1].status == StopStatus::Cancelled);
        PP_CHECK(result.outcome == StopBatchOutcome::PartiallyCompleted);
        PP_CHECK(!platform.GetProcess(1017)->exited);
        PP_CHECK(platform.GetProcess(1017)->gracefulRequests == 0);
    }

    // 13. Generation changed but identity identical is still fresh-validated and allowed.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1018, 128, L"node.exe", 3015, endpoint, identity);
        StopTarget target = MakeStopTarget(identity, { endpoint }, L"web", 777);
        StopBatchResult result = ExecuteStopBatch(platform, { target }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.results[0].status == StopStatus::Stopped);
        PP_CHECK(result.outcome == StopBatchOutcome::Completed);
    }

    // 14. Missing listener inspection table fails closed.
    {
        FakeProcessPlatform platform;
        ListenerEndpoint endpoint; ProcessIdentity identity;
        setup(platform, 1019, 129, L"node.exe", 3016, endpoint, identity);
        platform.SetListenersUnavailable(true);
        StopBatchResult result = ExecuteStopBatch(
            platform, { MakeStopTarget(identity, { endpoint }) }, StopMode::Graceful, platform.SelfPid());
        PP_CHECK(result.results[0].status == StopStatus::Failed);
        PP_CHECK(platform.GetProcess(1019)->gracefulRequests == 0);
        PP_CHECK(!platform.GetProcess(1019)->exited);
    }
}

void TestNotificationPolicy() {
    std::wcout << L"\n[PHASE2 4] Notification targeting policy..." << std::endl;
    ProcessIdentity identity = MakeIdentity(2000, 555, L"node.exe");
    ListenerEndpoint endpoint = MakeEndpoint(3000);
    NotificationCandidate candidate;
    candidate.process = identity;
    candidate.listener = endpoint;
    candidate.evidence = EvidenceKind::PossibleOrphan;
    candidate.isDevServer = true;

    std::vector<NotificationRecord> history;
    NotificationDecision first = EvaluateNotificationCandidate(candidate, history, 1000);
    PP_CHECK(first.shouldNotify);
    PP_CHECK(first.record.id == 1);
    PP_CHECK(first.title.find(L"Possibly orphaned") != std::wstring::npos);
    PP_CHECK(first.message.find(L"inferred orphan heuristic") != std::wstring::npos);
    PP_CHECK(first.message.find(L"not a confirmed") != std::wstring::npos);
    PP_CHECK(first.message.find(L"Click to free port") == std::wstring::npos);
    history.push_back(first.record);

    // Duplicate suppressed inside cooldown.
    NotificationDecision duplicate = EvaluateNotificationCandidate(candidate, history, 2000);
    PP_CHECK(!duplicate.shouldNotify);

    // Different target allowed and gets next id.
    NotificationCandidate other = candidate;
    other.process = MakeIdentity(2001, 556, L"node.exe");
    other.listener = MakeEndpoint(5173);
    NotificationDecision second = EvaluateNotificationCandidate(other, history, 2000);
    PP_CHECK(second.shouldNotify);
    PP_CHECK(second.record.id == 2);

    // Allowed again after cooldown.
    NotificationDecision later = EvaluateNotificationCandidate(candidate, history, 1000 + 5 * 60 * 1000 + 1);
    PP_CHECK(later.shouldNotify);
    PP_CHECK(later.record.id == 2);

    // Missing identity / unverified inference never notify.
    NotificationCandidate missing = candidate;
    missing.process.creationTime = 0;
    PP_CHECK(!EvaluateNotificationCandidate(missing, {}, 1000).shouldNotify);
    NotificationCandidate inference = candidate;
    inference.evidence = EvidenceKind::UnverifiedInference;
    PP_CHECK(!EvaluateNotificationCandidate(inference, {}, 1000).shouldNotify);
    NotificationCandidate conflict = candidate;
    conflict.evidence = EvidenceKind::ConfirmedConflict;
    NotificationDecision conflictDecision = EvaluateNotificationCandidate(conflict, {}, 1000);
    PP_CHECK(conflictDecision.shouldNotify);
    PP_CHECK(conflictDecision.title.find(L"Confirmed port conflict") != std::wstring::npos);

    // Click revalidation matrix; never carries an action.
    std::vector<ListenerIdentity> current{ { endpoint, identity } };
    NotificationClickDecision fresh = EvaluateNotificationClick(first.record, current, 2000);
    PP_CHECK(fresh.kind == NotificationClickKind::PresentFresh);
    PP_CHECK(fresh.explanation.find(L"confirm explicitly") != std::wstring::npos);

    // Target replaced by another owner.
    ProcessIdentity replacement = MakeIdentity(2002, 777, L"python.exe");
    std::vector<ListenerIdentity> changedCurrent{ { endpoint, replacement } };
    NotificationClickDecision changed = EvaluateNotificationClick(first.record, changedCurrent, 2000);
    PP_CHECK(changed.kind == NotificationClickKind::OwnershipChanged);
    PP_CHECK(changed.explanation.find(L"No action was taken") != std::wstring::npos);

    // Same PID reused with different creation time -> ownership changed.
    ProcessIdentity reusedOwner = MakeIdentity(2000, 999, L"node.exe");
    std::vector<ListenerIdentity> reusedCurrent{ { endpoint, reusedOwner } };
    PP_CHECK(EvaluateNotificationClick(first.record, reusedCurrent, 2000).kind ==
             NotificationClickKind::OwnershipChanged);

    // Listener closed.
    NotificationClickDecision gone = EvaluateNotificationClick(first.record, {}, 2000);
    PP_CHECK(gone.kind == NotificationClickKind::TargetGone);
    PP_CHECK(gone.explanation.find(L"no longer present") != std::wstring::npos);

    // Expired notification.
    NotificationClickDecision expired = EvaluateNotificationClick(
        first.record, current, 1000 + 31 * 60 * 1000);
    PP_CHECK(expired.kind == NotificationClickKind::ExpiredStillPresent);
    NotificationClickDecision expiredGone = EvaluateNotificationClick(
        first.record, {}, 1000 + 31 * 60 * 1000);
    PP_CHECK(expiredGone.kind == NotificationClickKind::ExpiredStale);

    // Missing identity record is stale and cannot target anything.
    NotificationRecord bad = first.record;
    bad.process.creationTime = 0;
    PP_CHECK(EvaluateNotificationClick(bad, current, 2000).kind == NotificationClickKind::MissingIdentity);
}

void TestBuildAndSourceSafetyStatic() {
    std::wcout << L"\n[PHASE2 5] Build/installer/source safety static regression checks..." << std::endl;
    std::string buildBat, runTests, installerBat, installerNsi, cmake, processCpp, trayCpp, tunnelCpp;
    PP_CHECK(ReadTextFile(L"build.bat", buildBat));
    PP_CHECK(ReadTextFile(L"run_tests.bat", runTests));
    PP_CHECK(ReadTextFile(L"build_installer.bat", installerBat));
    PP_CHECK(ReadTextFile(L"installer.nsi", installerNsi));
    PP_CHECK(ReadTextFile(L"CMakeLists.txt", cmake));
    PP_CHECK(ReadTextFile(L"src\\process.cpp", processCpp));
    PP_CHECK(ReadTextFile(L"src\\tray.cpp", trayCpp));
    PP_CHECK(ReadTextFile(L"src\\tunnel.cpp", tunnelCpp));

    PP_CHECK(!Contains(buildBat, "taskkill"));
    PP_CHECK(!Contains(buildBat, "Stop-Process"));
    PP_CHECK(Contains(buildBat, "out\\"));
    PP_CHECK(!Contains(runTests, "taskkill"));
    PP_CHECK(!Contains(runTests, "Stop-Process"));
    PP_CHECK(Contains(runTests, "out\\tests"));
    PP_CHECK(!Contains(installerNsi, "Stop-Process"));
    PP_CHECK(!Contains(installerNsi, "taskkill"));
    PP_CHECK(Contains(installerNsi, "RequestPortPeekClose"));
    PP_CHECK(!Contains(installerBat, "taskkill"));
    PP_CHECK(!Contains(installerBat, "Stop-Process"));
    PP_CHECK(Contains(cmake, "canvas.cpp"));
    PP_CHECK(Contains(cmake, "radar.cpp"));
    PP_CHECK(Contains(cmake, "stop_policy.cpp"));
    PP_CHECK(Contains(cmake, "stop_executor.cpp"));
    PP_CHECK(Contains(cmake, "notification_policy.cpp"));
    PP_CHECK(Contains(cmake, "win32_process.cpp"));
    PP_CHECK(Contains(cmake, "version"));
    PP_CHECK(Contains(cmake, "MultiThreaded"));
    PP_CHECK(!Contains(processCpp, "TerminateProcessTreeByPid"));
    PP_CHECK(!Contains(processCpp, "taskkill"));
    PP_CHECK(!Contains(processCpp, "runas"));
    PP_CHECK(!Contains(trayCpp, "TerminateProcessByPid"));
    PP_CHECK(!Contains(trayCpp, "m_lastNotifiedConflictPid"));
    PP_CHECK(!Contains(tunnelCpp, "TerminateProcessTreeByPid"));
    PP_CHECK(!Contains(tunnelCpp, "taskkill"));
}

void TestOwnedProcessIntegration() {
    std::wcout << L"\n[PHASE2 6] Owned disposable process integration (live Win32 adapter)..." << std::endl;
    auto platform = PortPeekPlatform::CreateWin32ProcessPlatform();
    PP_CHECK(platform != nullptr);

    // 1. Owned helper with hidden window + listener -> graceful stop.
    {
        uint16_t port = PickFreeLoopbackPort();
        PP_CHECK(port != 0);
        OwnedChild child;
        PP_CHECK(SpawnSelfHelper(L"--owned-graceful-helper", port, child));
        if (child.active) {
            std::vector<ObservedListener> listeners;
            bool ready = WaitForOwnedListener(*platform, child.pi.dwProcessId, port, listeners);
            PP_CHECK(ready);
            if (ready && !listeners.empty()) {
                ListenerEndpoint endpoint = listeners[0].endpoint;
                ProcessObservation observation = platform->Inspect(static_cast<Pid>(child.pi.dwProcessId));
                PP_CHECK(observation.exists && observation.identity.HasStableIdentity());
                StopTarget target = MakeStopTarget(observation.identity, { endpoint }, L"owned-helper", 1);
                StopBatchResult result = ExecuteStopBatch(
                    *platform, { target }, StopMode::Graceful, platform->SelfPid(), nullptr, 2000, 2000);
                PP_CHECK(result.outcome == StopBatchOutcome::Completed);
                PP_CHECK(result.results.size() == 1);
                PP_CHECK(result.results[0].status == StopStatus::Stopped);
                PP_CHECK(result.results[0].portReleased);
                DWORD waitResult = WaitForSingleObject(child.pi.hProcess, 2000);
                PP_CHECK(waitResult == WAIT_OBJECT_0);
                PP_CHECK(platform->InspectListeners(port).listeners.empty());
            }
            child.Cleanup();
        }
    }

    // 2. Owned helper without window: graceful unsupported; identity mismatch
    //    check proves no action; explicit forced stop then verifies release.
    {
        uint16_t port = PickFreeLoopbackPort();
        PP_CHECK(port != 0);
        OwnedChild child;
        PP_CHECK(SpawnSelfHelper(L"--owned-nowindow-helper", port, child));
        if (child.active) {
            std::vector<ObservedListener> listeners;
            bool ready = WaitForOwnedListener(*platform, child.pi.dwProcessId, port, listeners);
            PP_CHECK(ready);
            if (ready && !listeners.empty()) {
                ListenerEndpoint endpoint = listeners[0].endpoint;
                ProcessObservation observation = platform->Inspect(static_cast<Pid>(child.pi.dwProcessId));
                PP_CHECK(observation.exists && observation.identity.HasStableIdentity());
                StopTarget target = MakeStopTarget(observation.identity, { endpoint }, L"owned-helper", 1);

                StopBatchResult graceful = ExecuteStopBatch(
                    *platform, { target }, StopMode::Graceful, platform->SelfPid(), nullptr, 250, 250);
                PP_CHECK(graceful.results[0].status == StopStatus::GracefulShutdownUnsupported);
                PP_CHECK(WaitForSingleObject(child.pi.hProcess, 0) == WAIT_TIMEOUT);

                StopTarget wrongIdentity = target;
                wrongIdentity.process.creationTime += 12345;
                StopBatchResult mismatch = ExecuteStopBatch(
                    *platform, { wrongIdentity }, StopMode::Forced, platform->SelfPid(), nullptr, 250, 250);
                PP_CHECK(mismatch.results[0].status == StopStatus::IdentityMismatch);
                PP_CHECK(WaitForSingleObject(child.pi.hProcess, 0) == WAIT_TIMEOUT);
                PP_CHECK(!platform->InspectListeners(port).listeners.empty());

                StopBatchResult forced = ExecuteStopBatch(
                    *platform, { target }, StopMode::Forced, platform->SelfPid(), nullptr, 250, 2000);
                PP_CHECK(forced.outcome == StopBatchOutcome::Completed);
                PP_CHECK(forced.results[0].status == StopStatus::Stopped);
                PP_CHECK(forced.results[0].forced);
                PP_CHECK(forced.results[0].portReleased);
                PP_CHECK(WaitForSingleObject(child.pi.hProcess, 2000) == WAIT_OBJECT_0);
                PP_CHECK(platform->InspectListeners(port).listeners.empty());
            }
            child.Cleanup();
        }
    }
}

} // namespace

bool HandleOwnedHelperMode(int argc, char** argv, int& exitCode) {
    if (argc >= 3 && std::strcmp(argv[1], "--owned-graceful-helper") == 0) {
        const uint16_t port = static_cast<uint16_t>(std::atoi(argv[2]));
        exitCode = RunHelperSocketLoop(port, true);
        return true;
    }
    if (argc >= 3 && std::strcmp(argv[1], "--owned-nowindow-helper") == 0) {
        const uint16_t port = static_cast<uint16_t>(std::atoi(argv[2]));
        exitCode = RunHelperSocketLoop(port, false);
        return true;
    }
    return false;
}

int RunPhase2Tests() {
    g_failures = 0;
    g_checks = 0;
    std::wcout << L"\n============================================================" << std::endl;
    std::wcout << L" Phase 2 Safety & Reliability Regression Suite" << std::endl;
    std::wcout << L"============================================================" << std::endl;

    TestIdentityModel();
    TestStopPolicy();
    TestStopExecutorMatrix();
    TestNotificationPolicy();
    TestBuildAndSourceSafetyStatic();
    TestOwnedProcessIntegration();

    std::wcout << L"\nPhase 2 checks: " << g_checks << L", failures: " << g_failures << std::endl;
    if (g_failures == 0) {
        std::wcout << L" [PHASE 2 REGRESSION SUITE PASSED]" << std::endl;
    } else {
        std::wcout << L" [PHASE 2 REGRESSION SUITE FAILED]" << std::endl;
    }
    return g_failures == 0 ? 0 : 1;
}
