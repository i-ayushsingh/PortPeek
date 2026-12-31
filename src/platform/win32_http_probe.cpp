#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "platform/win32_http_probe.h"
#include "core/discovery_engine.h"
#include "platform/win32_process.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <chrono>

#pragma comment(lib, "winhttp.lib")

namespace PortPeekPlatform {
namespace {

using namespace PortPeekCore;
using Clock = std::chrono::steady_clock;

class InternetHandle {
public:
    explicit InternetHandle(HINTERNET handle) : value(handle) {}
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    HINTERNET const value;
};

bool IsAssignedLocalAddress(const EndpointIdentity& endpoint) {
    if (!DiscoveryEngine::IsProbeableLocalEndpoint(endpoint) || endpoint.IsWildcard() || endpoint.scopeId) return false;
    const auto family = endpoint.addressFamily == AddressFamily::IPv4 ? AF_INET : AF_INET6;
    IN_ADDR ipv4{};
    IN6_ADDR ipv6{};
    if (family == AF_INET && InetPtonW(family, endpoint.address.c_str(), &ipv4) != 1) return false;
    if (family == AF_INET6 && InetPtonW(family, endpoint.address.c_str(), &ipv6) != 1) return false;
    if (endpoint.IsLoopbackOnly()) return true;

    PMIB_UNICASTIPADDRESS_TABLE table = nullptr;
    if (GetUnicastIpAddressTable(static_cast<ADDRESS_FAMILY>(family), &table) != NO_ERROR) return false;
    std::unique_ptr<MIB_UNICASTIPADDRESS_TABLE, decltype(&FreeMibTable)> addresses(table, FreeMibTable);
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& address = table->Table[i].Address;
        if (family == AF_INET && address.Ipv4.sin_addr.s_addr == ipv4.s_addr) return true;
        if (family == AF_INET6 && IN6_ADDR_EQUAL(&address.Ipv6.sin6_addr, &ipv6)) return true;
    }
    return false;
}

bool StillOwnsTarget(IProcessPlatform& platform, const HttpProbeRequest& request) {
    const auto listeners = platform.InspectListeners(request.endpoint.port);
    if (!listeners.available) return false;
    const auto& origin = request.observedBinding;
    const ListenerEndpoint expected{L"tcp", AddressFamilyLabel(origin.addressFamily),
                                    origin.address, origin.port, origin.scopeId};
    bool found = false;
    for (const auto& row : listeners.listeners) {
        const auto& address = row.endpoint.address;
        if (SameListenerEndpoint(row.endpoint, expected) && SameProcessIdentity(row.owner, request.owner)) {
            found = true;
            continue;
        }
        const bool overlaps = EqualsIgnoreCase(row.endpoint.addressFamily, expected.addressFamily) &&
                              (address.empty() || IsWildcardAddress(address) ||
                               EqualsIgnoreCase(address, request.endpoint.address));
        const bool dualStackAmbiguous = address == L"::" || address == L"0.0.0.0" ||
                                        address.rfind(L"::ffff:", 0) == 0 ||
                                        request.endpoint.address.rfind(L"::ffff:", 0) == 0;
        if ((overlaps || dualStackAmbiguous) && !SameProcessIdentity(row.owner, request.owner)) return false;
    }
    return found;
}

ProtocolVerification RequestError(DWORD error, bool tls, DWORD securityFlags) {
    if (error == ERROR_WINHTTP_TIMEOUT) return ProtocolVerification::Timeout;
    constexpr DWORD certificateFlags = WINHTTP_CALLBACK_STATUS_FLAG_CERT_REV_FAILED | WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT |
        WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED | WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA |
        WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID | WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID |
        WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE;
    if (tls && ((securityFlags & certificateFlags) || error == ERROR_WINHTTP_SECURE_CERT_DATE_INVALID ||
                error == ERROR_WINHTTP_SECURE_CERT_CN_INVALID || error == ERROR_WINHTTP_SECURE_INVALID_CA ||
                error == ERROR_WINHTTP_SECURE_CERT_REV_FAILED || error == ERROR_WINHTTP_SECURE_CERT_REVOKED ||
                error == ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE)) {
        return ProtocolVerification::CertificateVerificationFailed;
    }
    // WinHTTP does not distinguish TCP refusal from all other connect failures.
    if (error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
        return ProtocolVerification::ServiceUnavailable;
    }
    return ProtocolVerification::ProtocolUnknown;
}

struct TransportTiming {
    std::atomic<Clock::duration::rep> connecting{0};
    std::atomic<double> connectMs{-1};
    std::atomic<DWORD> securityFlags{0};
};

void CALLBACK OnTransportStatus(HINTERNET, DWORD_PTR context, DWORD status, void* info, DWORD length) {
    if (!context) return;
    auto& timing = *reinterpret_cast<TransportTiming*>(context);
    if (status == WINHTTP_CALLBACK_STATUS_CONNECTING_TO_SERVER) timing.connecting = Clock::now().time_since_epoch().count();
    if (status == WINHTTP_CALLBACK_STATUS_CONNECTED_TO_SERVER) {
        const auto started = timing.connecting.load();
        if (started) timing.connectMs = std::chrono::duration<double, std::milli>(
            Clock::now().time_since_epoch() - Clock::duration(started)).count();
    }
    if (status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE && length == sizeof(DWORD) && info) {
        timing.securityFlags = *static_cast<DWORD*>(info);
    }
}

std::wstring Utf8(const std::string& bytes) {
    if (bytes.empty()) return {};
    const auto length = static_cast<int>(bytes.size());
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, nullptr, 0);
    if (!size) return {};
    std::wstring text(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, text.data(), size);
    return text;
}

