#pragma once

// Pure Free Port Finder domain logic with injectable local socket bind checker.
// Zero Win32 or UI headers.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class PortAvailability {
    AvailableAtCheckTime,
    Occupied,
    AccessDenied,
    ReservedOrExcluded,
    UnsupportedBinding,
    InvalidPort,
    UnknownError
};

inline const wchar_t* PortAvailabilityLabel(PortAvailability st) {
    switch (st) {
    case PortAvailability::AvailableAtCheckTime: return L"Available now";
    case PortAvailability::Occupied:             return L"Occupied";
    case PortAvailability::AccessDenied:         return L"Access denied";
    case PortAvailability::ReservedOrExcluded:   return L"Reserved / excluded";
    case PortAvailability::UnsupportedBinding:   return L"Unsupported binding";
    case PortAvailability::InvalidPort:          return L"Invalid port";
    default:                                     return L"Check failed";
    }
}

struct PortCheckOutcome {
    std::uint16_t port = 0;
    PortAvailability status = PortAvailability::UnknownError;
    std::wstring bindingAddress = L"127.0.0.1";
    std::wstring detail;
    std::wstring ownerHint; // Optional observation from discovery snapshot
};

class ILocalPortBindChecker {
public:
    virtual ~ILocalPortBindChecker() = default;
    // Attempts an ephemeral bind on (bindingAddress, port) and releases the socket immediately.
    virtual PortAvailability CheckTcpBind(const std::wstring& bindingAddress, std::uint16_t port) = 0;
};

struct FreePortQueryResult {
    PortCheckOutcome requested;
    std::vector<PortCheckOutcome> alternatives; // Bounded verified nearby available ports
};

// Bounded on-demand check of requestedPort + up to maxAlternatives nearby free ports.
// Never scans large ranges or remote addresses.
FreePortQueryResult QueryFreePort(std::uint32_t requestedPort,
                                  const std::wstring& bindingAddress,
                                  ILocalPortBindChecker& checker,
                                  const std::wstring& knownOwnerName = L"",
                                  size_t maxAlternatives = 3,
                                  std::uint32_t maxProbeSpan = 32);

} // namespace PortPeekCore
