#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>

#include "core/tunnel_policy.h"

namespace TunnelManager {

// UI-friendly status snapshot projecting TunnelStateMachine.
struct TunnelState {
    bool isRunning = false; // True only when actively running (Starting/WaitingForUrl/Running/Stopping)
    PortPeekCore::TunnelLifecycleState lifecycle = PortPeekCore::TunnelLifecycleState::Unavailable;
    PortPeekCore::TunnelProviderKind providerKind = PortPeekCore::TunnelProviderKind::Cloudflare;
    uint16_t port = 0;
    uint32_t expectedPid = 0;
    uint64_t expectedCreationTime = 0;
    std::wstring serviceKey;
    std::wstring serviceName;
    std::wstring bindingAddress;
    std::wstring localDestination;
    std::wstring publicUrl;
    std::wstring provider;
    std::wstring statusDetail;
    std::wstring errorMessage;
    std::wstring cloudflaredPath;
    bool providerInstalled = false;
    bool connectionReportedByProvider = false;
    bool externalReachabilityVerified = false;
    uint64_t elapsedMs = 0;
};

struct StartRequest {
    HWND notifyHwnd = nullptr;
    UINT notifyMessage = 0;

    // Required stable identity & authorization fields (port-only start is refused).
    uint16_t port = 0;
    bool isHttps = false;
    bool isUdp = false;
    bool isIpv6 = false;
    bool isDatabase = false;
    bool isWindowsSystem = false;
    bool hasWebProtocol = false;
    bool explicitConsent = false;
    uint32_t scopeId = 0;
    std::wstring bindingAddress;
    std::wstring approvedDestination;
    std::wstring serviceKey;
    std::wstring serviceName;
    std::wstring workspaceFolder;
    uint32_t expectedPid = 0;
    uint64_t expectedCreationTime = 0;
    PortPeekCore::TunnelProviderKind provider = PortPeekCore::TunnelProviderKind::Cloudflare;

    // Optional synchronous pre-launch revalidation callback (must confirm the exact
    // owner PID + creation time still own the selected binding right before launch).
    std::function<bool(std::wstring& outReason)> revalidateBeforeLaunch;
};

// Safe provider discovery: checks trusted PATH directories and standard install locations.
// Rejects workspace-local binaries to prevent accidental execution of untrusted repo files.
std::wstring FindCloudflaredExecutable(const std::wstring& workspaceFolder = L"");

// Returns current tunnel status snapshot (no blocking process waits, no handle leaks).
TunnelState GetStatus(const std::wstring& workspaceFolder = L"");

// Starts an explicitly consented Cloudflare Quick Tunnel using owned handles and a
// strictly verified kill-on-close Job Object.
// NEVER silently falls back to `npx --yes localtunnel`.
// NEVER auto-copies URLs to the clipboard from background threads.
// NEVER stops an already-running tunnel if the new StartRequest fails validation.
bool StartTunnel(const StartRequest& req, std::wstring* outError = nullptr);

// Stops the active PortPeek-owned tunnel session cleanly (bounded wait, Job Object cleanup).
// Never terminates unrelated cloudflared/node/npx processes.
void StopActiveTunnel();

// Checks whether the currently shared local service stopped or changed identity.
// If so, safely stops the owned tunnel and records the reason.
void ValidateSharedEndpoint(bool stillPresent, uint32_t currentPid, uint64_t currentCreationTime);

// Formats manual CLI commands for explicit user copy/run.
std::wstring GetCloudflareCliCommand(uint16_t port, bool isHttps = false);
std::wstring GetCloudflareCliCommandForDestination(const std::wstring& destinationUrl);
std::wstring GetLocaltunnelCliCommand(uint16_t port);
std::wstring GetNgrokCliCommand(uint16_t port);

#ifdef PORTPEEK_ENABLE_TEST_HOOKS
// Isolated test-only hooks (excluded from distributed production builds).
struct TestLaunchOptions {
    std::wstring fakeProviderExe;
    std::wstring extraArgs;
    uint64_t startupTimeoutMs = 25000;
    bool simulateJobAssignFailure = false;
    bool simulateJobCreateFailure = false;
    bool simulateJobConfigFailure = false;
};
bool StartTunnelForTesting(const StartRequest& req, const TestLaunchOptions& opts, std::wstring* outError = nullptr);
#endif

} // namespace TunnelManager
