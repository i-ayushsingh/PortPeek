#include "platform/win32_discovery_source.h"
#include "core/project_metadata.h"
#include "core/runtime_detection.h"
#include "lan.h"

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winsvc.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "version.lib")

namespace PortPeekPlatform {

namespace {

using namespace PortPeekCore;

constexpr PROCESSINFOCLASS kProcessCommandLineInformation = static_cast<PROCESSINFOCLASS>(60);
constexpr PROCESSINFOCLASS kProcessBasicInformationClass = static_cast<PROCESSINFOCLASS>(0);
constexpr size_t kMaxCommandLineChars = 16384;
constexpr size_t kMaxManifestReadBytes = 64 * 1024;

typedef NTSTATUS(NTAPI* PFN_NtQueryInformationProcess)(
    HANDLE ProcessHandle,
    PROCESSINFOCLASS ProcessInformationClass,
    PVOID ProcessInformation,
    ULONG ProcessInformationLength,
    PULONG ReturnLength);

PFN_NtQueryInformationProcess GetNtQuery() {
    static PFN_NtQueryInformationProcess pfn = []() -> PFN_NtQueryInformationProcess {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return nullptr;
        return reinterpret_cast<PFN_NtQueryInformationProcess>(
            GetProcAddress(ntdll, "NtQueryInformationProcess"));
    }();
    return pfn;
}

uint64_t NowUnixMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
}

uint64_t NowSteadyMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring ParentFolder(const std::wstring& path) {
    std::wstring p = path;
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    const size_t slash = p.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    return p.substr(0, slash);
}

bool IsFixedDrivePath(const std::wstring& path) {
    if (path.size() < 3 || !std::iswalpha(path[0]) || path[1] != L':' ||
        (path[2] != L'\\' && path[2] != L'/')) return false;
    const wchar_t root[] = {path[0], L':', L'\\', L'\0'};
    if (GetDriveTypeW(root) != DRIVE_FIXED || path.find(L'\0') != std::wstring::npos) return false;
    // Do not traverse junctions/symlinks or dot segments from an observed cwd.
    for (size_t start = 3; start < path.size();) {
        const auto end = path.find_first_of(L"\\/", start);
        const auto component = path.substr(start, end == std::wstring::npos ? end : end - start);
        if (component.empty() || component == L"." || component == L".." || component.find(L':') != std::wstring::npos) return false;
        const auto attributes = GetFileAttributesW(path.substr(0, end).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    return true;
}

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = nullptr) : m_handle(handle) {}
    ~ScopedHandle() { Reset(); }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    HANDLE Get() const { return m_handle; }
    bool Valid() const { return m_handle && m_handle != INVALID_HANDLE_VALUE; }
    void Reset(HANDLE next = nullptr) {
        if (m_handle && m_handle != INVALID_HANDLE_VALUE) CloseHandle(m_handle);
        m_handle = next;
    }
private:
    HANDLE m_handle = nullptr;
};

bool QueryCommandLine(HANDLE process, std::wstring& out) {
    auto ntQuery = GetNtQuery();
    if (!ntQuery || !process) return false;
    ULONG returnLength = 0;
    NTSTATUS status = ntQuery(process, kProcessCommandLineInformation, nullptr, 0, &returnLength);
    if (returnLength == 0 || returnLength > (kMaxCommandLineChars * sizeof(wchar_t) + 256)) {
        return false;
    }
    std::vector<BYTE> buffer(returnLength + sizeof(wchar_t), 0);
    status = ntQuery(process, kProcessCommandLineInformation, buffer.data(),
                     static_cast<ULONG>(buffer.size()), &returnLength);
    if (status < 0 || returnLength < sizeof(UNICODE_STRING)) return false;
    auto* str = reinterpret_cast<PUNICODE_STRING>(buffer.data());
    if (!str->Buffer || str->Length == 0) return false;
    size_t chars = str->Length / sizeof(wchar_t);
    if (chars > kMaxCommandLineChars) chars = kMaxCommandLineChars;
    const uintptr_t start = reinterpret_cast<uintptr_t>(buffer.data());
    const uintptr_t end = start + buffer.size();
    const uintptr_t ptr = reinterpret_cast<uintptr_t>(str->Buffer);
    if (ptr >= start && ptr + chars * sizeof(wchar_t) <= end) {
        out.assign(str->Buffer, chars);
        return true;
    }
    return false;
}

struct SnapshotProcessEntry {
    Pid pid = 0;
    Pid parentPid = 0;
    uint32_t threadCount = 0;
    std::wstring exeName; // Display-only evidence from Toolhelp snapshot (never action authority!)
};

std::unordered_map<Pid, SnapshotProcessEntry> CollectProcessSnapshot() {
    std::unordered_map<Pid, SnapshotProcessEntry> table;
    ScopedHandle processes(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W row{};
    row.dwSize = sizeof(row);
    if (!processes.Valid() || !Process32FirstW(processes.Get(), &row)) return table;
    do {
        SnapshotProcessEntry entry;
        entry.pid = row.th32ProcessID;
        entry.parentPid = row.th32ParentProcessID;
        entry.threadCount = row.cntThreads;
        entry.exeName = row.szExeFile;
        table.emplace(entry.pid, std::move(entry));
    } while (Process32NextW(processes.Get(), &row));
    return table;
}

std::unordered_map<Pid, std::vector<WindowsServiceInfo>> CollectActiveWindowsServices() {
    std::unordered_map<Pid, std::vector<WindowsServiceInfo>> byPid;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) return byPid;

    DWORD bytesNeeded = 0;
    DWORD servicesReturned = 0;
    DWORD resumeHandle = 0;
    EnumServicesStatusExW(
        scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE,
        nullptr, 0, &bytesNeeded, &servicesReturned, &resumeHandle, nullptr);

    if (bytesNeeded == 0 || bytesNeeded > 8 * 1024 * 1024) {
        CloseServiceHandle(scm);
        return byPid;
    }

    std::vector<BYTE> buf(bytesNeeded);
    resumeHandle = 0;
    if (EnumServicesStatusExW(
            scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE,
            buf.data(), static_cast<DWORD>(buf.size()),
            &bytesNeeded, &servicesReturned, &resumeHandle, nullptr)) {
        auto* list = reinterpret_cast<ENUM_SERVICE_STATUS_PROCESSW*>(buf.data());
        for (DWORD i = 0; i < servicesReturned; ++i) {
            const auto& svc = list[i];
            const Pid pid = svc.ServiceStatusProcess.dwProcessId;
            if (pid == 0) continue;
            WindowsServiceInfo info;
            info.serviceName = svc.lpServiceName ? svc.lpServiceName : L"";
            info.displayName = svc.lpDisplayName ? svc.lpDisplayName : info.serviceName;
            info.state = L"Running";
            const DWORD stype = svc.ServiceStatusProcess.dwServiceType;
            if (stype & SERVICE_WIN32_SHARE_PROCESS) info.serviceType = L"Shared process";
            else if (stype & SERVICE_WIN32_OWN_PROCESS) info.serviceType = L"Own process";
            else info.serviceType = L"Windows service";
            byPid[pid].push_back(std::move(info));
        }
        for (auto& kv : byPid) {
            std::sort(kv.second.begin(), kv.second.end(), [](const WindowsServiceInfo& a, const WindowsServiceInfo& b) {
                return ToLowerCopy(a.displayName) < ToLowerCopy(b.displayName);
            });
        }
    }
    CloseServiceHandle(scm);
    return byPid;
}

ExecutableMetadata ReadExecutableMetadataRaw(const std::wstring& exePath) {
    ExecutableMetadata md;
    if (exePath.empty()) return md;
    DWORD handle = 0;
    DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), &handle);
    if (size == 0 || size > 4 * 1024 * 1024) return md;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, size, data.data())) return md;

    struct LangCodePage { WORD wLanguage; WORD wCodePage; };
    std::vector<std::wstring> prefixes;
    LangCodePage* trans = nullptr;
    UINT transLen = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                       reinterpret_cast<LPVOID*>(&trans), &transLen) && trans && transLen >= sizeof(LangCodePage)) {
        const size_t count = std::min<size_t>(transLen / sizeof(LangCodePage), 4);
        for (size_t i = 0; i < count; ++i) {
            wchar_t hex[32]{};
            swprintf_s(hex, L"%04x%04x", trans[i].wLanguage, trans[i].wCodePage);
            prefixes.push_back(L"\\StringFileInfo\\" + std::wstring(hex) + L"\\");
        }
    }
    prefixes.push_back(L"\\StringFileInfo\\040904b0\\");
    prefixes.push_back(L"\\StringFileInfo\\040904e4\\");
    prefixes.push_back(L"\\StringFileInfo\\000004b0\\");

    auto queryStr = [&](const wchar_t* field) -> std::wstring {
        for (const auto& pfx : prefixes) {
            const std::wstring key = pfx + field;
            wchar_t* val = nullptr;
            UINT valLen = 0;
            if (VerQueryValueW(data.data(), key.c_str(), reinterpret_cast<LPVOID*>(&val), &valLen) &&
                val && valLen > 0) {
                std::wstring s(val);
                while (!s.empty() && std::iswspace(s.back())) s.pop_back();
                size_t start = 0;
                while (start < s.size() && std::iswspace(s[start])) ++start;
                if (start > 0) s = s.substr(start);
                if (!s.empty()) return s;
            }
        }
        return L"";
    };

    md.fileDescription  = queryStr(L"FileDescription");
    md.productName      = queryStr(L"ProductName");
    md.companyName      = queryStr(L"CompanyName");
    md.fileVersion      = queryStr(L"FileVersion");
    md.productVersion   = queryStr(L"ProductVersion");
    md.originalFilename = queryStr(L"OriginalFilename");
    md.available = !md.fileDescription.empty() || !md.productName.empty() ||
                   !md.companyName.empty() || !md.fileVersion.empty();
    return md;
}

