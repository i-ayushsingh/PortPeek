#include "tunnel.h"

#include <atomic>
#include <mutex>
#include <vector>

namespace TunnelManager {

namespace {

std::mutex g_mutex;
PortPeekCore::TunnelStateMachine g_sm;
HANDLE g_hJob = nullptr;
HANDLE g_hProcess = nullptr;
HANDLE g_hReadPipe = nullptr;
HANDLE g_hReaderThread = nullptr;
HWND g_notifyHwnd = nullptr;
UINT g_notifyMsg = 0;
std::wstring g_activeBindingAddress;
std::atomic<bool> g_stopRequested{ false };
std::atomic<uint64_t> g_sessionSeq{ 0 };
std::wstring g_cachedCloudflaredPath;
uint64_t g_lastProviderCheckMs = 0;
uint64_t g_activeTimeoutMs = PortPeekCore::TunnelStateMachine::kDefaultStartupTimeoutMs;

bool FileExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

void PostNotify() {
    HWND h = nullptr;
    UINT msg = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        h = g_notifyHwnd;
        msg = g_notifyMsg;
    }
    if (h && msg != 0 && IsWindow(h)) {
        PostMessageW(h, msg, 0, 0);
    }
}

void CloseOwnedHandlesLocked(HANDLE& hJob, HANDLE& hProc, HANDLE& hPipe, HANDLE& hThread) {
    hJob = g_hJob; g_hJob = nullptr;
    hProc = g_hProcess; g_hProcess = nullptr;
    hPipe = g_hReadPipe; g_hReadPipe = nullptr;
    hThread = g_hReaderThread; g_hReaderThread = nullptr;
}

void CleanupHandlesOutsideLock(HANDLE hJob, HANDLE hProc, HANDLE hPipe, HANDLE hThread, bool terminating) {
    if (hPipe) {
        if (hThread) CancelSynchronousIo(hThread);
        CloseHandle(hPipe);
    }
    if (hJob) {
        if (terminating) {
            TerminateJobObject(hJob, 0);
        }
        CloseHandle(hJob);
    }
    if (hProc) {
        if (terminating) {
            DWORD ec = 0;
            if (GetExitCodeProcess(hProc, &ec) && ec == STILL_ACTIVE) {
                TerminateProcess(hProc, 0);
            }
            WaitForSingleObject(hProc, 1500);
        }
        CloseHandle(hProc);
    }
    if (hThread) {
        WaitForSingleObject(hThread, 1000);
        CloseHandle(hThread);
    }
}

struct ReaderContext {
    uint64_t sessionId = 0;
    HANDLE hPipe = nullptr;
    HANDLE hProcess = nullptr;
    PortPeekCore::TunnelProviderKind provider = PortPeekCore::TunnelProviderKind::Cloudflare;
    uint64_t timeoutMs = PortPeekCore::TunnelStateMachine::kDefaultStartupTimeoutMs;
};

DWORD WINAPI ReaderThreadProc(LPVOID param) {
    auto* ctx = reinterpret_cast<ReaderContext*>(param);
    if (!ctx) return 0;
    const uint64_t mySession = ctx->sessionId;
    HANDLE hPipe = ctx->hPipe;
    HANDLE hProc = ctx->hProcess;
    const auto provider = ctx->provider;
    const uint64_t timeoutMs = ctx->timeoutMs;
    delete ctx;

    PortPeekCore::TunnelOutputParser parser;
    char buf[1024];
    bool notifiedUrl = false;
    bool notifiedConn = false;

    while (!g_stopRequested.load() && g_sessionSeq.load() == mySession) {
        DWORD avail = 0;
        if (PeekNamedPipe(hPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD read = 0;
            const DWORD want = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
            if (!ReadFile(hPipe, buf, want, &read, nullptr) || read == 0) {
                break;
            }
            if (parser.Feed(buf, read, provider)) {
                bool shouldNotify = false;
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    if (g_sessionSeq.load() == mySession && g_sm.IsActive()) {
                        const uint64_t now = GetTickCount64();
                        if (!notifiedUrl && parser.HasValidUrl()) {
                            g_sm.ApplyProviderUrl(parser.PublicUrl(), now);
                            notifiedUrl = true;
                            shouldNotify = true;
                        }
                        if (!notifiedConn && parser.ConnectionEstablished()) {
                            g_sm.MarkConnectionEstablished(now);
                            notifiedConn = true;
                            shouldNotify = true;
                        }
                    }
                }
                if (shouldNotify) PostNotify();
            }
            continue;
        }

        // Check process exit and drain any trailing bytes
        DWORD exitCode = 0;
        if (hProc && GetExitCodeProcess(hProc, &exitCode) && exitCode != STILL_ACTIVE) {
            while (PeekNamedPipe(hPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD read = 0;
                const DWORD want = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
                if (!ReadFile(hPipe, buf, want, &read, nullptr) || read == 0) break;
                parser.Feed(buf, read, provider);
            }
            bool notifyExit = false;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (g_sessionSeq.load() == mySession && g_sm.IsActive()) {
                    if (!notifiedUrl && parser.HasValidUrl()) {
                        g_sm.ApplyProviderUrl(parser.PublicUrl(), GetTickCount64());
                    }
                    if (g_sm.Snapshot().state == PortPeekCore::TunnelLifecycleState::Stopping ||
                        g_stopRequested.load()) {
                        g_sm.MarkStopped(L"Tunnel stopped.");
                    } else {
                        const std::wstring err = !parser.LastErrorHint().empty()
                            ? parser.LastErrorHint()
                            : (L"Tunnel provider exited unexpectedly (exit code " + std::to_wstring(exitCode) + L").");
                        g_sm.MarkFailed(err);
                    }
                    notifyExit = true;
                }
            }
            if (notifyExit) PostNotify();
            break;
        }

        // Check startup timeout
        bool timedOut = false;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_sessionSeq.load() == mySession && g_sm.IsActive()) {
                const auto before = g_sm.Snapshot().state;
                g_sm.Tick(GetTickCount64(), timeoutMs);
                if (before != g_sm.Snapshot().state &&
                    g_sm.Snapshot().state == PortPeekCore::TunnelLifecycleState::Failed) {
                    timedOut = true;
                }
            }
        }
        if (timedOut) {
            // Stop owned child on timeout so it cannot linger in the background.
            HANDLE hJob = nullptr, hP = nullptr, hPi = nullptr, hT = nullptr;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (g_sessionSeq.load() == mySession) {
                    hJob = g_hJob; g_hJob = nullptr;
                    hP = g_hProcess; g_hProcess = nullptr;
                    hPi = g_hReadPipe; g_hReadPipe = nullptr;
                }
            }
            if (hPi) CloseHandle(hPi);
            if (hJob) { TerminateJobObject(hJob, 0); CloseHandle(hJob); }
            if (hP) {
                DWORD ec = 0;
                if (GetExitCodeProcess(hP, &ec) && ec == STILL_ACTIVE) TerminateProcess(hP, 0);
                WaitForSingleObject(hP, 1000);
                CloseHandle(hP);
            }
            (void)hT;
            PostNotify();
            break;
        }

        Sleep(25);
    }

    return 0;
}

