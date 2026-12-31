#include "core/tunnel_policy.h"

#include <algorithm>
#include <cctype>
#include <cwctype>

namespace PortPeekCore {

namespace {

std::wstring LowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::string LowerA(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::wstring NormalizePathW(std::wstring p) {
    std::replace(p.begin(), p.end(), L'/', L'\\');
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return LowerW(p);
}

bool IsHostChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-';
}

std::string ExtractMatchingUrl(const std::string& text, const char* suffix) {
    const std::string scheme = "https://";
    const std::string suf(suffix);
    size_t pos = 0;
    while ((pos = text.find(scheme, pos)) != std::string::npos) {
        const size_t hostStart = pos + scheme.size();
        size_t hostEnd = hostStart;
        while (hostEnd < text.size()) {
            const char c = text[hostEnd];
            if (IsHostChar(c) || c == '.') {
                ++hostEnd;
            } else {
                break;
            }
        }
        const std::string host = LowerA(text.substr(hostStart, hostEnd - hostStart));
        if (host.size() > suf.size() &&
            host.compare(host.size() - suf.size(), suf.size(), suf) == 0) {
            const std::string candidate = "https://" + host;
            // Ensure no trailing unexpected path/auth chars attached directly (like '@')
            if (hostEnd < text.size() && text[hostEnd] == '@') {
                pos = hostEnd + 1;
                continue;
            }
            // Ensure subdomain isn't empty / doesn't start/end with '-' or '.'
            const std::string sub = host.substr(0, host.size() - suf.size());
            if (!sub.empty() && sub.front() != '-' && sub.front() != '.' &&
                sub.back() != '-' && sub.back() != '.' &&
                sub.find("..") == std::string::npos) {
                return candidate;
            }
        }
        pos = hostStart;
    }
    return {};
}

} // namespace

TunnelEligibility EvaluateTunnelEligibility(std::uint16_t port,
                                            bool isUdp,
                                            bool isDatabase,
                                            bool isWindowsSystem,
                                            bool hasWebProtocol) {
    if (port == 0) {
        return { false, L"No valid port is selected." };
    }
    if (isUdp) {
        return { false, L"UDP bindings cannot be shared via HTTP public tunnels." };
    }
    if (isWindowsSystem) {
        return { false, L"Windows system services cannot be shared publicly." };
    }
    if (isDatabase) {
        return { false, L"Database services are excluded from ordinary public web sharing." };
    }
    if (!hasWebProtocol) {
        return { false, L"Only HTTP/HTTPS web services are eligible for public tunnels." };
    }
    return { true, L"" };
}

namespace {

std::wstring TrimStripBrackets(std::wstring addr) {
    while (!addr.empty() && std::iswspace(addr.front())) addr.erase(addr.begin());
    while (!addr.empty() && std::iswspace(addr.back())) addr.pop_back();
    if (addr.size() >= 2 && addr.front() == L'[' && addr.back() == L']') {
        addr = addr.substr(1, addr.size() - 2);
    }
    return addr;
}

bool IsValidIpLiteralChars(const std::wstring& s, bool ipv6) {
    if (s.empty() || s.size() > 64) return false;
    for (wchar_t c : s) {
        if (ipv6) {
            const bool ok = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') ||
                            (c >= L'A' && c <= L'F') || c == L':' || c == L'.';
            if (!ok) return false;
        } else {
            const bool ok = (c >= L'0' && c <= L'9') || c == L'.';
            if (!ok) return false;
        }
    }
    return true;
}

} // namespace

TunnelDestinationResult ResolveTunnelDestination(bool isHttps,
                                                 bool isUdp,
                                                 bool isIpv6,
                                                 const std::wstring& bindingAddress,
                                                 std::uint32_t scopeId,
                                                 std::uint16_t port) {
    TunnelDestinationResult res;
    res.bindingAddress = bindingAddress;
    if (port == 0) {
        res.reason = L"Port must be between 1 and 65535.";
        return res;
    }
    if (isUdp) {
        res.reason = L"UDP endpoints are not eligible for HTTP public tunnels.";
        return res;
    }

    const std::wstring clean = TrimStripBrackets(bindingAddress);
    if (clean.empty()) {
        res.reason = L"Endpoint binding address is missing; refusing to guess 127.0.0.1.";
        return res;
    }
    const std::wstring low = LowerW(clean);
    const std::wstring scheme = isHttps ? L"https" : L"http";
    const std::wstring portStr = std::to_wstring(port);

    // Reject link-local scoped IPv6 bindings (fe80::...%zone) because tunnels cannot safely target scoped interfaces.
    if (low.find(L'%') != std::wstring::npos || scopeId != 0 || low.rfind(L"fe80:", 0) == 0) {
        res.reason = L"Link-local or scoped IPv6 bindings cannot be targeted safely by a public tunnel.";
        return res;
    }

    const bool looksIpv6 = isIpv6 || (clean.find(L':') != std::wstring::npos);
    res.isIpv6 = looksIpv6;

    if (!looksIpv6) {
        if (!IsValidIpLiteralChars(clean, false)) {
            res.reason = L"Endpoint binding address is not a valid IPv4 literal.";
            return res;
        }
        if (clean == L"0.0.0.0") {
            res.valid = true;
            res.isWildcard = true;
            res.isLoopback = true;
            res.destinationUrl = scheme + L"://127.0.0.1:" + portStr;
            res.displayLabel = res.destinationUrl + L" (from wildcard 0.0.0.0)";
            return res;
        }
        res.valid = true;
        res.isLoopback = (clean.rfind(L"127.", 0) == 0);
        res.destinationUrl = scheme + L"://" + clean + L":" + portStr;
        res.displayLabel = res.destinationUrl + (res.isLoopback ? L" (loopback)" : L" (bound interface)");
        return res;
    }

    // IPv6 literal
    if (!IsValidIpLiteralChars(clean, true)) {
        res.reason = L"Endpoint binding address is not a valid IPv6 literal.";
        return res;
    }
    if (low == L"::") {
        res.valid = true;
        res.isWildcard = true;
        res.isLoopback = true;
        res.destinationUrl = scheme + L"://[::1]:" + portStr;
        res.displayLabel = res.destinationUrl + L" (from wildcard ::)";
        return res;
    }
    if (low == L"::ffff:127.0.0.1") {
        res.valid = true;
        res.isLoopback = true;
        res.destinationUrl = scheme + L"://127.0.0.1:" + portStr;
        res.displayLabel = res.destinationUrl + L" (IPv4-mapped loopback)";
        return res;
    }
    res.valid = true;
    res.isLoopback = (low == L"::1");
    res.destinationUrl = scheme + L"://[" + clean + L"]:" + portStr;
    res.displayLabel = res.destinationUrl + (res.isLoopback ? L" (IPv6 loopback)" : L" (IPv6 interface)");
    return res;
}

TunnelEligibility ValidateTunnelAuthorization(const TunnelAuthorizationInput& input) {
    if (!input.explicitConsent) {
        return { false, L"Explicit user consent is required before starting a public tunnel." };
    }
    if (input.serviceKey.empty()) {
        return { false, L"A stable selected service identity is required; port-only tunneling is disabled." };
    }
    if (input.expectedPid == 0 || input.expectedCreationTime == 0) {
        return { false, L"Verified process identity (PID and creation time) is unavailable." };
    }
    auto elig = EvaluateTunnelEligibility(
        input.port, input.isUdp, input.isDatabase, input.isWindowsSystem, input.hasWebProtocol);
    if (!elig.eligible) return elig;
    if (input.resolvedDestination.empty() || input.approvedDestination.empty()) {
        return { false, L"An approved local destination URL is required." };
    }
    if (LowerW(input.resolvedDestination) != LowerW(input.approvedDestination)) {
        return { false, L"Resolved destination changed since approval; refresh and re-confirm." };
    }
    return { true, L"" };
}

TunnelEligibility ValidateProviderContainment(bool jobCreated,
                                              bool jobConfigured,
                                              bool jobAssigned) {
    if (!jobCreated) {
        return { false, L"Could not create Job Object for tunnel process containment." };
    }
    if (!jobConfigured) {
        return { false, L"Could not configure kill-on-close policy for tunnel Job Object." };
    }
    if (!jobAssigned) {
        return { false, L"Could not assign tunnel provider process to Job Object; aborted before resume." };
    }
    return { true, L"" };
}

bool ValidateTunnelPublicUrl(const std::string& url, TunnelProviderKind provider) {
    if (url.empty() || url.size() > 256) return false;
    for (unsigned char c : url) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    if (url.find('@') != std::string::npos ||
        url.find('?') != std::string::npos ||
        url.find('#') != std::string::npos) {
        return false;
    }
    const std::string scheme = "https://";
    if (LowerA(url.substr(0, scheme.size())) != scheme) return false;

    std::string host = LowerA(url.substr(scheme.size()));
    while (!host.empty() && host.back() == '/') host.pop_back();
    if (host.find('/') != std::string::npos || host.find(':') != std::string::npos) return false;

    const std::string suffix = (provider == TunnelProviderKind::Cloudflare)
        ? ".trycloudflare.com"
        : ".loca.lt";
    if (host.size() <= suffix.size()) return false;
    if (host.compare(host.size() - suffix.size(), suffix.size(), suffix) != 0) return false;

    const std::string sub = host.substr(0, host.size() - suffix.size());
    if (sub.empty() || sub.front() == '-' || sub.back() == '-' ||
        sub.front() == '.' || sub.back() == '.' ||
        sub.find("..") != std::string::npos) {
        return false;
    }
    for (char c : sub) {
        if (!IsHostChar(c) && c != '.') return false;
    }
    return true;
}

bool ValidateTunnelPublicUrlW(const std::wstring& url, TunnelProviderKind provider) {
    if (url.empty() || url.size() > 256) return false;
    std::string ascii;
    ascii.reserve(url.size());
    for (wchar_t wc : url) {
        if (wc <= 0x20 || wc >= 0x7F) return false;
        ascii.push_back(static_cast<char>(wc));
    }
    return ValidateTunnelPublicUrl(ascii, provider);
}

bool IsTrustedTunnelExecutablePath(const std::wstring& exePath,
                                   const std::wstring& workspaceFolder) {
    if (exePath.size() < 6) return false;
    for (wchar_t c : exePath) {
        if (c < 0x20) return false;
    }
    // Must be absolute Windows drive path (e.g. C:\...) and reject UNC or relative paths
    if (!((exePath[0] >= L'A' && exePath[0] <= L'Z') || (exePath[0] >= L'a' && exePath[0] <= L'z')) ||
        exePath[1] != L':' || (exePath[2] != L'\\' && exePath[2] != L'/')) {
        return false;
    }
    if (exePath.find(L"..") != std::wstring::npos) return false;
    const std::wstring norm = NormalizePathW(exePath);
    if (norm.size() < 4 || norm.compare(norm.size() - 4, 4, L".exe") != 0) return false;

    if (!workspaceFolder.empty()) {
        const std::wstring ws = NormalizePathW(workspaceFolder);
        if (!ws.empty() && norm.rfind(ws, 0) == 0 &&
            (norm.size() == ws.size() || norm[ws.size()] == L'\\')) {
            return false; // Reject workspace-local executable!
        }
    }
    return true;
}

std::wstring BuildCloudflareManualCommand(std::uint16_t port, bool isHttps) {
    const std::wstring scheme = isHttps ? L"https" : L"http";
    return L"cloudflared tunnel --url " + scheme + L"://127.0.0.1:" + std::to_wstring(port);
}

std::wstring BuildCloudflareManualCommandForDestination(const std::wstring& destinationUrl) {
    if (destinationUrl.empty()) return L"";
    return L"cloudflared tunnel --url " + destinationUrl;
}

std::wstring BuildLocaltunnelManualCommand(std::uint16_t port) {
    return L"npx localtunnel --port " + std::to_wstring(port);
}

std::wstring BuildNgrokManualCommand(std::uint16_t port) {
    return L"ngrok http " + std::to_wstring(port);
}

void TunnelOutputParser::Reset() {
    m_buffer.clear();
    m_url.clear();
    m_connectionEstablished = false;
    m_lastErrorHint.clear();
}

bool TunnelOutputParser::Feed(const char* data, size_t length, TunnelProviderKind provider) {
    if (!data || length == 0) return false;
    bool changed = false;

    m_buffer.append(data, length);
    if (m_buffer.size() > kMaxBufferBytes) {
        m_buffer.erase(0, m_buffer.size() - (kMaxBufferBytes / 2));
    }

    if (m_url.empty()) {
        const char* suffix = (provider == TunnelProviderKind::Cloudflare)
            ? ".trycloudflare.com"
            : ".loca.lt";
        const std::string found = ExtractMatchingUrl(m_buffer, suffix);
        if (!found.empty() && ValidateTunnelPublicUrl(found, provider)) {
            m_url.assign(found.begin(), found.end());
            changed = true;
        }
    }

    const std::string lower = LowerA(m_buffer);
    if (!m_connectionEstablished) {
        if (provider == TunnelProviderKind::Cloudflare) {
            if (lower.find("registered tunnel connection") != std::string::npos) {
                m_connectionEstablished = true;
                changed = true;
            }
        } else {
            if (lower.find("your url is:") != std::string::npos && !m_url.empty()) {
                m_connectionEstablished = true;
                changed = true;
            }
        }
    }

    if (m_lastErrorHint.empty()) {
        if (lower.find("failed to request quick tunnel") != std::string::npos) {
            m_lastErrorHint = L"Cloudflare declined the quick tunnel request.";
            changed = true;
        } else if (lower.find("cannot find module") != std::string::npos ||
                   lower.find("is not recognized") != std::string::npos) {
            m_lastErrorHint = L"Tunnel provider command could not be executed.";
            changed = true;
        } else if (lower.find("address already in use") != std::string::npos) {
            m_lastErrorHint = L"Local port conflict reported by provider.";
            changed = true;
        }
    }

    return changed;
}

void TunnelStateMachine::SetProviderAvailability(bool installed, const std::wstring& unavailableReason) {
    m_snap.providerInstalled = installed;
    if (!IsActive()) {
        if (installed) {
            if (m_snap.state == TunnelLifecycleState::Unavailable) {
                m_snap.state = TunnelLifecycleState::Ready;
                m_snap.errorMessage.clear();
            }
        } else {
            m_snap.state = TunnelLifecycleState::Unavailable;
            m_snap.errorMessage = unavailableReason.empty()
                ? L"cloudflared is not installed or not found on trusted PATH directories."
                : unavailableReason;
        }
    }
}

bool TunnelStateMachine::BeginStart(std::uint16_t port,
                                    const std::wstring& serviceKey,
                                    const std::wstring& serviceName,
                                    const std::wstring& localDestination,
                                    std::uint32_t expectedPid,
                                    std::uint64_t expectedCreationTime,
                                    TunnelProviderKind provider,
                                    std::uint64_t nowMs) {
    if (!m_snap.providerInstalled || port == 0) {
        m_snap.state = TunnelLifecycleState::Unavailable;
        return false;
    }
    m_snap.state = TunnelLifecycleState::Starting;
    m_snap.provider = provider;
    m_snap.port = port;
    m_snap.serviceKey = serviceKey;
    m_snap.serviceName = serviceName;
    m_snap.localDestination = localDestination;
    m_snap.expectedPid = expectedPid;
    m_snap.expectedCreationTime = expectedCreationTime;
    m_snap.publicUrl.clear();
    m_snap.errorMessage.clear();
    m_snap.statusDetail = L"Starting tunnel provider\u2026";
    m_snap.connectionReportedByProvider = false;
    m_snap.externalReachabilityVerified = false;
    m_snap.startedAtMs = nowMs;
    m_snap.elapsedMs = 0;
    return true;
}

void TunnelStateMachine::MarkWaitingForUrl() {
    if (m_snap.state == TunnelLifecycleState::Starting) {
        m_snap.state = TunnelLifecycleState::WaitingForUrl;
        m_snap.statusDetail = L"Waiting for provider to assign a public URL\u2026";
    }
}

bool TunnelStateMachine::ApplyProviderUrl(const std::wstring& url, std::uint64_t nowMs) {
    if (!IsActive() || m_snap.state == TunnelLifecycleState::Stopping) return false;
    if (!ValidateTunnelPublicUrlW(url, m_snap.provider)) {
        m_snap.state = TunnelLifecycleState::Failed;
        m_snap.errorMessage = L"Provider emitted an invalid or untrusted public URL.";
        m_snap.publicUrl.clear();
        return false;
    }
    m_snap.publicUrl = url;
    m_snap.state = TunnelLifecycleState::Running;
    m_snap.statusDetail = m_snap.connectionReportedByProvider
        ? L"Provider reports connection established (external reachability not verified)"
        : L"Public URL assigned (waiting for provider connection confirmation)";
    if (nowMs >= m_snap.startedAtMs) m_snap.elapsedMs = nowMs - m_snap.startedAtMs;
    return true;
}

void TunnelStateMachine::MarkConnectionEstablished(std::uint64_t nowMs) {
    if (!IsActive()) return;
    m_snap.connectionReportedByProvider = true;
    if (!m_snap.publicUrl.empty()) {
        m_snap.state = TunnelLifecycleState::Running;
        m_snap.statusDetail = L"Provider reports connection established (external reachability not verified)";
    }
    if (nowMs >= m_snap.startedAtMs) m_snap.elapsedMs = nowMs - m_snap.startedAtMs;
}

void TunnelStateMachine::BeginStopping() {
    if (IsActive()) {
        m_snap.state = TunnelLifecycleState::Stopping;
        m_snap.statusDetail = L"Stopping owned tunnel process\u2026";
    }
}

void TunnelStateMachine::MarkStopped(const std::wstring& reason) {
    m_snap.state = TunnelLifecycleState::Stopped;
    m_snap.publicUrl.clear();
    m_snap.connectionReportedByProvider = false;
    m_snap.externalReachabilityVerified = false;
    m_snap.statusDetail = reason;
    m_snap.errorMessage.clear();
}

void TunnelStateMachine::MarkFailed(const std::wstring& reason) {
    m_snap.state = TunnelLifecycleState::Failed;
    m_snap.publicUrl.clear();
    m_snap.connectionReportedByProvider = false;
    m_snap.externalReachabilityVerified = false;
    m_snap.errorMessage = reason;
    m_snap.statusDetail = L"Tunnel failed";
}

void TunnelStateMachine::Tick(std::uint64_t nowMs, std::uint64_t timeoutMs) {
    if (!IsActive()) return;
    if (nowMs >= m_snap.startedAtMs) {
        m_snap.elapsedMs = nowMs - m_snap.startedAtMs;
    }
    if ((m_snap.state == TunnelLifecycleState::Starting ||
         m_snap.state == TunnelLifecycleState::WaitingForUrl) &&
        m_snap.elapsedMs >= timeoutMs) {
        MarkFailed(L"Timed out waiting for the tunnel provider to assign a public URL.");
    }
}

void TunnelStateMachine::NotifyLocalServiceStopped() {
    if (IsActive()) {
        MarkFailed(L"The local service stopped; tunnel was closed to avoid exposing an empty port.");
    }
}

void TunnelStateMachine::NotifyLocalServiceReplaced() {
    if (IsActive()) {
        MarkFailed(L"The local service on this port changed identity; tunnel was stopped for safety.");
    }
}

} // namespace PortPeekCore