PackagedAppInfo QueryPackagedAppInfo(HANDLE process) {
    PackagedAppInfo info;
    if (!process) return info;
    typedef LONG(WINAPI* PFN_GetPackageFullName)(HANDLE, UINT32*, PWSTR);
    typedef LONG(WINAPI* PFN_GetApplicationUserModelId)(HANDLE, UINT32*, PWSTR);
    static PFN_GetPackageFullName pPkg = reinterpret_cast<PFN_GetPackageFullName>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetPackageFullName"));
    static PFN_GetApplicationUserModelId pAumid = reinterpret_cast<PFN_GetApplicationUserModelId>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetApplicationUserModelId"));

    if (pPkg) {
        UINT32 len = 0;
        LONG rc = pPkg(process, &len, nullptr);
        if (rc == ERROR_INSUFFICIENT_BUFFER && len > 0 && len < 512) {
            std::wstring full(len, L'\0');
            if (pPkg(process, &len, &full[0]) == ERROR_SUCCESS) {
                while (!full.empty() && full.back() == L'\0') full.pop_back();
                info.packageFullName = full;
                // Extract clean package display segment before first '_'
                const size_t us = full.find(L'_');
                std::wstring base = (us != std::wstring::npos) ? full.substr(0, us) : full;
                // Strip publisher prefix like "Microsoft." when a readable suffix remains
                const size_t dot = base.find_last_of(L'.');
                if (dot != std::wstring::npos && dot + 2 < base.size()) {
                    base = base.substr(dot + 1);
                }
                if (!base.empty()) info.displayName = base;
                info.available = true;
            }
        }
    }
    if (pAumid) {
        UINT32 len = 0;
        LONG rc = pAumid(process, &len, nullptr);
        if (rc == ERROR_INSUFFICIENT_BUFFER && len > 0 && len < 512) {
            std::wstring aumid(len, L'\0');
            if (pAumid(process, &len, &aumid[0]) == ERROR_SUCCESS) {
                while (!aumid.empty() && aumid.back() == L'\0') aumid.pop_back();
                info.aumid = aumid;
            }
        }
    }
    return info;
}

