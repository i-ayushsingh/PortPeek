#include "ports.h"
#include "process_util.h"
#include "probe.h"
#include "alias.h"
#include "lan.h"
#include "config.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <shellapi.h>

#include <map>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <atomic>
#include <sstream>
#include <cwctype>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "shell32.lib")

namespace {

std::wstring ToLower(std::wstring str) {
    std::transform(str.begin(), str.end(), str.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return str;
}

bool ContainsSubstr(const std::wstring& haystack, const wchar_t* needle) {
    return haystack.find(needle) != std::wstring::npos;
}

struct RawBinding {
    uint16_t port;
    DWORD pid;
    std::wstring protocol;
    std::wstring addressFamily;
    std::wstring address;
};

void CollectIpv4Listeners(std::vector<RawBinding>& out) {
    DWORD dwSize = 0;
    DWORD ret = GetExtendedTcpTable(nullptr, &dwSize, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
    std::vector<BYTE> buffer;

    while (ret == ERROR_INSUFFICIENT_BUFFER) {
        buffer.resize(dwSize);
        ret = GetExtendedTcpTable(buffer.data(), &dwSize, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
    }

    if (ret == NO_ERROR && !buffer.empty()) {
        auto* table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            const auto& row = table->table[i];
            if (row.dwState == MIB_TCP_STATE_LISTEN) {
                uint16_t port = ntohs(static_cast<u_short>(row.dwLocalPort & 0xFFFF));
                if (port > 0) {
                    wchar_t address[INET_ADDRSTRLEN] = { 0 };
                    IN_ADDR addr{};
                    addr.s_addr = row.dwLocalAddr;
                    if (!InetNtopW(AF_INET, &addr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    out.push_back({ port, row.dwOwningPid, L"tcp", L"IPv4", address });
                }
            }
        }
    }
}

void CollectIpv6Listeners(std::vector<RawBinding>& out) {
    DWORD dwSize = 0;
    DWORD ret = GetExtendedTcpTable(nullptr, &dwSize, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0);
    std::vector<BYTE> buffer;

    while (ret == ERROR_INSUFFICIENT_BUFFER) {
        buffer.resize(dwSize);
        ret = GetExtendedTcpTable(buffer.data(), &dwSize, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0);
    }

    if (ret == NO_ERROR && !buffer.empty()) {
        auto* table6 = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buffer.data());
        for (DWORD i = 0; i < table6->dwNumEntries; ++i) {
            const auto& row = table6->table[i];
            if (row.dwState == MIB_TCP_STATE_LISTEN) {
                uint16_t port = ntohs(static_cast<u_short>(row.dwLocalPort & 0xFFFF));
                if (port > 0) {
                    wchar_t address[INET6_ADDRSTRLEN] = { 0 };
                    if (!InetNtopW(AF_INET6, row.ucLocalAddr, address,
                                   static_cast<DWORD>(sizeof(address) / sizeof(address[0])))) {
                        address[0] = L'\0';
                    }
                    out.push_back({ port, row.dwOwningPid, L"tcp", L"IPv6", address });
                }
            }
        }
    }
}

struct CachedPidInfo {
    std::wstring processName;
    PortPeekCore::ProcessIdentity identity;
    std::wstring commandLine;
    ProcessUtil::ProjectInfo projectInfo;
    size_t memoryMb = 0;
};

std::atomic<uint64_t> g_snapshotGeneration{ 0 };

} // namespace

bool IsDevelopmentServer(uint16_t port, const std::wstring& processName, DWORD pid) {
    if (pid == 0 || pid == 4) return false;
    if (port == 135 || port == 139 || port == 445 || port == 5357) return false;

    std::wstring lowerName = ToLower(processName);

    if (ContainsSubstr(lowerName, L"language_server") ||
        ContainsSubstr(lowerName, L"powertoys") ||
        ContainsSubstr(lowerName, L"antigravity") ||
        ContainsSubstr(lowerName, L"svchost") ||
        ContainsSubstr(lowerName, L"services.exe") ||
        ContainsSubstr(lowerName, L"lsass.exe") ||
        ContainsSubstr(lowerName, L"spoolsv.exe") ||
        ContainsSubstr(lowerName, L"msmpeng.exe")) {
        return false;
    }

    if (port >= 49152 && lowerName == L"unknown process") {
        return false;
    }

    static const wchar_t* const DEV_RUNTIMES[] = {
        L"node.exe", L"npm.exe", L"npx.exe", L"vite.exe", L"next.exe", L"deno.exe", L"bun.exe", L"electron.exe",
        L"python.exe", L"pythonw.exe", L"python3.exe", L"uvicorn.exe", L"gunicorn.exe", L"flask.exe", L"django.exe", L"fastapi.exe",
        L"go.exe", L"main.exe", L"air.exe",
        L"cargo.exe", L"rust.exe",
        L"java.exe", L"javaw.exe", L"kotlin.exe",
        L"dotnet.exe", L"iisexpress.exe", L"w3wp.exe",
        L"php.exe", L"php-cgi.exe",
        L"ruby.exe", L"rails.exe",
        L"nginx.exe", L"caddy.exe", L"httpd.exe", L"apache.exe",
        L"docker.exe", L"docker-proxy.exe",
        L"ollama.exe", L"ollama_llama_server.exe",
        L"postgres.exe", L"mysqld.exe", L"mariadbd.exe", L"redis-server.exe", L"mongod.exe"
    };

    for (const wchar_t* runtime : DEV_RUNTIMES) {
        if (lowerName == runtime) {
            return true;
        }
    }

    bool isStandardDevPort = (port == 80 || port == 443 || port == 5500 || port == 5501 ||
                             (port >= 3000 && port <= 3999) ||
                             (port >= 4000 && port <= 4999) ||
                             (port >= 5000 && port <= 5999) ||
                             (port >= 8000 && port <= 8999) ||
                             (port >= 9000 && port <= 9999));

    if (isStandardDevPort && lowerName != L"unknown process") {
        return true;
    }

    return false;
}

std::wstring ListeningPort::GetSparklineString() const {
    if (latencyHistory.empty()) return L"";
    std::wstring s = L"[ ";
    for (size_t i = 0; i < latencyHistory.size(); ++i) {
        if (i > 0) s += L"─";
        s += std::to_wstring(latencyHistory[i]);
    }
    s += L"ms ]";
    return s;
}

std::vector<ListeningPort> EnumerateListeningTcpPorts(bool probeHttp) {
    std::vector<RawBinding> rawBindings;
    rawBindings.reserve(64);

    CollectIpv4Listeners(rawBindings);
    CollectIpv6Listeners(rawBindings);

    // Group raw bindings by port while preserving endpoint families/addresses.
    // The primary owner is retained for legacy row projection; listeners owned
    // by that primary process are kept as explicit endpoint identities and any
    // other owners are recorded separately rather than silently stopped.
    std::map<uint16_t, std::vector<RawBinding>> bindingsByPort;
    for (const auto& binding : rawBindings) {
        bindingsByPort[binding.port].push_back(binding);
    }

    const uint64_t generation = ++g_snapshotGeneration;
    std::unordered_map<DWORD, CachedPidInfo> pidCache;
    std::vector<ListeningPort> result;
    result.reserve(bindingsByPort.size());

    for (const auto& [port, bindings] : bindingsByPort) {
        DWORD pid = 0;
        for (const auto& binding : bindings) {
            if (binding.pid != 0) {
                pid = binding.pid;
                break;
            }
        }

        auto cacheIt = pidCache.find(pid);
        if (cacheIt == pidCache.end()) {
            CachedPidInfo info;
            info.identity = ProcessUtil::GetProcessIdentity(pid);
            info.processName = info.identity.name.empty() ? L"Unknown process" : info.identity.name;
            info.commandLine = ProcessUtil::GetProcessCommandLine(pid);
            info.projectInfo = ProcessUtil::ParseCommandLine(info.commandLine, info.processName);
            info.memoryMb    = ProcessUtil::GetProcessMemoryUsageMb(pid);
            cacheIt = pidCache.emplace(pid, std::move(info)).first;
        }

        const auto& info = cacheIt->second;
        bool isDev = IsDevelopmentServer(port, info.processName, pid);

        ListeningPort entry;
        entry.port          = port;
        entry.pid           = pid;
        entry.processIdentity = info.identity;
        entry.processIdentity.pid = pid;
        if (entry.processIdentity.name.empty()) entry.processIdentity.name = info.processName;
        entry.snapshotGeneration = generation;
        for (const auto& binding : bindings) {
            if (binding.pid == pid) {
                PortPeekCore::ListenerEndpoint endpoint;
                endpoint.protocol = binding.protocol;
                endpoint.addressFamily = binding.addressFamily;
                endpoint.address = binding.address;
                endpoint.port = port;
                bool duplicate = false;
                for (const auto& existing : entry.listeners) {
                    if (PortPeekCore::SameListenerEndpoint(existing, endpoint)) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) entry.listeners.push_back(std::move(endpoint));
            } else if (std::find(entry.otherListenerPids.begin(), entry.otherListenerPids.end(),
                                 static_cast<PortPeekCore::Pid>(binding.pid)) ==
                       entry.otherListenerPids.end()) {
                entry.otherListenerPids.push_back(static_cast<PortPeekCore::Pid>(binding.pid));
            }
        }
        entry.processName   = info.processName;
        entry.projectName   = info.projectInfo.projectName;
        entry.projectFolder = info.projectInfo.projectFolder;
        entry.framework     = info.projectInfo.framework;
        entry.commandLine   = info.commandLine;
        entry.memoryMb      = info.memoryMb;
        entry.isDevServer   = isDev;
        entry.protocol      = L"http";
        entry.isOrphaned    = ProcessUtil::IsProcessOrphaned(pid, info.processName);

        // Custom Alias check (.portpeek / portpeek.json)
        std::wstring alias = AliasManager::GetAliasForPort(port);
        if (!alias.empty()) {
            entry.customAlias = alias;
            entry.projectName = alias;
            if (port == 5432 || port == 3306 || port == 6379 || port == 27017 || port == 11434) {
                entry.isDevServer = true;
            }
        }

        entry.lanUrl = LanUtil::FormatLanUrl(port, entry.protocol);

        // Perform fast non-blocking loopback probe for dev servers & aliased ports only if probeHttp is requested
        if (entry.isDevServer && probeHttp) {
            auto probe = NetProbe::ProbeLoopbackPort(port, 30);
            entry.latencyMs = probe.latencyMs;
            entry.health    = probe.health;
            entry.latencyHistory = probe.latencyHistory;

            if (probe.isHttps) {
                entry.protocol = L"https";
                entry.lanUrl   = LanUtil::FormatLanUrl(port, L"https");
            }

            if (!probe.swaggerPath.empty()) {
                entry.swaggerUrl = entry.protocol + L"://localhost:" + std::to_wstring(port) + probe.swaggerPath;
            }

            std::wstring lowerTitle = ToLower(probe.htmlTitle);
            std::wstring lowerProc = ToLower(info.processName);

            if (lowerProc == L"code.exe" || lowerTitle.find(L"listing directory") != std::wstring::npos || lowerTitle.find(L"index of /") != std::wstring::npos) {
                if (lowerProc == L"code.exe" || port == 5500 || port == 5501) {
                    if (entry.customAlias.empty()) entry.projectName = L"VS Code Live Server";
                    entry.framework   = L"Live Server";
                } else {
                    if (entry.customAlias.empty()) entry.projectName = L"Directory Server";
                }
                entry.pageTitle = L"";
            } else if (!probe.htmlTitle.empty()) {
                entry.pageTitle = std::move(probe.htmlTitle);
            }

            if (!probe.frameworkHeader.empty()) {
                entry.framework = std::move(probe.frameworkHeader);
            }

            if (!probe.serverHeader.empty()) {
                entry.serverHeader = std::move(probe.serverHeader);
            }
        }

        result.push_back(std::move(entry));
    }

    return result;
}

bool OpenUrlInBrowser(const std::wstring& url, const std::wstring& customBrowserExe) {
    if (url.empty()) return false;
    // Reject non-HTTP/HTTPS schemes at this browser launch boundary.
    std::wstring low = ToLower(url);
    if (low.rfind(L"http://", 0) != 0 && low.rfind(L"https://", 0) != 0) {
        return false;
    }

    std::wstring targetExe = customBrowserExe;
    if (targetExe.empty()) {
        auto mode = ConfigManager::GetBrowserMode();
        if (mode == ConfigManager::BrowserMode::CustomBrowser) {
            targetExe = ConfigManager::GetCustomBrowserPath();
            if (targetExe.empty()) return false;
            const DWORD attrs = GetFileAttributesW(targetExe.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                // Configured custom browser was removed or moved — fail honestly rather
                // than silently launching an unexpected browser.
                return false;
            }
        }
    }

    if (!targetExe.empty()) {
        const DWORD attrs = GetFileAttributesW(targetExe.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            return false;
        }
        HINSTANCE hInst = ShellExecuteW(
            nullptr,
            L"open",
            targetExe.c_str(),
            url.c_str(),
            nullptr,
            SW_SHOWNORMAL
        );
        return (reinterpret_cast<INT_PTR>(hInst) > 32);
    }

    HINSTANCE hInst = ShellExecuteW(
        nullptr,
        L"open",
        url.c_str(),
        nullptr,
        nullptr,
        SW_SHOWNORMAL
    );

    return (reinterpret_cast<INT_PTR>(hInst) > 32);
}

bool OpenPortInBrowser(uint16_t port, const std::wstring& protocol, const std::wstring& customBrowserExe) {
    if (port == 0) return false;
    std::wstring url = protocol + L"://localhost:" + std::to_wstring(port);
    return OpenUrlInBrowser(url, customBrowserExe);
}

void OpenAllPortsInBrowser(const std::vector<ListeningPort>& ports) {
    for (const auto& p : ports) {
        if (p.isDevServer) {
            if (!p.webUrl.empty()) OpenUrlInBrowser(p.webUrl);
            else if (p.serviceKey.empty()) OpenPortInBrowser(p.port, p.protocol);
        }
    }
}

bool CopyTextToClipboard(HWND hWnd, const std::wstring& text) {
    if (text.empty()) return false;

    if (!OpenClipboard(hWnd)) return false;
    EmptyClipboard();

    size_t byteCount = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hGlob = GlobalAlloc(GMEM_MOVEABLE, byteCount);
    if (!hGlob) {
        CloseClipboard();
        return false;
    }

    void* pBuf = GlobalLock(hGlob);
    if (pBuf) {
        memcpy(pBuf, text.c_str(), byteCount);
        GlobalUnlock(hGlob);
        SetClipboardData(CF_UNICODETEXT, hGlob);
    } else {
        GlobalFree(hGlob);
    }

    CloseClipboard();
    return true;
}

std::wstring GeneratePortsMarkdown(const std::vector<ListeningPort>& ports) {
    std::wstringstream ss;
    ss << L"### Active Local Ports (PortPeek)\n\n";

    bool hasDev = false;
    for (const auto& p : ports) {
        if (!p.isDevServer || (!p.serviceKey.empty() && p.webUrl.empty())) continue;
        hasDev = true;

        std::wstring title = !p.pageTitle.empty() ? p.pageTitle : (!p.projectName.empty() ? p.projectName : p.processName);
        const auto url = p.webUrl.empty() ? p.protocol + L"://localhost:" + std::to_wstring(p.port) : p.webUrl;
        ss << L"- [" << title << L"](" << url << L")";
        ss << L" — `" << p.processName << L"`";
        if (!p.framework.empty()) {
            ss << L" (" << p.framework << L")";
        }
        if (p.memoryMb > 0) {
            ss << L" • " << p.memoryMb << L" MB";
        }
        ss << L" • PID " << p.pid << L"\n";
    }

    if (!hasDev) {
        ss << L"*No active dev servers currently listening.*\n";
    }

    return ss.str();
}
