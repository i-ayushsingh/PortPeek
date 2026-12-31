#pragma once

// Quick Share Details plain-text formatter (Batch 6 Milestone 6F).
// Strictly omits unavailable fields, private paths, secrets, tokens,
// command lines, tunnel URLs, and hostnames. Zero Win32 or UI headers.

#include <cstdint>
#include <string>

namespace PortPeekCore {

struct QuickShareDetailsInput {
    std::wstring displayName;
    std::wstring localUrl;          // Only populated for web-eligible TCP services
    std::wstring framework;
    std::wstring runtime;
    std::wstring transport;         // "TCP" or "UDP"
    std::uint16_t port = 0;
    std::wstring verificationStatus; // e.g. "HTTP verified", "Listening (unverified)"
    bool isWebEligible = false;
};

std::wstring FormatQuickShareDetails(const QuickShareDetailsInput& in);

} // namespace PortPeekCore