bool QueryWorkingDirectory(HANDLE process, std::wstring& out) {
    auto ntQuery = GetNtQuery();
    if (!ntQuery || !process) return false;
#ifdef _WIN64
    BOOL isWow64 = FALSE;
    if (IsWow64Process(process, &isWow64) && isWow64) return false; // 32-bit PEB layout
    PROCESS_BASIC_INFORMATION pbi{};
    ULONG returned = 0;
    if (ntQuery(process, kProcessBasicInformationClass, &pbi, sizeof(pbi), &returned) < 0) {
        return false;
    }
    if (!pbi.PebBaseAddress) return false;
    // x64 PEB.ProcessParameters offset 0x20; RTL_USER_PROCESS_PARAMETERS.
    // CurrentDirectory.DosPath offset 0x38.
    uintptr_t paramsAddress = 0;
    SIZE_T read = 0;
    if (!ReadProcessMemory(process,
                           reinterpret_cast<const BYTE*>(pbi.PebBaseAddress) + 0x20,
                           &paramsAddress, sizeof(paramsAddress), &read) ||
        read != sizeof(paramsAddress) || paramsAddress == 0) {
        return false;
    }
    UNICODE_STRING dosPath{};
    if (!ReadProcessMemory(process,
                           reinterpret_cast<const BYTE*>(paramsAddress) + 0x38,
                           &dosPath, sizeof(dosPath), &read) ||
        read != sizeof(dosPath) || !dosPath.Buffer || dosPath.Length == 0) {
        return false;
    }
    if (dosPath.Length > 4096 || (dosPath.Length % sizeof(wchar_t)) != 0) return false;
    std::wstring buffer(dosPath.Length / sizeof(wchar_t), L'\0');
    if (!ReadProcessMemory(process, dosPath.Buffer, &buffer[0], dosPath.Length, &read) ||
        read != dosPath.Length) {
        return false;
    }
    while (!buffer.empty() && buffer.back() == L'\0') buffer.pop_back();
    if (buffer.empty()) return false;
    out = std::move(buffer);
    return true;
#else
    (void)process;
    return false;
#endif
}

class Win32ProjectFileReader final : public IProjectFileReader {
public:
    bool ReadFileBounded(const std::wstring& path,
                         size_t maxBytes,
                         std::wstring& outContent,
                         MetadataStatus& outStatus) override {
        outContent.clear();
        outStatus = MetadataStatus::Missing;
        const DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            outStatus = (err == ERROR_ACCESS_DENIED) ? MetadataStatus::PermissionDenied
                                                     : MetadataStatus::Missing;
            return false;
        }
        if (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
            outStatus = MetadataStatus::Missing;
            return false;
        }
        ScopedHandle file(CreateFileW(path.c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        if (!file.Valid()) {
            const DWORD err = GetLastError();
            outStatus = (err == ERROR_ACCESS_DENIED) ? MetadataStatus::PermissionDenied
                                                     : MetadataStatus::Missing;
            return false;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file.Get(), &size)) {
            outStatus = MetadataStatus::Invalid;
            return false;
        }
        if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > maxBytes) {
            outStatus = MetadataStatus::TooLarge;
            return false;
        }
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        size_t total = 0;
        while (total < bytes.size()) {
            DWORD chunk = 0;
            const DWORD want = static_cast<DWORD>(std::min<size_t>(bytes.size() - total, 65536));
            if (!ReadFile(file.Get(), &bytes[total], want, &chunk, nullptr)) {
                outStatus = MetadataStatus::Invalid;
                return false;
            }
            if (chunk == 0) break;
            total += chunk;
        }
        bytes.resize(total);
        const size_t limit = std::min<size_t>(maxBytes, 64 * 1024);
        if (bytes.size() > limit) {
            outStatus = MetadataStatus::TooLarge;
            return false;
        }
        if (bytes.empty()) {
            outContent.clear();
            outStatus = MetadataStatus::Invalid;
            return true;
        }
        size_t offset = 0;
        if (bytes.size() >= 3 &&
            static_cast<unsigned char>(bytes[0]) == 0xEF &&
            static_cast<unsigned char>(bytes[1]) == 0xBB &&
            static_cast<unsigned char>(bytes[2]) == 0xBF) {
            offset = 3;
        }
        const char* data = bytes.data() + offset;
        const int len = static_cast<int>(bytes.size() - offset);
        int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, len, nullptr, 0);
        UINT cp = CP_UTF8;
        DWORD flags = MB_ERR_INVALID_CHARS;
        if (wideLen <= 0) {
            cp = CP_ACP;
            flags = 0;
            wideLen = MultiByteToWideChar(cp, flags, data, len, nullptr, 0);
        }
        if (wideLen <= 0) {
            outStatus = MetadataStatus::Invalid;
            return false;
        }
        outContent.resize(static_cast<size_t>(wideLen));
        MultiByteToWideChar(cp, flags, data, len, &outContent[0], wideLen);
        outStatus = MetadataStatus::Available;
        return true;
    }
};

