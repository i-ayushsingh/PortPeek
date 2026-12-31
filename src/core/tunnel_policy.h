#pragma once

// Pure domain policy and state machine for PortPeek public tunnels.
// Enforces explicit consent, strict URL validation, bounded chunk parsing,
// endpoint eligibility, untrusted-workspace executable rejection, and honest
// lifecycle state transitions. Zero Win32 or UI headers.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class TunnelProviderKind {
    Cloudflare,
    Localtunnel
};

inline const wchar_t* TunnelProviderLabel(TunnelProviderKind kind) {
    switch (kind) {
    case TunnelProviderKind::Cloudflare:  return L"Cloudflare Quick Tunnel";
    case TunnelProviderKind::Localtunnel: return L"Localtunnel (manual CLI)";
    default:                              return L"Public Tunnel";
    }
}

enum class TunnelLifecycleState {
    Unavailable,
    Ready,
    Starting,
    WaitingForUrl,
    Running,
    Stopping,
    Stopped,
    Failed
};

inline const wchar_t* TunnelStateLabel(TunnelLifecycleState st) {
    switch (st) {
    case TunnelLifecycleState::Unavailable:   return L"Unavailable";
    case TunnelLifecycleState::Ready:         return L"Ready";
    case TunnelLifecycleState::Starting:      return L"Starting";
    case TunnelLifecycleState::WaitingForUrl: return L"Waiting for URL";
    case TunnelLifecycleState::Running:       return L"Running";
    case TunnelLifecycleState::Stopping:      return L"Stopping";
    case TunnelLifecycleState::Stopped:       return L"Stopped";
    case TunnelLifecycleState::Failed:        return L"Failed";
    default:                                  return L"Unknown";
    }
}

struct TunnelEligibility {
    bool eligible = false;
    std::wstring reason;
};

TunnelEligibility EvaluateTunnelEligibility(std::uint16_t port,
                                            bool isUdp,
                                            bool isDatabase,
                                            bool isWindowsSystem,
                                            bool hasWebProtocol);

// Exact local destination resolved from a verified listener endpoint.
struct TunnelDestinationResult {
    bool valid = false;
    std::wstring destinationUrl;     // Exact URL passed to provider (e.g. http://127.0.0.1:4321 or http://[::1]:5173)
    std::wstring displayLabel;       // Transparent label disclosing wildcard mapping if applicable
    std::wstring bindingAddress;     // Original listener binding address
    bool isIpv6 = false;
    bool isLoopback = false;
    bool isWildcard = false;
    std::wstring reason;             // Non-empty on failure
};

// Resolves the exact tunnel local destination from endpoint tuple fields.
// Preserves address family, specific IPv4/IPv6 binding addresses, and verified HTTP/HTTPS scheme.
// Rejects UDP, port 0, link-local scoped IPv6 zones, and invalid/control-char addresses.
TunnelDestinationResult ResolveTunnelDestination(bool isHttps,
                                                 bool isUdp,
                                                 bool isIpv6,
                                                 const std::wstring& bindingAddress,
                                                 std::uint32_t scopeId,
                                                 std::uint16_t port);

struct TunnelAuthorizationInput {
    std::wstring serviceKey;
    std::uint32_t expectedPid = 0;
    std::uint64_t expectedCreationTime = 0;
    std::uint16_t port = 0;
    bool isUdp = false;
    bool isDatabase = false;
    bool isWindowsSystem = false;
    bool hasWebProtocol = false;
    bool explicitConsent = false;
    std::wstring approvedDestination;
    std::wstring resolvedDestination;
};

// Backend-authoritative guard enforcing stable identity, eligibility, destination match, and consent.
TunnelEligibility ValidateTunnelAuthorization(const TunnelAuthorizationInput& input);

// Validates that Job Object containment was fully established before resuming provider child.
TunnelEligibility ValidateProviderContainment(bool jobCreated,
                                              bool jobConfigured,
                                              bool jobAssigned);