class Win32HttpProbe final : public IHttpProbe {
public:
    HttpProbeResponse ProbeLocal(const HttpProbeRequest& input, const std::atomic<bool>& cancel) override {
        HttpProbeResponse output;
        const bool tls = input.scheme == L"https";
        if (cancel.load() || input.endpoint.transport != TransportProtocol::Tcp ||
            (!tls && input.scheme != L"http") || input.path.empty() || input.path.front() != L'/' ||
            input.path.rfind(L"//", 0) == 0 ||
            input.path.size() > 128 || input.path.find_first_not_of(
                L"/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != std::wstring::npos ||
            !input.owner.HasStableIdentity() || !IsAssignedLocalAddress(input.endpoint) ||
            !StillOwnsTarget(*m_processes, input)) {
            output.failureReason = L"Local binding or owner could not be verified for this request.";
            return output;
        }

        const int connectMs = static_cast<int>(std::clamp(input.connectTimeoutMs, 1u, 350u));
        const int responseMs = static_cast<int>(std::clamp(input.responseTimeoutMs, 1u, 900u));
        const InternetHandle session(WinHttpOpen(L"PortPeek/0.2.1", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        TransportTiming timing;
        const auto fail = [&](DWORD error) {
            output.status = RequestError(error, tls, timing.securityFlags.load());
            output.certificateVerificationFailed = output.status == ProtocolVerification::CertificateVerificationFailed;
            output.failureReason = L"Local request failed (WinHTTP " + std::to_wstring(error) + L").";
        };
        if (!session.value || !WinHttpSetTimeouts(session.value, connectMs, connectMs, responseMs, responseMs)) {
            fail(GetLastError());
            return output;
        }
        const std::wstring host = input.endpoint.addressFamily == AddressFamily::IPv6
            ? L"[" + input.endpoint.address + L"]" : input.endpoint.address;
        const InternetHandle connection(WinHttpConnect(session.value, host.c_str(), input.endpoint.port, 0));
        if (!connection.value) { fail(GetLastError()); return output; }
        const InternetHandle request(WinHttpOpenRequest(connection.value, L"GET", input.path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, tls ? WINHTTP_FLAG_SECURE : 0));
        if (!request.value) { fail(GetLastError()); return output; }
        DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        DWORD maxHeaders = 16 * 1024;
        DWORD retries = 1;
        DWORD headerTimeout = static_cast<DWORD>(responseMs);
        if (!WinHttpSetOption(request.value, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)) ||
            !WinHttpSetOption(request.value, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof(logon)) ||
            !WinHttpSetOption(request.value, WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE, &maxHeaders, sizeof(maxHeaders)) ||
            !WinHttpSetOption(session.value, WINHTTP_OPTION_CONNECT_RETRIES, &retries, sizeof(retries))) {
            fail(GetLastError());
            return output;
        }
        if (WinHttpSetStatusCallback(request.value, OnTransportStatus,
            WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0) == WINHTTP_INVALID_STATUS_CALLBACK ||
            !WinHttpSetOption(request.value, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &headerTimeout, sizeof(headerTimeout))) {
            fail(GetLastError());
            return output;
        }
        if (tls) {
            BOOL cacheOnly = TRUE;
            if (!WinHttpSetOption(request.value, WINHTTP_OPTION_SERVER_CERT_CHAIN_BUILD_CACHE_ONLY, &cacheOnly, sizeof(cacheOnly)) ||
                !WinHttpSetOption(request.value, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0)) {
                fail(GetLastError());
                return output;
            }
        }
        if (cancel.load()) return output;
        const auto start = Clock::now();
        const auto finish = [&] {
            output.connectMs = timing.connectMs.load();
            output.hasConnectLatency = output.connectMs >= 0;
            output.completedAtUnixMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());
        };
        output.attemptMade = true;
        output.scheme = input.scheme;
        if (!WinHttpSendRequest(request.value, L"Connection: close\r\n", static_cast<DWORD>(-1),
                                WINHTTP_NO_REQUEST_DATA, 0, 0, reinterpret_cast<DWORD_PTR>(&timing))) {
            fail(GetLastError());
            finish();
            return output;
        }
        if (cancel.load()) return {};
        if (!WinHttpReceiveResponse(request.value, nullptr)) {
            fail(GetLastError());
            if (tls && output.status == ProtocolVerification::ProtocolUnknown && StillOwnsTarget(*m_processes, input)) {
                output.tlsHandshakeObserved = true;
                output.status = ProtocolVerification::TlsHandshakeObserved;
            }
            finish();
            return output;
        }
        DWORD status = 0;
        DWORD bytes = sizeof(status);
        if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX)) {
            fail(GetLastError());
            if (tls && output.status == ProtocolVerification::ProtocolUnknown && StillOwnsTarget(*m_processes, input)) {
                output.tlsHandshakeObserved = true;
                output.status = ProtocolVerification::TlsHandshakeObserved;
            }
            finish();
            return output;
        }
        output.status = tls ? ProtocolVerification::HttpsConfirmed : ProtocolVerification::HttpConfirmed;
        output.tlsHandshakeObserved = tls;
        output.statusCode = static_cast<int>(status);
        output.hasResponseLatency = true;
        output.responseMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        DWORD serverSize = 0;
        WinHttpQueryHeaders(request.value, WINHTTP_QUERY_SERVER, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &serverSize,
                            WINHTTP_NO_HEADER_INDEX);
        if (serverSize > sizeof(wchar_t) && serverSize <= 256 * sizeof(wchar_t)) {
            std::wstring server(serverSize / sizeof(wchar_t), L'\0');
            if (WinHttpQueryHeaders(request.value, WINHTTP_QUERY_SERVER, WINHTTP_HEADER_NAME_BY_INDEX,
                                    server.data(), &serverSize, WINHTTP_NO_HEADER_INDEX)) {
                server.resize(serverSize / sizeof(wchar_t));
                output.rawResponse = L"Server: " + server + L"\r\n";
            }
        }
        // Only read bounded, successful response bodies. Never retain arbitrary headers.
        if (status >= 200 && status < 300) {
            const auto deadline = start + std::chrono::milliseconds(connectMs + responseMs);
            const auto cap = std::min<size_t>(input.maxResponseBytes, 32768);
            std::string body;
            char buffer[4096];
            while (!cancel.load() && body.size() < cap && Clock::now() < deadline) {
                DWORD read = 0;
                const auto chunk = static_cast<DWORD>(std::min(sizeof(buffer), cap - body.size()));
                if (!WinHttpReadData(request.value, buffer, chunk, &read)) break;
                if (!read) { output.body = Utf8(body); break; }
                body.append(buffer, read);
            }
        }
        if (cancel.load()) return {};
        if (!StillOwnsTarget(*m_processes, input)) {
            output = {};
            timing.connectMs = -1;
            output.attemptMade = true;
            output.failureReason = L"Listener ownership changed during verification.";
        }
        finish();
        return output;
    }

private:
    std::unique_ptr<IProcessPlatform> m_processes = CreateWin32ProcessPlatform();
};

} // namespace

std::unique_ptr<IHttpProbe> CreateWin32HttpProbe() {
    return std::make_unique<Win32HttpProbe>();
}

} // namespace PortPeekPlatform
