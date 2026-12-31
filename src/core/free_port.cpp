#include "core/free_port.h"

#include <algorithm>

namespace PortPeekCore {

FreePortQueryResult QueryFreePort(std::uint32_t requestedPort,
                                  const std::wstring& bindingAddress,
                                  ILocalPortBindChecker& checker,
                                  const std::wstring& knownOwnerName,
                                  size_t maxAlternatives,
                                  std::uint32_t maxProbeSpan) {
    FreePortQueryResult res;
    res.requested.bindingAddress = bindingAddress.empty() ? L"127.0.0.1" : bindingAddress;

    if (requestedPort == 0 || requestedPort > 65535) {
        res.requested.port = 0;
        res.requested.status = PortAvailability::InvalidPort;
        res.requested.detail = L"Enter a port between 1 and 65535.";
        return res;
    }

    const std::uint16_t port = static_cast<std::uint16_t>(requestedPort);
    res.requested.port = port;
    res.requested.status = checker.CheckTcpBind(res.requested.bindingAddress, port);

    if (res.requested.status == PortAvailability::AvailableAtCheckTime) {
        res.requested.detail = L"Available on " + res.requested.bindingAddress + L" at time of check (not reserved).";
        return res;
    }

    if (res.requested.status == PortAvailability::Occupied) {
        res.requested.ownerHint = knownOwnerName;
        res.requested.detail = knownOwnerName.empty()
            ? (L"Port " + std::to_wstring(port) + L" is currently occupied.")
            : (L"Occupied by " + knownOwnerName + L".");
    } else if (res.requested.status == PortAvailability::AccessDenied) {
        res.requested.detail = L"Windows denied permission to bind this port.";
    } else if (res.requested.status == PortAvailability::ReservedOrExcluded) {
        res.requested.detail = L"Port appears reserved or excluded by Windows networking.";
    } else if (res.requested.status == PortAvailability::UnsupportedBinding) {
        res.requested.detail = L"Selected binding address is not valid on this machine.";
    } else {
        res.requested.detail = L"Could not verify port availability.";
    }

    // Search a bounded nearby span for available alternatives (never crosses 65535).
    const size_t want = std::min<size_t>(maxAlternatives, 5);
    const std::uint32_t span = std::min<std::uint32_t>(maxProbeSpan, 64);

    for (std::uint32_t offset = 1; offset <= span && res.alternatives.size() < want; ++offset) {
        const std::uint32_t cand = requestedPort + offset;
        if (cand > 65535) break;
        const auto st = checker.CheckTcpBind(res.requested.bindingAddress, static_cast<std::uint16_t>(cand));
        if (st == PortAvailability::AvailableAtCheckTime) {
            PortCheckOutcome o;
            o.port = static_cast<std::uint16_t>(cand);
            o.status = st;
            o.bindingAddress = res.requested.bindingAddress;
            o.detail = L"Available at time of check";
            res.alternatives.push_back(std::move(o));
        }
    }

    // If near 65535 and still need alternatives, search downward cleanly.
    for (std::uint32_t offset = 1; offset <= span && res.alternatives.size() < want; ++offset) {
        if (requestedPort <= offset) break;
        const std::uint32_t cand = requestedPort - offset;
        const auto st = checker.CheckTcpBind(res.requested.bindingAddress, static_cast<std::uint16_t>(cand));
        if (st == PortAvailability::AvailableAtCheckTime) {
            PortCheckOutcome o;
            o.port = static_cast<std::uint16_t>(cand);
            o.status = st;
            o.bindingAddress = res.requested.bindingAddress;
            o.detail = L"Available at time of check";
            res.alternatives.push_back(std::move(o));
        }
    }

    return res;
}

} // namespace PortPeekCore