std::wstring QuoteArg(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

TunnelState ProjectStateLocked(const std::wstring& exePath) {
    const auto& snap = g_sm.Snapshot();
    TunnelState out;
    out.lifecycle = snap.state;
    out.isRunning = g_sm.IsActive();
    out.providerKind = snap.provider;
    out.provider = PortPeekCore::TunnelProviderLabel(snap.provider);
    out.port = snap.port;
    out.expectedPid = snap.expectedPid;
    out.expectedCreationTime = snap.expectedCreationTime;
    out.serviceKey = snap.serviceKey;
    out.serviceName = snap.serviceName;
    out.bindingAddress = g_activeBindingAddress;
    out.localDestination = snap.localDestination;
    out.publicUrl = snap.publicUrl;
    out.statusDetail = snap.statusDetail;
    out.errorMessage = snap.errorMessage;
    out.cloudflaredPath = exePath;
    out.providerInstalled = snap.providerInstalled;
    out.connectionReportedByProvider = snap.connectionReportedByProvider;
    out.externalReachabilityVerified = false;
    out.elapsedMs = snap.elapsedMs;
    return out;
}

bool StartTunnelInternal(const StartRequest& req,
                         const std::wstring& testExeOverride,
                         const std::wstring& testExtraArgs,
                         uint64_t timeoutMs,
                         bool simJobCreateFail,
                         bool simJobConfigFail,
                         bool simJobAssignFail,
                         std::wstring* outError) {
    auto rejectWithoutStoppingExisting = [&](const std::wstring& msg) -> bool {
        if (outError) *outError = msg;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_sm.IsActive()) {
            g_sm.MarkFailed(msg);
        }
        return false;
    };

    if (req.provider != PortPeekCore::TunnelProviderKind::Cloudflare) {
        return rejectWithoutStoppingExisting(
            L"Localtunnel is available as an explicit manual CLI command only. Copy and run it in your terminal.");
    }

    // 1. Resolve exact local destination from endpoint tuple (never hardcode 127.0.0.1!).
    const auto dest = PortPeekCore::ResolveTunnelDestination(
        req.isHttps, req.isUdp, req.isIpv6, req.bindingAddress, req.scopeId, req.port);
    if (!dest.valid) {
        return rejectWithoutStoppingExisting(dest.reason);
    }

    // 2. Enforce backend authorization independently of UI validation.
    PortPeekCore::TunnelAuthorizationInput auth;
    auth.serviceKey = req.serviceKey;
    auth.expectedPid = req.expectedPid;
    auth.expectedCreationTime = req.expectedCreationTime;
    auth.port = req.port;
    auth.isUdp = req.isUdp;
    auth.isDatabase = req.isDatabase;
    auth.isWindowsSystem = req.isWindowsSystem;
    auth.hasWebProtocol = req.hasWebProtocol;
    auth.explicitConsent = req.explicitConsent;
    auth.approvedDestination = req.approvedDestination;
    auth.resolvedDestination = dest.destinationUrl;
    const auto authRes = PortPeekCore::ValidateTunnelAuthorization(auth);
    if (!authRes.eligible) {
        return rejectWithoutStoppingExisting(authRes.reason);
    }

    // 3. Revalidate live endpoint identity immediately before launching.
    //    For every production managed tunnel start, a live revalidator callback is MANDATORY
    //    (cannot be omitted or bypassed). Isolated test-only launches may omit it.
    if (testExeOverride.empty() && !req.revalidateBeforeLaunch) {
        return rejectWithoutStoppingExisting(
            L"Fresh endpoint revalidation callback is required before starting a production tunnel.");
    }
    if (req.revalidateBeforeLaunch) {
        std::wstring reason;
        if (!req.revalidateBeforeLaunch(reason)) {
            return rejectWithoutStoppingExisting(
                reason.empty() ? L"Target service changed or exited before launch; refresh and retry." : reason);
        }
    }

    // 4. Locate & trust-check provider executable BEFORE stopping any existing healthy tunnel.
    const std::wstring exePath = !testExeOverride.empty()
        ? testExeOverride
        : FindCloudflaredExecutable(req.workspaceFolder);

    if (exePath.empty() || !FileExists(exePath)) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (!g_sm.IsActive()) {
                g_cachedCloudflaredPath.clear();
                g_sm.SetProviderAvailability(false, L"cloudflared is not installed on trusted PATH directories.");
            }
        }
        if (outError) *outError = L"cloudflared is not installed on trusted PATH directories.";
        return false;
    }
    if (testExeOverride.empty() &&
        !PortPeekCore::IsTrustedTunnelExecutablePath(exePath, req.workspaceFolder)) {
        return rejectWithoutStoppingExisting(L"Refusing to launch cloudflared from an untrusted or workspace-local path.");
    }

    // 5. All validation succeeded — stop any prior owned session before replacing it.
    StopActiveTunnel();

    // 6. Establish strict kill-on-close Job Object containment.
    HANDLE hJob = simJobCreateFail ? nullptr : CreateJobObjectW(nullptr, nullptr);
    bool jobConfigured = false;
    if (hJob && !simJobConfigFail) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        jobConfigured = SetInformationJobObject(
            hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)) != FALSE;
    }
    if (!hJob || !jobConfigured) {
        if (hJob) CloseHandle(hJob);
        const auto res = PortPeekCore::ValidateProviderContainment(hJob != nullptr, jobConfigured, false);
        return rejectWithoutStoppingExisting(res.reason);
    }

    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE hReadPipe = nullptr;
    HANDLE hWritePipe = nullptr;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        CloseHandle(hJob);
        return rejectWithoutStoppingExisting(L"Could not create output pipe for tunnel provider.");
    }
    if (!SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(hReadPipe);
        CloseHandle(hJob);
        return rejectWithoutStoppingExisting(L"Could not configure pipe handle inheritance.");
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;

    std::wstring cmdLine = QuoteArg(exePath) + L" tunnel --url " + dest.destinationUrl;
    if (!testExtraArgs.empty()) {
        cmdLine += L" " + testExtraArgs;
    }
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    PROCESS_INFORMATION pi{};
    const BOOL created = CreateProcessW(
        exePath.c_str(),
        cmdBuf.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED,
        nullptr,
        nullptr,
        &si,
        &pi);

    CloseHandle(hWritePipe);

    if (!created) {
        const DWORD err = GetLastError();
        CloseHandle(hReadPipe);
        CloseHandle(hJob);
        return rejectWithoutStoppingExisting(
            L"Failed to start tunnel provider (Windows error " + std::to_wstring(err) + L").");
    }

    // 7. Assign SUSPENDED child to kill-on-close Job Object BEFORE resuming!
    //    If assignment fails, terminate the suspended child and clean up — never resume uncontained!
    const bool jobAssigned = !simJobAssignFail && (AssignProcessToJobObject(hJob, pi.hProcess) != FALSE);
    if (!jobAssigned) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(hReadPipe);
        CloseHandle(hJob);
        const auto res = PortPeekCore::ValidateProviderContainment(true, true, false);
        return rejectWithoutStoppingExisting(res.reason);
    }

    // 8. Resume only after containment succeeded.
    const DWORD resumeRes = ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    if (resumeRes == static_cast<DWORD>(-1)) {
        TerminateJobObject(hJob, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hProcess);
        CloseHandle(hReadPipe);
        CloseHandle(hJob);
        return rejectWithoutStoppingExisting(L"Failed to resume contained tunnel provider process.");
    }

    const uint64_t sessionId = g_sessionSeq.fetch_add(1) + 1;
    g_stopRequested.store(false);

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_cachedCloudflaredPath = exePath;
        g_lastProviderCheckMs = GetTickCount64();
        g_notifyHwnd = req.notifyHwnd;
        g_notifyMsg = req.notifyMessage;
        g_activeBindingAddress = req.bindingAddress;
        g_activeTimeoutMs = timeoutMs;
        g_hJob = hJob;
        g_hProcess = pi.hProcess;
        g_hReadPipe = hReadPipe;
        g_sm.SetProviderAvailability(true);
        g_sm.BeginStart(req.port, req.serviceKey, req.serviceName, dest.destinationUrl,
                        req.expectedPid, req.expectedCreationTime, req.provider,
                        GetTickCount64());
        g_sm.MarkWaitingForUrl();
    }

    auto* ctx = new ReaderContext{ sessionId, hReadPipe, pi.hProcess, req.provider, timeoutMs };
    HANDLE hThread = CreateThread(nullptr, 0, ReaderThreadProc, ctx, 0, nullptr);
    if (!hThread) {
        delete ctx;
        StopActiveTunnel();
        return rejectWithoutStoppingExisting(L"Could not start tunnel output reader thread.");
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_hReaderThread = hThread;
    }

    PostNotify();
    return true;
}

} // namespace

