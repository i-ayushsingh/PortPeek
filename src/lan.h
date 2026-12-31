#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/lan_policy.h"

namespace LanUtil {

struct LanInterface {
    std::wstring adapterName;
    std::wstring description;
    std::wstring ipv4Address; // Preserved for backward compatibility (contains IPv4 or IPv6 when queried via EnumerateLanCandidates)
    bool isWifi = false;
    bool isIpv6 = false;
    PortPeekCore::LanInterfaceKind kind = PortPeekCore::LanInterfaceKind::Unknown;
};

// Enumerates all active/operational IPv4 and IPv6 unicast candidates using Windows GetAdaptersAddresses.
// Never synthesizes 127.0.0.1 as a LAN candidate.
std::vector<PortPeekCore::LanCandidate> EnumerateLanCandidates();

// Finds the best active local network IPv4 address (empty string if none available — never returns 127.0.0.1).
std::wstring GetPrimaryLanIpv4(bool allowHostnameFallback = false);

// Evaluates LAN sharing eligibility and returns ranked candidate interfaces for an endpoint.
PortPeekCore::LanShareEvaluation EvaluateEndpointLanShare(
    const std::wstring& bindingAddress,
    uint16_t port,
    bool isHttps,
    const std::wstring& framework = L"",
    const std::wstring& preferredAddress = L"");

// Formats a full Mobile LAN test URL (returns empty string if no LAN IP is available).
std::wstring FormatLanUrl(uint16_t port, const std::wstring& protocol = L"http");

} // namespace LanUtil