struct TableOutcome {
    bool succeeded = false;
    uint32_t error = 0;
    size_t rows = 0;
};

TableOutcome SetCoverage(TableCoverage& coverage, bool ok, uint32_t error, size_t rows,
                         const wchar_t* label) {
    coverage.attempted = true;
    coverage.succeeded = ok;
    coverage.errorCode = error;
    coverage.rawRowCount = rows;
    if (ok) {
        coverage.detail = std::wstring(label) + L" enumerated";
    } else {
        coverage.detail = std::wstring(label) + L" enumeration failed with error " +
                          std::to_wstring(error);
    }
    return { ok, error, rows };
}

class Win32DiscoverySource final : public IDiscoverySource {
public:
    bool CollectRaw(const std::atomic<bool>& cancel, RawDiscoveryBatch& out) override {
        out = RawDiscoveryBatch{};
        const uint64_t started = NowSteadyMs();
        const uint64_t observedAt = NowUnixMs();
        FILETIME observationStart{};
        GetSystemTimePreciseAsFileTime(&observationStart);

        struct RawRow {
            EndpointIdentity endpoint;
            Pid pid = 0;
        };
        std::vector<RawRow> rows;
        rows.reserve(128);

        auto appendRow = [&](const EndpointIdentity& endpoint, DWORD pid) {
            if (cancel.load()) return;
            RawRow row;
            row.endpoint = endpoint;
            row.pid = static_cast<Pid>(pid);
            rows.push_back(std::move(row));
        };

        // TCP IPv4 listeners.
        {
            TableCoverage& cov = out.diagnostics.tcpIpv4;
            DWORD size = 0;
            DWORD ret = GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET,
                                            TCP_TABLE_OWNER_PID_ALL, 0);
            std::vector<BYTE> buffer;
            int attempts = 0;
            while (ret == ERROR_INSUFFICIENT_BUFFER && size <= 32 * 1024 * 1024 && attempts++ < 6) {
                buffer.resize(size);
                ret = GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET,
                                          TCP_TABLE_OWNER_PID_ALL, 0);
            }
            size_t count = 0;
            bool ok = ret == NO_ERROR;
            if (ok && !buffer.empty()) {
                auto* table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    if ((i & 0x3F) == 0 && cancel.load()) return false;
                    const auto& r = table->table[i];
                    if (r.dwState != MIB_TCP_STATE_LISTEN) continue;
                    const uint16_t port = ntohs(static_cast<u_short>(r.dwLocalPort & 0xFFFF));
                    if (port == 0) continue;
                    wchar_t address[INET_ADDRSTRLEN] = { 0 };
                    IN_ADDR addr{};
                    addr.s_addr = r.dwLocalAddr;
                    if (!InetNtopW(AF_INET, &addr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    EndpointIdentity endpoint;
                    endpoint.transport = TransportProtocol::Tcp;
                    endpoint.addressFamily = AddressFamily::IPv4;
                    endpoint.address = NormalizeAddress(address);
                    endpoint.port = port;
                    endpoint.bindingType = BindingType::TcpListener;
                    appendRow(endpoint, r.dwOwningPid);
                    ++count;
                }
            }
            SetCoverage(cov, ok, ok ? 0u : ret, count, L"TCP IPv4 listener table");
            if (!ok) out.diagnostics.warnings.push_back(cov.detail);
        }
        if (cancel.load()) return false;

