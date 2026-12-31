#include "platform/win32_process.h"

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace PortPeekPlatform {

namespace {

using namespace PortPeekCore;

std::wstring ExtractFileName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool QueryIdentityFromHandle(HANDLE handle, Pid pid, ProcessIdentity& out) {
    FILETIME creation{}, exitTime{}, kernelTime{}, userTime{};
    if (!GetProcessTimes(handle, &creation, &exitTime, &kernelTime, &userTime)) {
        return false;
    }
    ULARGE_INTEGER ticks{};
    ticks.LowPart = creation.dwLowDateTime;
    ticks.HighPart = creation.dwHighDateTime;
    out.pid = pid;
    out.creationTime = ticks.QuadPart;

    wchar_t pathBuffer[32768] = { 0 };
    DWORD pathLen = static_cast<DWORD>(sizeof(pathBuffer) / sizeof(pathBuffer[0]));
    if (QueryFullProcessImageNameW(handle, 0, pathBuffer, &pathLen) && pathLen > 0) {
        out.imagePath.assign(pathBuffer, pathLen);
        out.name = ExtractFileName(out.imagePath);
    } else {
        wchar_t baseName[MAX_PATH] = { 0 };
        DWORD baseLen = GetModuleBaseNameW(handle, nullptr, baseName,
                                           static_cast<DWORD>(sizeof(baseName) / sizeof(baseName[0])));
        if (baseLen > 0) {
            out.name.assign(baseName, baseLen);
        }
    }
    return true;
}

class Win32ProcessHandle final : public IProcessHandle {
public:
    Win32ProcessHandle(HANDLE handle, ProcessIdentity identity, bool canTerminate)
        : m_handle(handle), m_identity(std::move(identity)), m_canTerminate(canTerminate) {}

    ~Win32ProcessHandle() override {
        if (m_handle && m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
        }
    }

    Win32ProcessHandle(const Win32ProcessHandle&) = delete;
    Win32ProcessHandle& operator=(const Win32ProcessHandle&) = delete;

    const ProcessIdentity& Identity() const override {
        return m_identity;
    }

    bool HasExited() override {
        if (!m_handle || m_handle == INVALID_HANDLE_VALUE) return true;
        return WaitForSingleObject(m_handle, 0) == WAIT_OBJECT_0;
    }

    bool WaitForExit(std::uint32_t timeoutMs, const std::atomic<bool>& cancel) override {
        if (HasExited()) return true;
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        for (;;) {
            if (cancel.load()) return HasExited();
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) return HasExited();
            const ULONGLONG remaining = deadline - now;
            const DWORD slice = static_cast<DWORD>(std::min<ULONGLONG>(remaining, 50));
            const DWORD waited = WaitForSingleObject(m_handle, slice);
            if (waited == WAIT_OBJECT_0) return true;
            if (waited == WAIT_FAILED) return HasExited();
        }
    }

    GracefulRequestResult RequestGracefulClose() override {
        if (HasExited()) return GracefulRequestResult::Failed;
        struct EnumContext {
            DWORD pid = 0;
            int posted = 0;
            bool accessDenied = false;
            bool failed = false;
        } context;
        context.pid = static_cast<DWORD>(m_identity.pid);

        EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
            auto* ctx = reinterpret_cast<EnumContext*>(lParam);
            DWORD windowPid = 0;
            GetWindowThreadProcessId(hwnd, &windowPid);
            if (windowPid != ctx->pid) return TRUE;
            if (PostMessageW(hwnd, WM_CLOSE, 0, 0)) {
                ++ctx->posted;
            } else {
                const DWORD error = GetLastError();
                if (error == ERROR_ACCESS_DENIED) {
                    ctx->accessDenied = true;
                } else {
                    ctx->failed = true;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&context));

        if (HasExited()) return GracefulRequestResult::Failed;
        if (context.posted > 0) return GracefulRequestResult::Requested;
        if (context.accessDenied) return GracefulRequestResult::AccessDenied;
        if (context.failed) return GracefulRequestResult::Failed;
        // Console/background processes without a top-level window genuinely do
        // not have a safe generic graceful close path on Windows.
        return GracefulRequestResult::Unsupported;
    }

    TerminateResult ForceTerminate() override {
        if (HasExited()) return TerminateResult::Succeeded;
        if (!m_canTerminate) return TerminateResult::AccessDenied;
        if (TerminateProcess(m_handle, 1)) return TerminateResult::Succeeded;
        const DWORD error = GetLastError();
        if (error == ERROR_ACCESS_DENIED) return TerminateResult::AccessDenied;
        if (HasExited()) return TerminateResult::Succeeded;
        return TerminateResult::Failed;
    }

private:
    HANDLE m_handle = nullptr;
    ProcessIdentity m_identity;
    bool m_canTerminate = false;
};

class Win32ProcessPlatform final : public IProcessPlatform {
public:
    Pid SelfPid() const override {
        return static_cast<Pid>(GetCurrentProcessId());
    }

    ProcessObservation Inspect(Pid pid) override {
        ProcessObservation observation;
        const DWORD dpid = static_cast<DWORD>(pid);
        if (pid == 0) {
            observation.exists = true;
            observation.identity.pid = 0;
            observation.identity.name = L"System Idle Process";
            return observation;
        }
        if (pid == 4) {
            observation.exists = true;
            observation.identity.pid = 4;
            observation.identity.name = L"System";
            return observation;
        }

        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, dpid);
        if (!handle) {
            const DWORD error = GetLastError();
            if (error == ERROR_INVALID_PARAMETER) {
                observation.exists = false;
                return observation;
            }
            observation.exists = true;
            observation.accessDenied = (error == ERROR_ACCESS_DENIED);
            observation.identity.pid = pid;
            return observation;
        }

        ProcessIdentity identity;
        const bool ok = QueryIdentityFromHandle(handle, pid, identity);
        CloseHandle(handle);
        if (!ok) {
            observation.exists = false;
            return observation;
        }
        observation.exists = true;
        observation.identity = std::move(identity);
        observation.parentPid = QueryParentPid(dpid);
        return observation;
    }

    ListenerProbeResult InspectListeners(std::uint16_t port) override {
        ListenerProbeResult result;
        std::unordered_map<Pid, ProcessIdentity> ownerCache;

        auto resolveOwner = [&](DWORD pid) -> ProcessIdentity {
            const Pid corePid = static_cast<Pid>(pid);
            auto it = ownerCache.find(corePid);
            if (it != ownerCache.end()) return it->second;
            ProcessObservation observation = Inspect(corePid);
            ProcessIdentity identity = observation.identity;
            if (identity.pid == 0) identity.pid = corePid;
            if (identity.name.empty()) identity.name = L"Unknown process";
            ownerCache.emplace(corePid, identity);
            return identity;
        };

        auto collect = [&](ULONG family, bool ipv6) -> bool {
            DWORD size = 0;
            DWORD ret = GetExtendedTcpTable(nullptr, &size, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0);
            std::vector<BYTE> buffer;
            for (int retry = 0; ret == ERROR_INSUFFICIENT_BUFFER && size <= 32 * 1024 * 1024 && retry < 6; ++retry) {
                buffer.resize(size);
                ret = GetExtendedTcpTable(buffer.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0);
            }
            if (ret != NO_ERROR) return false;
            if (buffer.empty()) return true;

            if (!ipv6) {
                auto* table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    const auto& row = table->table[i];
                    if (row.dwState != MIB_TCP_STATE_LISTEN) continue;
                    const std::uint16_t localPort =
                        ntohs(static_cast<u_short>(row.dwLocalPort & 0xFFFF));
                    if (localPort != port) continue;
                    wchar_t address[INET_ADDRSTRLEN] = { 0 };
                    IN_ADDR addr{};
                    addr.s_addr = row.dwLocalAddr;
                    if (!InetNtopW(AF_INET, &addr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    ObservedListener listener;
                    listener.endpoint.protocol = L"tcp";
                    listener.endpoint.addressFamily = L"IPv4";
                    listener.endpoint.address = address;
                    listener.endpoint.port = port;
                    listener.owner = resolveOwner(row.dwOwningPid);
                    result.listeners.push_back(std::move(listener));
                }
            } else {
                auto* table = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    const auto& row = table->table[i];
                    if (row.dwState != MIB_TCP_STATE_LISTEN) continue;
                    const std::uint16_t localPort =
                        ntohs(static_cast<u_short>(row.dwLocalPort & 0xFFFF));
                    if (localPort != port) continue;
                    wchar_t address[INET6_ADDRSTRLEN] = { 0 };
                    if (!InetNtopW(AF_INET6, row.ucLocalAddr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    ObservedListener listener;
                    listener.endpoint.protocol = L"tcp";
                    listener.endpoint.addressFamily = L"IPv6";
                    listener.endpoint.address = address;
                    listener.endpoint.port = port;
                    listener.endpoint.scopeId = ntohl(row.dwLocalScopeId);
                    listener.owner = resolveOwner(row.dwOwningPid);
                    result.listeners.push_back(std::move(listener));
                }
            }
            return true;
        };

        const bool v4 = collect(AF_INET, false);
        const bool v6 = collect(AF_INET6, true);
        result.available = v4 && v6;
        return result;
    }

    std::unique_ptr<IProcessHandle> OpenVerified(
        Pid pid,
        CreationTime expectedCreationTime,
        OpenError& error) override {
        error = OpenError::None;
        const DWORD dpid = static_cast<DWORD>(pid);
        if (pid <= 4) {
            error = OpenError::AccessDenied;
            return nullptr;
        }

        bool canTerminate = true;
        HANDLE handle = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE,
            FALSE, dpid);
        if (!handle && GetLastError() == ERROR_ACCESS_DENIED) {
            handle = OpenProcess(
                PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                FALSE, dpid);
            canTerminate = false;
        }
        if (!handle) {
            const DWORD openError = GetLastError();
            if (openError == ERROR_INVALID_PARAMETER) {
                error = OpenError::NotFound;
            } else if (openError == ERROR_ACCESS_DENIED) {
                error = OpenError::AccessDenied;
            } else {
                error = OpenError::Failed;
            }
            return nullptr;
        }

        ProcessIdentity identity;
        if (!QueryIdentityFromHandle(handle, pid, identity)) {
            const DWORD queryError = GetLastError();
            CloseHandle(handle);
            error = queryError == ERROR_ACCESS_DENIED ? OpenError::AccessDenied : OpenError::Failed;
            return nullptr;
        }
        if (identity.creationTime != expectedCreationTime) {
            CloseHandle(handle);
            error = OpenError::IdentityMismatch;
            return nullptr;
        }
        return std::make_unique<Win32ProcessHandle>(handle, std::move(identity), canTerminate);
    }

private:
    static Pid QueryParentPid(DWORD pid) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return 0;
        PROCESSENTRY32W entry = { sizeof(PROCESSENTRY32W) };
        Pid parent = 0;
        if (Process32FirstW(snapshot, &entry)) {
            do {
                if (entry.th32ProcessID == pid) {
                    parent = static_cast<Pid>(entry.th32ParentProcessID);
                    break;
                }
            } while (Process32NextW(snapshot, &entry));
        }
        CloseHandle(snapshot);
        return parent;
    }
};

} // namespace

std::unique_ptr<PortPeekCore::IProcessPlatform> CreateWin32ProcessPlatform() {
    return std::make_unique<Win32ProcessPlatform>();
}

} // namespace PortPeekPlatform
