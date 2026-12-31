#pragma once

// Pure domain policy for LAN sharing, interface ranking, binding compatibility,
// IPv6 URL formatting, framework LAN-bind guidance, and integer-scaled QR layout.
// Zero Win32 or UI headers.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class LanInterfaceKind {
    PhysicalWifi,
    PhysicalEthernet,
    OtherPhysical,
    Vpn,
    Virtual,
    DockerOrWsl,
    Loopback,
    Disconnected,
    Unknown
};

inline const wchar_t* LanInterfaceKindLabel(LanInterfaceKind kind) {
    switch (kind) {
    case LanInterfaceKind::PhysicalWifi:     return L"Wi-Fi";
    case LanInterfaceKind::PhysicalEthernet: return L"Ethernet";
    case LanInterfaceKind::OtherPhysical:    return L"Physical";
    case LanInterfaceKind::Vpn:              return L"VPN";
    case LanInterfaceKind::Virtual:          return L"Virtual";
    case LanInterfaceKind::DockerOrWsl:      return L"Docker/WSL";
    case LanInterfaceKind::Loopback:         return L"Loopback";
    case LanInterfaceKind::Disconnected:     return L"Disconnected";
    default:                                 return L"Network";
    }
}

struct LanCandidate {
    std::wstring adapterName;
    std::wstring description;
    std::wstring address;
    bool isIpv6 = false;
    bool isUp = false;
    bool isLinkLocal = false;
    bool isLoopback = false;
    LanInterfaceKind kind = LanInterfaceKind::Unknown;
    int priority = 100; // Lower is better
};

// Classic Windows IF_TYPE values represented as plain integers to avoid header coupling:
// 71 = IF_TYPE_IEEE80211 (Wi-Fi), 6 = IF_TYPE_ETHERNET_CSMACD, 24 = IF_TYPE_SOFTWARE_LOOPBACK, 131 = IF_TYPE_TUNNEL
LanInterfaceKind ClassifyLanInterface(const std::wstring& adapterName,
                                      const std::wstring& description,
                                      std::uint32_t ifType,
                                      bool isUp);

int LanInterfacePriority(LanInterfaceKind kind, bool isIpv6);

// True if address is loopback (127.x.x.x, ::1, localhost, or IPv4-mapped loopback).
bool IsLoopbackBindAddress(const std::wstring& addr);

// True if address is wildcard (0.0.0.0, ::, *, empty).
bool IsWildcardBindAddress(const std::wstring& addr);

// Filters out disconnected, loopback, and link-local addresses and sorts by priority.
std::vector<LanCandidate> RankLanCandidates(const std::vector<LanCandidate>& input);

// Formats a valid URL, bracketing IPv6 literals per RFC 3986.
std::wstring FormatLanShareUrl(const std::wstring& scheme,
                               const std::wstring& address,
                               std::uint16_t port,
                               bool isIpv6);

enum class LanShareStatus {
    LocalhostOnly,
    EligibleLan,
    NetworkUnavailable,
    InterfaceUnavailable
};

struct FrameworkLanGuidance {
    bool recognized = false;
    std::wstring frameworkName;
    std::wstring exampleCommand;
    std::wstring note;
};

// Returns copyable LAN-bind guidance ONLY when the framework is reliably identified.
FrameworkLanGuidance GetFrameworkLanBindGuidance(const std::wstring& framework,
                                                 std::uint16_t port);

struct LanShareEvaluation {
    LanShareStatus status = LanShareStatus::NetworkUnavailable;
    bool hasHttpsNotice = false;
    bool reachabilityVerified = false; // Always false without active external verification
    std::wstring headline;
    std::wstring detail;
    std::wstring selectedAddress;
    std::wstring selectedAdapterLabel;
    bool selectedIsIpv6 = false;
    std::wstring url;
    std::vector<LanCandidate> eligibleCandidates;
    FrameworkLanGuidance guidance;
};

LanShareEvaluation EvaluateLanShare(const std::wstring& bindingAddress,
                                    std::uint16_t port,
                                    bool isHttps,
                                    const std::wstring& framework,
                                    const std::vector<LanCandidate>& allCandidates,
                                    const std::wstring& preferredAddress = L"");

// Crisp integer-scaled QR code layout with mandatory quiet zone.
struct QrPixelLayout {
    int moduleSizePx = 0;   // Integer pixels/DIPs per module
    int quietZoneModules = 4;
    float totalDrawSize = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    bool valid = false;
};

QrPixelLayout ComputeQrLayout(int matrixSize, float boxWidth, float boxHeight, int quietZoneModules = 4);

} // namespace PortPeekCore