        // TCP IPv6 listeners.
        {
            TableCoverage& cov = out.diagnostics.tcpIpv6;
            DWORD size = 0;
            DWORD ret = GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET6,
                                            TCP_TABLE_OWNER_PID_ALL, 0);
            std::vector<BYTE> buffer;
            int attempts = 0;
            while (ret == ERROR_INSUFFICIENT_BUFFER && size <= 32 * 1024 * 1024 && attempts++ < 6) {
                buffer.resize(size);
                ret = GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET6,
                                          TCP_TABLE_OWNER_PID_ALL, 0);
            }
            size_t count = 0;
            bool ok = ret == NO_ERROR;
            if (ok && !buffer.empty()) {
                auto* table = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    if ((i & 0x3F) == 0 && cancel.load()) return false;
                    const auto& r = table->table[i];
                    if (r.dwState != MIB_TCP_STATE_LISTEN) continue;
                    const uint16_t port = ntohs(static_cast<u_short>(r.dwLocalPort & 0xFFFF));
                    if (port == 0) continue;
                    wchar_t address[INET6_ADDRSTRLEN] = { 0 };
                    if (!InetNtopW(AF_INET6, r.ucLocalAddr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    EndpointIdentity endpoint;
                    endpoint.transport = TransportProtocol::Tcp;
                    endpoint.addressFamily = AddressFamily::IPv6;
                    endpoint.address = NormalizeAddress(address);
                    endpoint.scopeId = ntohl(r.dwLocalScopeId);
                    endpoint.port = port;
                    endpoint.bindingType = BindingType::TcpListener;
                    appendRow(endpoint, r.dwOwningPid);
                    ++count;
                }
            }
            SetCoverage(cov, ok, ok ? 0u : ret, count, L"TCP IPv6 listener table");
            if (!ok) out.diagnostics.warnings.push_back(cov.detail);
        }
        if (cancel.load()) return false;

        // UDP IPv4 local bindings.
        {
            TableCoverage& cov = out.diagnostics.udpIpv4;
            DWORD size = 0;
            DWORD ret = GetExtendedUdpTable(nullptr, &size, FALSE, AF_INET,
                                            UDP_TABLE_OWNER_PID, 0);
            std::vector<BYTE> buffer;
            int attempts = 0;
            while (ret == ERROR_INSUFFICIENT_BUFFER && size <= 32 * 1024 * 1024 && attempts++ < 6) {
                buffer.resize(size);
                ret = GetExtendedUdpTable(buffer.data(), &size, FALSE, AF_INET,
                                          UDP_TABLE_OWNER_PID, 0);
            }
            size_t count = 0;
            bool ok = ret == NO_ERROR;
            if (ok && !buffer.empty()) {
                auto* table = reinterpret_cast<PMIB_UDPTABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    if ((i & 0x3F) == 0 && cancel.load()) return false;
                    const auto& r = table->table[i];
                    const uint16_t port = ntohs(static_cast<u_short>(r.dwLocalPort & 0xFFFF));
                    if (port == 0) continue;
                    wchar_t address[INET_ADDRSTRLEN] = { 0 };
                    IN_ADDR addr{};
                    addr.s_addr = r.dwLocalAddr;
                    if (!InetNtopW(AF_INET, &addr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    EndpointIdentity endpoint;
                    endpoint.transport = TransportProtocol::Udp;
                    endpoint.addressFamily = AddressFamily::IPv4;
                    endpoint.address = NormalizeAddress(address);
                    endpoint.port = port;
                    endpoint.bindingType = BindingType::UdpLocalBinding;
                    appendRow(endpoint, r.dwOwningPid);
                    ++count;
                }
            }
            SetCoverage(cov, ok, ok ? 0u : ret, count, L"UDP IPv4 binding table");
            if (!ok) out.diagnostics.warnings.push_back(cov.detail);
        }
        if (cancel.load()) return false;

        // UDP IPv6 local bindings.
        {
            TableCoverage& cov = out.diagnostics.udpIpv6;
            DWORD size = 0;
            DWORD ret = GetExtendedUdpTable(nullptr, &size, FALSE, AF_INET6,
                                            UDP_TABLE_OWNER_PID, 0);
            std::vector<BYTE> buffer;
            int attempts = 0;
            while (ret == ERROR_INSUFFICIENT_BUFFER && size <= 32 * 1024 * 1024 && attempts++ < 6) {
                buffer.resize(size);
                ret = GetExtendedUdpTable(buffer.data(), &size, FALSE, AF_INET6,
                                          UDP_TABLE_OWNER_PID, 0);
            }
            size_t count = 0;
            bool ok = ret == NO_ERROR;
            if (ok && !buffer.empty()) {
                auto* table = reinterpret_cast<PMIB_UDP6TABLE_OWNER_PID>(buffer.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    if ((i & 0x3F) == 0 && cancel.load()) return false;
                    const auto& r = table->table[i];
                    const uint16_t port = ntohs(static_cast<u_short>(r.dwLocalPort & 0xFFFF));
                    if (port == 0) continue;
                    wchar_t address[INET6_ADDRSTRLEN] = { 0 };
                    if (!InetNtopW(AF_INET6, r.ucLocalAddr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    EndpointIdentity endpoint;
                    endpoint.transport = TransportProtocol::Udp;
                    endpoint.addressFamily = AddressFamily::IPv6;
                    endpoint.address = NormalizeAddress(address);
                    endpoint.scopeId = ntohl(r.dwLocalScopeId);
                    endpoint.port = port;
                    endpoint.bindingType = BindingType::UdpLocalBinding;
                    appendRow(endpoint, r.dwOwningPid);
                    ++count;
                }
            }
            SetCoverage(cov, ok, ok ? 0u : ret, count, L"UDP IPv6 binding table");
            if (!ok) out.diagnostics.warnings.push_back(cov.detail);
        }
        if (cancel.load()) return false;

        out.lanIpv4 = LanUtil::GetPrimaryLanIpv4(false);

        // Resolve unique owner PIDs with single reusable Toolhelp snapshot,
        // single SCM service map, and identity-validated metadata cache.
        std::set<Pid> uniquePids;
        for (const auto& row : rows) uniquePids.insert(row.pid);
        std::map<Pid, ProcessIdentity> identities;
        std::map<Pid, bool> accessDenied;
        std::map<Pid, bool> exited;
        Win32ProjectFileReader reader;
        const auto procSnapshot = CollectProcessSnapshot();
        const auto activeServices = CollectActiveWindowsServices();

        auto enrichFromSnapshotAndScm = [&](Pid pid, ProcessObservationInfo& info, ProcessIdentity& identity, bool directAccessFailed) {
            const auto snapIt = procSnapshot.find(pid);
            if (snapIt != procSnapshot.end()) {
                info.parentAvailable = true;
                info.parentPid = snapIt->second.parentPid;
                info.threadCountAvailable = true;
                info.threadCount = snapIt->second.threadCount;
                info.possibleOrphanHint = info.parentPid > 4 && procSnapshot.find(info.parentPid) == procSnapshot.end();
                const auto pIt = procSnapshot.find(info.parentPid);
                if (pIt != procSnapshot.end() && !pIt->second.exeName.empty()) {
                    info.parentName = pIt->second.exeName;
                }
                if (!snapIt->second.exeName.empty()) {
                    info.snapshotExeName = snapIt->second.exeName;
                    if (directAccessFailed || identity.name.empty() || EqualsIgnoreCase(identity.name, L"Unknown process")) {
                        // Display evidence ONLY: creationTime remains 0 when direct verification failed!
                        identity.name = snapIt->second.exeName;
                        info.hasSnapshotOnlyName = directAccessFailed;
                    }
                }
            }
            const auto svcIt = activeServices.find(pid);
            if (svcIt != activeServices.end()) {
                info.windowsServices = svcIt->second;
            }
        };

        auto lookupExeMetadata = [&](const std::wstring& exePath) -> ExecutableMetadata {
            if (exePath.empty()) return {};
            const std::wstring key = ToLowerCopy(exePath);
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (!GetFileAttributesExW(exePath.c_str(), GetFileExInfoStandard, &fad)) {
                return {};
            }
            const uint64_t size = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            const uint64_t mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;

            auto it = m_exeMetaCache.find(key);
            if (it != m_exeMetaCache.end() && it->second.fileSize == size && it->second.lastWrite == mtime) {
                return it->second.metadata;
            }
            ExecutableMetadata md = ReadExecutableMetadataRaw(exePath);
            if (m_exeMetaCache.size() >= 512) {
                m_exeMetaCache.clear();
            }
            m_exeMetaCache[key] = { size, mtime, md };
            return md;
        };

        for (Pid pid : uniquePids) {
            if (cancel.load()) return false;
            ProcessIdentity identity;
            bool denied = false;
            bool processExited = false;
            ProcessObservationInfo info;

            if (pid == 0 || pid == 4) {
                identity.pid = pid;
                identity.name = pid == 0 ? L"" : L"System";
                info.identity = identity;
                info.ageAvailable = false;
                info.identityConfidence = pid == 4 ? IdentityConfidence::Verified : IdentityConfidence::OwnerUnavailable;
                info.accessStatusReason = pid == 0 ? L"Endpoint owner PID not provided by Windows table"
                                                   : L"NT Kernel / System pseudo-process";
                enrichFromSnapshotAndScm(pid, info, identity, false);
                info.identity = identity;
                identities[pid] = identity;
                accessDenied[pid] = (pid == 4);
                exited[pid] = false;
                out.processes.push_back(std::move(info));
                continue;
            }

            HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                        static_cast<DWORD>(pid));
            if (!handle) {
                const DWORD err = GetLastError();
                identity.pid = pid;
                identity.creationTime = 0; // Explicitly unverified: NEVER authorizes actions!
                if (err == ERROR_INVALID_PARAMETER) {
                    processExited = true;
                    info.accessStatusReason = L"Process exited before inspection";
                    info.identityConfidence = IdentityConfidence::ProcessExited;
                } else {
                    denied = true;
                    info.accessStatusReason = L"Direct inspection denied (error " + std::to_wstring(err) + L"; protected or elevated process)";
                    info.identityConfidence = IdentityConfidence::RestrictedAccess;
                }
                enrichFromSnapshotAndScm(pid, info, identity, true);
                if (!info.windowsServices.empty()) info.identityConfidence = IdentityConfidence::ServiceAssociated;
                else if (info.hasSnapshotOnlyName) info.identityConfidence = IdentityConfidence::ObservedFilename;
                info.identity = identity;
                info.accessDenied = denied;
                info.processExited = processExited;
                identities[pid] = identity;
                accessDenied[pid] = denied;
                exited[pid] = processExited;
                out.processes.push_back(std::move(info));
                continue;
            }
            ScopedHandle process(handle);

            DWORD exitCode = 0;
            if (GetExitCodeProcess(process.Get(), &exitCode) && exitCode != STILL_ACTIVE) {
                processExited = true;
            }
            FILETIME creation{}, exitTime{}, kernelTime{}, userTime{};
            if (!GetProcessTimes(process.Get(), &creation, &exitTime, &kernelTime, &userTime)) {
                denied = true;
                identity.pid = pid;
                identity.creationTime = 0;
                info.accessStatusReason = L"Process creation time inaccessible";
                info.identityConfidence = IdentityConfidence::RestrictedAccess;
                enrichFromSnapshotAndScm(pid, info, identity, true);
                if (!info.windowsServices.empty()) info.identityConfidence = IdentityConfidence::ServiceAssociated;
                else if (info.hasSnapshotOnlyName) info.identityConfidence = IdentityConfidence::ObservedFilename;
                info.identity = identity;
                info.accessDenied = denied;
                info.processExited = processExited;
                identities[pid] = identity;
                accessDenied[pid] = denied;
                exited[pid] = processExited;
                out.processes.push_back(std::move(info));
                continue;
            }
            ULARGE_INTEGER creationTicks{};
            creationTicks.LowPart = creation.dwLowDateTime;
            creationTicks.HighPart = creation.dwHighDateTime;
            identity.pid = pid;
            identity.creationTime = creationTicks.QuadPart;
            if (processExited || CompareFileTime(&creation, &observationStart) > 0) {
                identity.creationTime = 0;
                info.identity = identity;
                info.processExited = true;
                info.identityConfidence = IdentityConfidence::ProcessExited;
                info.accessStatusReason = L"Process exited or PID reused during sweep";
                enrichFromSnapshotAndScm(pid, info, identity, true);
                identities[pid] = identity;
                exited[pid] = true;
                m_processCache.erase(pid);
                out.processes.push_back(std::move(info));
                continue;
            }

            wchar_t pathBuffer[32768] = { 0 };
            DWORD pathLen = static_cast<DWORD>(sizeof(pathBuffer) / sizeof(pathBuffer[0]));
            bool pathOk = false;
            if (QueryFullProcessImageNameW(process.Get(), 0, pathBuffer, &pathLen) && pathLen > 0) {
                identity.imagePath.assign(pathBuffer, pathLen);
                identity.name = BaseName(identity.imagePath);
                pathOk = true;
            }

            // Validate cache by pid + creation time; PID reuse replaces info.
            auto cached = m_processCache.find(pid);
            if (cached != m_processCache.end() &&
                SameProcessIdentity(cached->second.info.identity, identity) &&
                started - cached->second.observedAt < 30000) {
                info = cached->second.info;
                info.identity = identity;
                out.diagnostics.processCacheHits++;
            } else {
                info = ProcessObservationInfo{};
                info.identity = identity;
                info.accessDenied = false;
                info.processExited = false;
                info.identityConfidence = pathOk ? IdentityConfidence::Verified : IdentityConfidence::ObservedFilename;
                std::wstring commandLine;
                if (QueryCommandLine(process.Get(), commandLine)) {
                    info.runtime = ExtractRuntimeHints(commandLine, identity.name,
                                                       identity.imagePath);
                } else {
                    info.runtime = ExtractRuntimeHints(L"", identity.name, identity.imagePath);
                }
                commandLine.clear();
                commandLine.shrink_to_fit();

                if (pathOk) {
                    info.exeMetadata = lookupExeMetadata(identity.imagePath);
                    info.packagedApp = QueryPackagedAppInfo(process.Get());
                    if (info.packagedApp.available || info.exeMetadata.available) {
                        info.identityConfidence = IdentityConfidence::ApplicationMetadata;
                    }
                }

                {
                    ScopedHandle vmProcess(OpenProcess(
                        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE,
                        static_cast<DWORD>(pid)));
                    FILETIME vmCreation{}, vmExit{}, vmKernel{}, vmUser{};
                    if (vmProcess.Valid() && GetProcessTimes(vmProcess.Get(), &vmCreation, &vmExit, &vmKernel, &vmUser) &&
                        CompareFileTime(&vmCreation, &creation) == 0) {
                        std::wstring cwd;
                        if (!info.runtime.runtime.empty() && QueryWorkingDirectory(vmProcess.Get(), cwd) &&
                            IsFixedDrivePath(cwd)) {
                            info.workingDirectoryAvailable = true;
                            info.workingDirectory = cwd;
                        }
                    }
                }

                std::wstring verifiedFolder;
                if (info.workingDirectoryAvailable && !info.workingDirectory.empty()) {
                    verifiedFolder = info.workingDirectory;
                }
                info.runtime.projectPathCandidate.clear();
                info.runtime.workingDirectoryCandidate.clear();
                if (!verifiedFolder.empty()) {
                    std::wstring csproj;
                    if (info.runtime.scriptName.size() > 7 &&
                        EqualsIgnoreCase(info.runtime.scriptName.substr(info.runtime.scriptName.size() - 7),
                                         L".csproj")) {
                        csproj = info.runtime.scriptName;
                    }
                    info.project = ResolveProjectMetadata(reader, verifiedFolder, {}, csproj, 4);
                    info.project.folderVerified = true;
                }
                info.runtime.scriptName.clear();
                if (m_processCache.size() < 4096 || cached != m_processCache.end()) m_processCache[pid] = {info, started};
            }
            info.processExited = processExited;
            DWORD finalExitCode = STILL_ACTIVE;
            if (GetExitCodeProcess(process.Get(), &finalExitCode) && finalExitCode != STILL_ACTIVE) {
                info.processExited = true;
                identity.creationTime = 0;
                info.identity = identity;
                info.identityConfidence = IdentityConfidence::ProcessExited;
                m_processCache.erase(pid);
            }
            info.accessDenied = denied;
            enrichFromSnapshotAndScm(pid, info, identity, !pathOk);
            if (!info.windowsServices.empty() && info.project.projectName.empty()) {
                info.identityConfidence = IdentityConfidence::ServiceAssociated;
            }
            if (info.identity.creationTime != 0 && observedAt > 0) {
                const uint64_t createdMs = WindowsTicksToUnixMs(info.identity.creationTime);
                if (createdMs > 0 && observedAt >= createdMs) {
                    info.processAgeSeconds = (observedAt - createdMs) / 1000;
                    info.ageAvailable = true;
                }
            }
            info.resources = ResourceSample{}; // resources are sampled on demand only
            info.identity = identity;
            identities[pid] = identity;
            accessDenied[pid] = denied;
            exited[pid] = info.processExited;
            out.processes.push_back(std::move(info));
        }

        // Prune cache entries for PIDs that vanished from the endpoint tables.
        for (auto it = m_processCache.begin(); it != m_processCache.end();) {
            if (uniquePids.find(it->first) == uniquePids.end()) it = m_processCache.erase(it);
            else ++it;
        }

        out.endpoints.reserve(rows.size());
        for (const auto& row : rows) {
            RawEndpointObservation observation;
            observation.endpoint = row.endpoint;
            auto identityIt = identities.find(row.pid);
            if (identityIt != identities.end()) observation.owner = identityIt->second;
            else {
                observation.owner.pid = row.pid;
                observation.owner.name = L"Unknown process";
            }
            observation.ownerAccessDenied = accessDenied[row.pid];
            observation.ownerExited = exited[row.pid];
            observation.observedAtUnixMs = observedAt;
            out.endpoints.push_back(std::move(observation));
        }
        out.diagnostics.enumerationDurationMs =
            NowSteadyMs() >= started ? NowSteadyMs() - started : 0;
        return true;
    }

private:
    struct CachedProcess {
        ProcessObservationInfo info;
        uint64_t observedAt;
    };
    struct CachedExeMeta {
        uint64_t fileSize = 0;
        uint64_t lastWrite = 0;
        ExecutableMetadata metadata;
    };
    std::unordered_map<Pid, CachedProcess> m_processCache;
    std::unordered_map<std::wstring, CachedExeMeta> m_exeMetaCache;
};