std::wstring FindCloudflaredExecutable(const std::wstring& workspaceFolder) {
    std::vector<std::wstring> candidates;
    wchar_t pf[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH) > 0) {
        candidates.push_back(std::wstring(pf) + L"\\cloudflared\\cloudflared.exe");
    }
    wchar_t pfx86[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pfx86, MAX_PATH) > 0) {
        candidates.push_back(std::wstring(pfx86) + L"\\cloudflared\\cloudflared.exe");
    }
    wchar_t localApp[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH) > 0) {
        candidates.push_back(std::wstring(localApp) + L"\\Microsoft\\WinGet\\Links\\cloudflared.exe");
        candidates.push_back(std::wstring(localApp) + L"\\Programs\\cloudflared\\cloudflared.exe");
    }
    for (const auto& c : candidates) {
        if (PortPeekCore::IsTrustedTunnelExecutablePath(c, workspaceFolder) && FileExists(c)) {
            return c;
        }
    }

    const DWORD pathLen = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (pathLen == 0) return L"";
    std::wstring pathEnv(pathLen, L'\0');
    GetEnvironmentVariableW(L"PATH", &pathEnv[0], pathLen);
    if (!pathEnv.empty() && pathEnv.back() == L'\0') pathEnv.pop_back();

    size_t start = 0;
    while (start < pathEnv.size()) {
        size_t end = pathEnv.find(L';', start);
        if (end == std::wstring::npos) end = pathEnv.size();
        std::wstring dir = pathEnv.substr(start, end - start);
        start = end + 1;
        while (!dir.empty() && (dir.front() == L' ' || dir.front() == L'"')) dir.erase(dir.begin());
        while (!dir.empty() && (dir.back() == L' ' || dir.back() == L'"' || dir.back() == L'\\')) dir.pop_back();
        if (dir.size() < 3) continue;
        const std::wstring exe = dir + L"\\cloudflared.exe";
        if (PortPeekCore::IsTrustedTunnelExecutablePath(exe, workspaceFolder) && FileExists(exe)) {
            return exe;
        }
    }
    return L"";
}

