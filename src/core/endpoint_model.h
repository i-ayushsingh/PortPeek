#pragma once

// Phase 3 endpoint identity model. Pure domain code: no Win32 or UI headers.
// An endpoint is identified by transport + address family + normalized local
// address (+ IPv6 scope id) + local port + protocol. Port alone is never an
// identity.

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class TransportProtocol {
    Tcp,
    Udp
};

enum class AddressFamily {
    IPv4,
    IPv6
};

enum class BindingScope {
    Loopback,
    Wildcard,
    SpecificInterface,
    Unavailable
};

enum class BindingType {
    TcpListener,
    UdpLocalBinding,
    UdpConnected
};

inline const wchar_t* BindingTypeLabel(BindingType type) {
    switch (type) {
    case BindingType::UdpLocalBinding: return L"UDP local binding";
    case BindingType::UdpConnected: return L"UDP connected binding";
    default: return L"TCP listener";
    }
}

inline std::wstring ToLowerCopy(const std::wstring& value) {
    std::wstring out = value;
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return out;
}

inline const wchar_t* TransportLabel(TransportProtocol transport) {
    return transport == TransportProtocol::Udp ? L"udp" : L"tcp";
}

inline const wchar_t* AddressFamilyLabel(AddressFamily family) {
    return family == AddressFamily::IPv6 ? L"IPv6" : L"IPv4";
}

inline TransportProtocol ParseTransport(const std::wstring& value) {
    return ToLowerCopy(value) == L"udp" ? TransportProtocol::Udp : TransportProtocol::Tcp;
}

inline AddressFamily ParseAddressFamily(const std::wstring& value) {
    return ToLowerCopy(value) == L"ipv6" ? AddressFamily::IPv6 : AddressFamily::IPv4;
}

inline std::wstring NormalizeAddress(const std::wstring& address) {
    std::wstring out = ToLowerCopy(address);
    // Loopback IPv6 canonicalization: Windows APIs already emit compressed
    // forms, but tolerate equivalent zero-padded input.
    if (out == L"0:0:0:0:0:0:0:0") out = L"::";
    if (out == L"0:0:0:0:0:0:0:1") out = L"::1";
    return out;
}

inline bool IsWildcardAddress(const std::wstring& normalized) {
    return normalized == L"0.0.0.0" || normalized == L"::";
}

inline bool IsLoopbackAddress(const std::wstring& normalized) {
    if (normalized == L"::1") return true;
    if (normalized.rfind(L"127.", 0) == 0) return true;
    // IPv4-mapped loopback, e.g. ::ffff:127.0.0.1
    if (normalized.rfind(L"::ffff:127.", 0) == 0) return true;
    return false;
}

inline BindingScope ClassifyBindingScope(AddressFamily family,
                                         const std::wstring& address,
                                         bool addressKnown) {
    (void)family;
    if (!addressKnown) return BindingScope::Unavailable;
    const std::wstring normalized = NormalizeAddress(address);
    if (IsWildcardAddress(normalized)) return BindingScope::Wildcard;
    if (IsLoopbackAddress(normalized)) return BindingScope::Loopback;
    return BindingScope::SpecificInterface;
}

inline const wchar_t* BindingScopeLabel(BindingScope scope) {
    switch (scope) {
    case BindingScope::Loopback: return L"Loopback-only";
    case BindingScope::Wildcard: return L"Wildcard (all interfaces)";
    case BindingScope::SpecificInterface: return L"Specific local interface";
    default: return L"Unavailable or uncertain";
    }
}

struct EndpointIdentity {
    TransportProtocol transport = TransportProtocol::Tcp;
    AddressFamily addressFamily = AddressFamily::IPv4;
    std::wstring address;       // normalized local address; empty if unavailable
    std::uint32_t scopeId = 0;  // IPv6 scope id where relevant (0 if not applicable)
    std::uint16_t port = 0;
    BindingType bindingType = BindingType::TcpListener;

    bool HasAddress() const { return !address.empty(); }

    BindingScope Scope() const {
        return ClassifyBindingScope(addressFamily, address, HasAddress());
    }

    bool IsLoopbackOnly() const { return Scope() == BindingScope::Loopback; }
    bool IsWildcard() const { return Scope() == BindingScope::Wildcard; }

    // Stable, deterministic key preserving every identity component.
    std::wstring Key() const {
        std::wstring key = TransportLabel(transport);
        key += L"|";
        key += AddressFamilyLabel(addressFamily);
        key += L"|";
        key += HasAddress() ? NormalizeAddress(address) : L"?";
        key += L"|";
        key += std::to_wstring(scopeId);
        key += L"|";
        key += std::to_wstring(port);
        key += L"|binding=";
        key += std::to_wstring(static_cast<int>(bindingType));
        return key;
    }
};

inline bool SameEndpointIdentity(const EndpointIdentity& a, const EndpointIdentity& b) {
    return a.transport == b.transport &&
           a.addressFamily == b.addressFamily &&
           a.scopeId == b.scopeId &&
           a.port == b.port &&
           a.bindingType == b.bindingType &&
           NormalizeAddress(a.address) == NormalizeAddress(b.address);
}

inline bool EndpointLess(const EndpointIdentity& a, const EndpointIdentity& b) {
    if (a.port != b.port) return a.port < b.port;
    if (a.transport != b.transport) return a.transport < b.transport;
    if (a.addressFamily != b.addressFamily) return a.addressFamily < b.addressFamily;
    const std::wstring aa = NormalizeAddress(a.address);
    const std::wstring ba = NormalizeAddress(b.address);
    if (aa != ba) return aa < ba;
    if (a.scopeId != b.scopeId) return a.scopeId < b.scopeId;
    return a.bindingType < b.bindingType;
}

// Explicit LAN eligibility helper kept in the domain layer so callers cannot
// mistake loopback-only bindings for LAN-reachable endpoints.
inline const wchar_t* LanEligibilitySummary(BindingScope scope) {
    switch (scope) {
    case BindingScope::Loopback: return L"loopback-only; not LAN accessible";
    case BindingScope::Wildcard: return L"wildcard binding; LAN suitability possible only";
    case BindingScope::SpecificInterface: return L"interface-bound; LAN suitability possible only";
    default: return L"address unavailable; LAN suitability uncertain";
    }
}

} // namespace PortPeekCore