class Win32ResourceSampler final : public IResourceSampler {
public:
    bool Sample(const ProcessIdentity& identity, ResourceSample& out) override {
        out = ResourceSample{};
        if (!identity.HasStableIdentity()) return false;
        ScopedHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                         static_cast<DWORD>(identity.pid)));
        if (!process.Valid()) {
            process.Reset(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE,
                                      static_cast<DWORD>(identity.pid)));
        }
        if (!process.Valid()) return false;

        FILETIME creation{}, exitTime{}, kernelTime{}, userTime{};
        if (!GetProcessTimes(process.Get(), &creation, &exitTime, &kernelTime, &userTime)) {
            return false;
        }
        ULARGE_INTEGER creationTicks{};
        creationTicks.LowPart = creation.dwLowDateTime;
        creationTicks.HighPart = creation.dwHighDateTime;
        if (creationTicks.QuadPart == 0 || creationTicks.QuadPart != identity.creationTime) {
            // Identity mismatch (PID reuse or wrong process): invalidate cache.
            std::lock_guard<std::mutex> lock(m_mutex);
            m_cpuState.erase(identity.pid);
            return false;
        }

        const uint64_t nowUnix = NowUnixMs();
        const uint64_t nowSteady = NowSteadyMs();
        out.sampledAtUnixMs = nowUnix;

        const uint64_t createdMs = WindowsTicksToUnixMs(identity.creationTime);
        if (createdMs > 0 && nowUnix >= createdMs) {
            out.uptimeAvailable = true;
            out.uptimeSeconds = (nowUnix - createdMs) / 1000;
        }

        // Memory: use EX counters for private bytes. If unavailable, leave
        // memoryAvailable false rather than reporting fabricated zeros.
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (GetProcessMemoryInfo(process.Get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                                 sizeof(pmc))) {
            out.memoryAvailable = true;
            out.workingSetBytes = static_cast<uint64_t>(pmc.WorkingSetSize);
            out.privateBytes = static_cast<uint64_t>(pmc.PrivateUsage);
        }

        ULARGE_INTEGER kernel{}, user{};
        kernel.LowPart = kernelTime.dwLowDateTime;
        kernel.HighPart = kernelTime.dwHighDateTime;
        user.LowPart = userTime.dwLowDateTime;
        user.HighPart = userTime.dwHighDateTime;
        const uint64_t cpuTicks = kernel.QuadPart + user.QuadPart;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_cpuState.find(identity.pid);
            if (it != m_cpuState.end() && it->second.creationTime != identity.creationTime) {
                m_cpuState.erase(it);
                it = m_cpuState.end();
            }
            if (it != m_cpuState.end()) {
                const uint64_t wallDelta = nowSteady >= it->second.steadyMs
                    ? nowSteady - it->second.steadyMs : 0;
                const uint64_t cpuDelta = cpuTicks >= it->second.cpuTicks
                    ? cpuTicks - it->second.cpuTicks : 0;
                if (wallDelta >= 100 && wallDelta <= 60000 && cpuTicks >= it->second.cpuTicks) {
                    const double percent = (static_cast<double>(cpuDelta) / 10000.0) /
                                           static_cast<double>(wallDelta) * 100.0;
                    out.cpuAvailable = true;
                    out.cpuPercent = percent / GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
                }
                if (wallDelta >= 100) {
                    it->second.cpuTicks = cpuTicks;
                    it->second.steadyMs = nowSteady;
                }
            } else {
                if (m_cpuState.size() >= 128) m_cpuState.clear();
                m_cpuState[identity.pid] = { identity.creationTime, cpuTicks, nowSteady };
            }
        }
        return out.memoryAvailable || out.uptimeAvailable || out.cpuAvailable;
    }