TunnelState GetStatus(const std::wstring& workspaceFolder) {
    const uint64_t now = GetTickCount64();
    std::lock_guard<std::mutex> lock(g_mutex);

    if (!g_sm.IsActive() && (g_lastProviderCheckMs == 0 || (now - g_lastProviderCheckMs) > 10000)) {
        g_cachedCloudflaredPath = FindCloudflaredExecutable(workspaceFolder);
        g_lastProviderCheckMs = now;
        g_sm.SetProviderAvailability(!g_cachedCloudflaredPath.empty());
    }

    if (g_sm.IsActive()) {
        g_sm.Tick(now, g_activeTimeoutMs);
        if (g_hProcess) {
            DWORD ec = 0;
            if (GetExitCodeProcess(g_hProcess, &ec) && ec != STILL_ACTIVE) {
                if (g_sm.Snapshot().state == PortPeekCore::TunnelLifecycleState::Stopping) {
                    g_sm.MarkStopped(L"Tunnel stopped.");
                } else {
                    g_sm.MarkFailed(L"Tunnel provider exited unexpectedly (exit code " + std::to_wstring(ec) + L").");
                }
            }
        }
    }

    return ProjectStateLocked(g_cachedCloudflaredPath);
}

std::wstring GetCloudflareCliCommand(uint16_t port, bool isHttps) {
    return PortPeekCore::BuildCloudflareManualCommand(port, isHttps);
}