// Validates a public tunnel URL emitted by a provider.
// Strictly requires HTTPS, matching provider domain, safe hostname chars,
// no credentials/control chars/query injection, bounded length.
bool ValidateTunnelPublicUrl(const std::string& url, TunnelProviderKind provider);
bool ValidateTunnelPublicUrlW(const std::wstring& url, TunnelProviderKind provider);

// Rejects empty, relative, workspace-local, non-.exe, or control-char executable paths.
bool IsTrustedTunnelExecutablePath(const std::wstring& exePath,
                                   const std::wstring& workspaceFolder);

// Manual copyable CLI commands (never silently executed).
std::wstring BuildCloudflareManualCommand(std::uint16_t port, bool isHttps = false);
std::wstring BuildCloudflareManualCommandForDestination(const std::wstring& destinationUrl);
std::wstring BuildLocaltunnelManualCommand(std::uint16_t port);
std::wstring BuildNgrokManualCommand(std::uint16_t port);

// Incremental bounded stdout/stderr parser handling partial reads and bursts.
class TunnelOutputParser {
public:
    static constexpr size_t kMaxBufferBytes = 16384;

    void Reset();
    // Feeds raw bytes from provider stdout/stderr. Returns true if state changed
    // (a valid public URL was discovered or provider reported connection established).
    bool Feed(const char* data, size_t length, TunnelProviderKind provider);

    bool HasValidUrl() const { return !m_url.empty(); }
    const std::wstring& PublicUrl() const { return m_url; }
    bool ConnectionEstablished() const { return m_connectionEstablished; }
    const std::wstring& LastErrorHint() const { return m_lastErrorHint; }

private:
    std::string m_buffer;
    std::wstring m_url;
    bool m_connectionEstablished = false;
    std::wstring m_lastErrorHint;
};

// Pure state snapshot for the tunnel UI and tests.
struct TunnelSnapshot {
    TunnelLifecycleState state = TunnelLifecycleState::Unavailable;
    TunnelProviderKind provider = TunnelProviderKind::Cloudflare;
    std::uint16_t port = 0;
    std::uint64_t expectedCreationTime = 0;
    std::uint32_t expectedPid = 0;
    std::wstring serviceKey;
    std::wstring serviceName;
    std::wstring localDestination;
    std::wstring publicUrl;
    std::wstring statusDetail;
    std::wstring errorMessage;
    bool providerInstalled = false;
    bool connectionReportedByProvider = false;
    bool externalReachabilityVerified = false; // Never fabricated true locally
    std::uint64_t startedAtMs = 0;
    std::uint64_t elapsedMs = 0;
};

class TunnelStateMachine {
public:
    static constexpr std::uint64_t kDefaultStartupTimeoutMs = 25000;

    void SetProviderAvailability(bool installed, const std::wstring& unavailableReason = L"");
    bool BeginStart(std::uint16_t port,
                    const std::wstring& serviceKey,
                    const std::wstring& serviceName,
                    const std::wstring& localDestination,
                    std::uint32_t expectedPid,
                    std::uint64_t expectedCreationTime,
                    TunnelProviderKind provider,
                    std::uint64_t nowMs);
    void MarkWaitingForUrl();
    bool ApplyProviderUrl(const std::wstring& url, std::uint64_t nowMs);
    void MarkConnectionEstablished(std::uint64_t nowMs);
    void BeginStopping();
    void MarkStopped(const std::wstring& reason = L"Tunnel stopped.");
    void MarkFailed(const std::wstring& reason);
    void Tick(std::uint64_t nowMs, std::uint64_t timeoutMs = kDefaultStartupTimeoutMs);
    void NotifyLocalServiceStopped();
    void NotifyLocalServiceReplaced();

    const TunnelSnapshot& Snapshot() const { return m_snap; }
    bool IsActive() const {
        return m_snap.state == TunnelLifecycleState::Starting ||
               m_snap.state == TunnelLifecycleState::WaitingForUrl ||
               m_snap.state == TunnelLifecycleState::Running ||
               m_snap.state == TunnelLifecycleState::Stopping;
    }

private:
    TunnelSnapshot m_snap;
};

} // namespace PortPeekCore