private:
    struct CpuState {
        uint64_t creationTime = 0;
        uint64_t cpuTicks = 0;
        uint64_t steadyMs = 0;
    };
    std::mutex m_mutex;
    std::unordered_map<Pid, CpuState> m_cpuState;
};

} // namespace

std::unique_ptr<IDiscoverySource> CreateWin32DiscoverySource() {
    return std::make_unique<Win32DiscoverySource>();
}

std::unique_ptr<IResourceSampler> CreateWin32ResourceSampler() {
    return std::make_unique<Win32ResourceSampler>();
}

std::wstring QueryWindowsServiceDescription(const std::wstring& serviceName) {
    if (serviceName.empty()) return L"";
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return L"";
    SC_HANDLE svc = OpenServiceW(scm, serviceName.c_str(), SERVICE_QUERY_CONFIG);
    if (!svc) {
        CloseServiceHandle(scm);
        return L"";
    }
    DWORD needed = 0;
    QueryServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, nullptr, 0, &needed);
    std::wstring result;
    if (needed > 0 && needed <= 65536) {
        std::vector<BYTE> buf(needed);
        if (QueryServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, buf.data(), needed, &needed)) {
            auto* desc = reinterpret_cast<SERVICE_DESCRIPTIONW*>(buf.data());
            if (desc && desc->lpDescription) result = desc->lpDescription;
        }
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return result;
}

} // namespace PortPeekPlatform
