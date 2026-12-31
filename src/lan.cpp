#include "lan.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

#include <algorithm>
#include <cwctype>

namespace LanUtil {

std::vector<PortPeekCore::LanCandidate> EnumerateLanCandidates() {
    std::vector<PortPeekCore::LanCandidate> candidates;

    const ULONG flags = GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_SKIP_ANYCAST |
                        GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG outBufLen = 24576;
    std::vector<BYTE> buffer(outBufLen);
    PIP_ADAPTER_ADDRESSES pAddresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());

    DWORD dwRetVal = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, pAddresses, &outBufLen);
    if (dwRetVal == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(outBufLen);
        pAddresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        dwRetVal = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, pAddresses, &outBufLen);
    }

    if (dwRetVal != NO_ERROR) {
        return candidates;
    }

    for (PIP_ADAPTER_ADDRESSES pCurr = pAddresses; pCurr != nullptr; pCurr = pCurr->Next) {
        const bool isUp = (pCurr->OperStatus == IfOperStatusUp);
        const std::wstring friendlyName = pCurr->FriendlyName ? pCurr->FriendlyName : L"";
        const std::wstring description = pCurr->Description ? pCurr->Description : L"";
        const auto kind = PortPeekCore::ClassifyLanInterface(
            friendlyName, description, static_cast<std::uint32_t>(pCurr->IfType), isUp);

        if (!isUp || kind == PortPeekCore::LanInterfaceKind::Loopback) continue;

        for (PIP_ADAPTER_UNICAST_ADDRESS pUnicast = pCurr->FirstUnicastAddress;
             pUnicast != nullptr;
             pUnicast = pUnicast->Next) {
            if (!pUnicast->Address.lpSockaddr) continue;
            // Prefer addresses Windows considers usable for communication.
            if (pUnicast->DadState == IpDadStateInvalid || pUnicast->DadState == IpDadStateDuplicate) {
                continue;
            }

            const ADDRESS_FAMILY fam = pUnicast->Address.lpSockaddr->sa_family;
            if (fam == AF_INET) {
                auto* saIn = reinterpret_cast<sockaddr_in*>(pUnicast->Address.lpSockaddr);
                wchar_t ipStr[INET_ADDRSTRLEN] = { 0 };
                if (!InetNtopW(AF_INET, &(saIn->sin_addr), ipStr, INET_ADDRSTRLEN)) continue;

                const std::wstring addr(ipStr);
                PortPeekCore::LanCandidate c;
                c.adapterName = friendlyName;
                c.description = description;
                c.address = addr;
                c.isIpv6 = false;
                c.isUp = isUp;
                c.isLoopback = PortPeekCore::IsLoopbackBindAddress(addr);
                c.isLinkLocal = (wcsncmp(ipStr, L"169.254.", 8) == 0);
                c.kind = kind;
                c.priority = PortPeekCore::LanInterfacePriority(kind, false);
                candidates.push_back(std::move(c));
            } else if (fam == AF_INET6) {
                auto* saIn6 = reinterpret_cast<sockaddr_in6*>(pUnicast->Address.lpSockaddr);
                wchar_t ipStr[INET6_ADDRSTRLEN] = { 0 };
                if (!InetNtopW(AF_INET6, &(saIn6->sin6_addr), ipStr, INET6_ADDRSTRLEN)) continue;

                const std::wstring addr(ipStr);
                const bool linkLocal = IN6_IS_ADDR_LINKLOCAL(&saIn6->sin6_addr) != 0;
                const bool loopback = IN6_IS_ADDR_LOOPBACK(&saIn6->sin6_addr) != 0;
                PortPeekCore::LanCandidate c;
                c.adapterName = friendlyName;
                c.description = description;
                c.address = addr;
                c.isIpv6 = true;
                c.isUp = isUp;
                c.isLoopback = loopback;
                c.isLinkLocal = linkLocal;
                c.kind = kind;
                c.priority = PortPeekCore::LanInterfacePriority(kind, true);
                candidates.push_back(std::move(c));
            }
        }
    }

    return candidates;
}

std::wstring GetPrimaryLanIpv4(bool allowHostnameFallback) {
    const auto ranked = PortPeekCore::RankLanCandidates(EnumerateLanCandidates());
    for (const auto& c : ranked) {
        if (!c.isIpv6) return c.address;
    }
    if (!allowHostnameFallback) return L"";

    char hostName[256] = { 0 };
    if (gethostname(hostName, sizeof(hostName)) == 0) {
        struct addrinfo hints = {}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(hostName, nullptr, &hints, &res) == 0 && res) {
            auto* sa = reinterpret_cast<sockaddr_in*>(res->ai_addr);
            wchar_t ipStr[INET_ADDRSTRLEN] = { 0 };
            InetNtopW(AF_INET, &(sa->sin_addr), ipStr, INET_ADDRSTRLEN);
            freeaddrinfo(res);
            if (!PortPeekCore::IsLoopbackBindAddress(ipStr) &&
                wcsncmp(ipStr, L"169.254.", 8) != 0) {
                return std::wstring(ipStr);
            }
        }
    }
    return L"";
}

PortPeekCore::LanShareEvaluation EvaluateEndpointLanShare(
    const std::wstring& bindingAddress,
    uint16_t port,
    bool isHttps,
    const std::wstring& framework,
    const std::wstring& preferredAddress) {
    return PortPeekCore::EvaluateLanShare(
        bindingAddress, port, isHttps, framework, EnumerateLanCandidates(), preferredAddress);
}

std::wstring FormatLanUrl(uint16_t port, const std::wstring& protocol) {
    if (port == 0) return L"";
    const auto ranked = PortPeekCore::RankLanCandidates(EnumerateLanCandidates());
    if (ranked.empty()) return L"";
    // Prefer IPv4 candidate if available
    const PortPeekCore::LanCandidate* best = &ranked.front();
    for (const auto& c : ranked) {
        if (!c.isIpv6) { best = &c; break; }
    }
    return PortPeekCore::FormatLanShareUrl(protocol, best->address, port, best->isIpv6);
}

} // namespace LanUtil