std::wstring GetCloudflareCliCommandForDestination(const std::wstring& destinationUrl) {
    return PortPeekCore::BuildCloudflareManualCommandForDestination(destinationUrl);
}

std::wstring GetLocaltunnelCliCommand(uint16_t port) {
    return PortPeekCore::BuildLocaltunnelManualCommand(port);
}

std::wstring GetNgrokCliCommand(uint16_t port) {
    return PortPeekCore::BuildNgrokManualCommand(port);
}

void StopActiveTunnel() {
    g_stopRequested.store(true);
    g_sessionSeq.fetch_add(1);

    HANDLE hJob = nullptr, hProc = nullptr, hPipe = nullptr, hThread = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_sm.IsActive()) {
            g_sm.BeginStopping();
        }
        CloseOwnedHandlesLocked(hJob, hProc, hPipe, hThread);
    }

    CleanupHandlesOutsideLock(hJob, hProc, hPipe, hThread, true);

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_sm.Snapshot().state == PortPeekCore::TunnelLifecycleState::Stopping ||
            g_sm.IsActive()) {
            g_sm.MarkStopped(L"Tunnel stopped.");
        }
    }
    PostNotify();
}

void ValidateSharedEndpoint(bool stillPresent, uint32_t currentPid, uint64_t currentCreationTime) {
    bool shouldStop = false;
    bool replaced = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_sm.IsActive()) return;
        const auto& snap = g_sm.Snapshot();
        if (!stillPresent) {
            shouldStop = true;
            replaced = false;
        } else if (snap.expectedPid != 0 && currentPid != snap.expectedPid) {
            shouldStop = true;
            replaced = true;
        } else if (snap.expectedCreationTime != 0 && currentCreationTime != 0 &&
                   currentCreationTime != snap.expectedCreationTime) {
            shouldStop = true;
            replaced = true;
        }
    }
    if (!shouldStop) return;

    g_stopRequested.store(true);
    g_sessionSeq.fetch_add(1);
    HANDLE hJob = nullptr, hProc = nullptr, hPipe = nullptr, hThread = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        CloseOwnedHandlesLocked(hJob, hProc, hPipe, hThread);
        if (replaced) g_sm.NotifyLocalServiceReplaced();
        else g_sm.NotifyLocalServiceStopped();
    }
    CleanupHandlesOutsideLock(hJob, hProc, hPipe, hThread, true);
    PostNotify();
}

bool StartTunnel(const StartRequest& req, std::wstring* outError) {
    return StartTunnelInternal(
        req, L"", L"",
        PortPeekCore::TunnelStateMachine::kDefaultStartupTimeoutMs,
        false, false, false, outError);
}

#ifdef PORTPEEK_ENABLE_TEST_HOOKS
bool StartTunnelForTesting(const StartRequest& req, const TestLaunchOptions& opts, std::wstring* outError) {
    return StartTunnelInternal(
        req, opts.fakeProviderExe, opts.extraArgs, opts.startupTimeoutMs,
        opts.simulateJobCreateFailure, opts.simulateJobConfigFailure, opts.simulateJobAssignFailure,
        outError);
}
#endif

} // namespace TunnelManager
