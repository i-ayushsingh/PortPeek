#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "app_discovery.h"
#include "core/json_object.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <shlobj.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <sstream>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")

namespace {

constexpr size_t kMaxManifestBytes = 65536;
constexpr int kMaxHttpResponseBytes = 8192;

std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    const int sizeNeeded = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.c_str(),
                                               static_cast<int>(str.length()), nullptr, 0);
    if (sizeNeeded <= 0) return L"";
    std::wstring wstr(sizeNeeded, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.c_str(),
                        static_cast<int>(str.length()), &wstr[0], sizeNeeded);
    return wstr;
}

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring TrimW(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

bool UnquoteJsonString(std::wstring_view raw, std::wstring& out) {
    if (raw.size() < 2 || raw.front() != L'"' || raw.back() != L'"') return false;
    out.clear();
    out.reserve(raw.size() - 2);
    for (size_t i = 1; i + 1 < raw.size(); ++i) {
        wchar_t ch = raw[i];
        if (ch == L'\\') {
            if (i + 1 >= raw.size() - 1) return false;
            ch = raw[++i];
            if (ch == L'u') {
                if (i + 4 >= raw.size() - 1) return false;
                uint16_t unit = 0;
                for (int d = 0; d < 4; ++d) {
                    const wchar_t h = static_cast<wchar_t>(std::towlower(raw[++i]));
                    if (h >= L'0' && h <= L'9') unit = static_cast<uint16_t>(unit * 16 + (h - L'0'));
                    else if (h >= L'a' && h <= L'f') unit = static_cast<uint16_t>(unit * 16 + (h - L'a' + 10));
                    else return false;
                }
                ch = static_cast<wchar_t>(unit);
            } else if (ch == L'"' || ch == L'\\' || ch == L'/') {
                // valid escape
            } else {
                return false;
            }
        }
        if (ch < 0x20 && ch != L'\t') return false;
        out.push_back(ch);
    }
    return true;
}

bool ParseStrictJsonInt(std::wstring_view raw, int& out) {
    if (raw.empty() || raw.size() > 10) return false;
    size_t i = 0;
    if (raw[i] == L'-') ++i;
    if (i >= raw.size()) return false;
    for (; i < raw.size(); ++i) {
        if (raw[i] < L'0' || raw[i] > L'9') return false;
    }
    try {
        out = std::stoi(std::wstring(raw));
        return true;
    } catch (...) {
        return false;
    }
}

bool IsSafeLocalHttpUrl(const std::wstring& url) {
    if (url.empty() || url.size() > 512) return false;
    for (wchar_t c : url) {
        if (c <= 0x20 || c == 0x7F) return false;
    }
    const std::wstring low = ToLowerW(url);
    return low.rfind(L"http://localhost:", 0) == 0 ||
           low.rfind(L"http://127.0.0.1:", 0) == 0;
}

void EnsureWinsock() {
    static bool initialized = false;
    if (!initialized) {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
            initialized = true;
        }
    }
}

} // anonymous namespace

// ----------------------------------------------------------------------------
// EpheDiscoveryProvider Implementation
// ----------------------------------------------------------------------------

bool EpheDiscoveryProvider::VerifyLocalPortReachable(uint16_t port, int timeoutMs) {
    if (port == 0) return false;
    EnsureWinsock();

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));

    fd_set writeSet, errSet;
    FD_ZERO(&writeSet);
    FD_ZERO(&errSet);
    FD_SET(s, &writeSet);
    FD_SET(s, &errSet);

    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;

    const int res = select(0, nullptr, &writeSet, &errSet, &tv);
    bool reachable = false;
    if (res > 0 && FD_ISSET(s, &writeSet) && !FD_ISSET(s, &errSet)) {
        int soError = 0;
        int optLen = sizeof(soError);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soError), &optLen) == 0) {
            reachable = (soError == 0);
        }
    }

    closesocket(s);
    return reachable;
}

bool EpheDiscoveryProvider::VerifyEpheHttpResponse(uint16_t port, int timeoutMs) {
    if (port == 0) return false;
    EnsureWinsock();

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    DWORD tvMs = static_cast<DWORD>(std::max(50, std::min(timeoutMs, 1000)));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tvMs), sizeof(tvMs));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tvMs), sizeof(tvMs));

    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));

    fd_set writeSet, errSet;
    FD_ZERO(&writeSet);
    FD_ZERO(&errSet);
    FD_SET(s, &writeSet);
    FD_SET(s, &errSet);
    timeval tv{ 0, static_cast<long>(tvMs) * 1000 };
    if (select(0, nullptr, &writeSet, &errSet, &tv) <= 0 || !FD_ISSET(s, &writeSet) || FD_ISSET(s, &errSet)) {
        closesocket(s);
        return false;
    }

    nonBlocking = 0;
    ioctlsocket(s, FIONBIO, &nonBlocking);

    const std::string req = "GET / HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
                            "\r\nConnection: close\r\nUser-Agent: PortPeek\r\n\r\n";
    send(s, req.c_str(), static_cast<int>(req.size()), 0);

    std::string resp;
    resp.reserve(2048);
    char buf[1024];
    while (static_cast<int>(resp.size()) < kMaxHttpResponseBytes) {
        const int n = recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, n);
    }
    closesocket(s);

    if (resp.rfind("HTTP/1.", 0) != 0) return false;
    std::string lower = resp;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    // Must carry explicit Ephe marker (header, title, or JSON identity), never accept arbitrary localhost servers.
    return lower.find("x-ephe") != std::string::npos ||
           lower.find("ephe") != std::string::npos;
}

bool EpheDiscoveryProvider::ParseAndValidateManifest(const std::string& jsonContent,
                                                     DiscoveredSession& outSession,
                                                     std::wstring* outReason) {
    auto fail = [&](const wchar_t* reason) -> bool {
        if (outReason) *outReason = reason;
        return false;
    };

    if (jsonContent.empty() || jsonContent.size() > kMaxManifestBytes) {
        return fail(L"Manifest empty or exceeds size limit");
    }
    const std::wstring wjson = Utf8ToWide(jsonContent);
    if (wjson.empty()) return fail(L"Invalid UTF-8 in manifest");

    bool hasSchema = false;
    int schemaVersion = 1;
    std::wstring appId, appName = L"Ephe", status, localUrl, hostUrl, sessionId, sessionName, version;
    int portInt = 0;
    int devices = 0;
    bool parseError = false;

    const bool ok = PortPeekCore::JsonObjectReader(wjson).Read([&](std::wstring_view key, std::wstring_view raw) {
        if (key == L"schemaVersion") {
            hasSchema = true;
            if (!ParseStrictJsonInt(raw, schemaVersion)) parseError = true;
        } else if (key == L"applicationId") {
            if (!UnquoteJsonString(raw, appId)) parseError = true;
        } else if (key == L"application") {
            if (!UnquoteJsonString(raw, appName)) parseError = true;
        } else if (key == L"status") {
            if (!UnquoteJsonString(raw, status)) parseError = true;
        } else if (key == L"port") {
            if (!ParseStrictJsonInt(raw, portInt)) parseError = true;
        } else if (key == L"localUrl") {
            if (!UnquoteJsonString(raw, localUrl)) parseError = true;
        } else if (key == L"hostUrl") {
            if (!UnquoteJsonString(raw, hostUrl)) parseError = true;
        } else if (key == L"sessionId") {
            if (!UnquoteJsonString(raw, sessionId)) parseError = true;
        } else if (key == L"sessionName") {
            if (!UnquoteJsonString(raw, sessionName)) parseError = true;
        } else if (key == L"version") {
            if (!UnquoteJsonString(raw, version)) parseError = true;
        } else if (key == L"connectedDevices") {
            if (!ParseStrictJsonInt(raw, devices)) parseError = true;
        }
    });

    if (!ok || parseError) return fail(L"Malformed manifest JSON");
    if (hasSchema && schemaVersion != 1) return fail(L"Unsupported schemaVersion");

    if (!appId.empty() && ToLowerW(appId) != L"ephe") return fail(L"Not an Ephe manifest");
    if (appId.empty() && ToLowerW(appName) != L"ephe") return fail(L"Not an Ephe manifest");
    if (appId.empty()) appId = L"ephe";

    if (ToLowerW(status) != L"active") return fail(L"Session not active");
    if (portInt < 1 || portInt > 65535) return fail(L"Invalid session port");
    if (!IsSafeLocalHttpUrl(localUrl)) return fail(L"Unsafe or missing localUrl");
    if (!hostUrl.empty() && !IsSafeLocalHttpUrl(hostUrl)) hostUrl.clear();
    if (TrimW(sessionId).empty()) return fail(L"Missing sessionId");
    if (TrimW(sessionName).empty()) sessionName = L"Ephe Session";
    if (devices < 0) devices = 0;

    outSession.applicationId = appId;
    outSession.applicationName = appName;
    outSession.sessionId = sessionId;
    outSession.sessionName = sessionName;
    outSession.version = version;
    outSession.port = static_cast<uint16_t>(portInt);
    outSession.localUrl = localUrl;
    outSession.hostUrl = hostUrl;
    outSession.status = status;
    outSession.connectedDevices = devices;
    return true;
}

EpheDiscoveryReport EpheDiscoveryProvider::DiscoverDetailed(const std::wstring& directoryPath,
                                                            bool verifyReachability,
                                                            bool verifyEpheHttp) {
    EpheDiscoveryReport report;
    report.epheInstalled = EpheLauncher::IsEpheAvailable();

    std::wstring dir = directoryPath;
    if (dir.empty()) {
        wchar_t localAppData[MAX_PATH] = { 0 };
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
            const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
            if (len == 0 || len >= MAX_PATH) {
                report.status = report.epheInstalled ? EpheIntegrationStatus::InstalledInactive : EpheIntegrationStatus::NotInstalled;
                report.detail = L"Could not resolve local application data directory.";
                return report;
            }
        }
        dir = std::wstring(localAppData) + L"\\Ephe\\PortPeek";
    }

    std::wstring searchPattern = dir;
    if (!searchPattern.empty() && searchPattern.back() != L'\\') searchPattern += L'\\';
    searchPattern += L"*.json";

    WIN32_FIND_DATAW findData{};
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &findData);
    if (hFind == INVALID_HANDLE_VALUE) {
        report.status = report.epheInstalled ? EpheIntegrationStatus::InstalledInactive : EpheIntegrationStatus::NotInstalled;
        report.detail = report.epheInstalled
            ? L"Ephe is installed. No active sessions found."
            : L"Ephe is an optional local integration and is not installed.";
        return report;
    }

    size_t scanned = 0;
    do {
        if (!(findData.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
            findData.nFileSizeHigh == 0 && findData.nFileSizeLow <= kMaxManifestBytes) {
            std::wstring filePath = dir;
            if (!filePath.empty() && filePath.back() != L'\\') filePath += L'\\';
            filePath += findData.cFileName;

            std::ifstream file(filePath, std::ios::in | std::ios::binary);
            if (file.is_open()) {
                std::string content(kMaxManifestBytes + 1, '\0');
                file.read(content.data(), static_cast<std::streamsize>(content.size()));
                content.resize(static_cast<size_t>(file.gcount()));
                DiscoveredSession sess;
                std::wstring reason;
                if (content.size() <= kMaxManifestBytes && ParseAndValidateManifest(content, sess, &reason)) {
                    if (!verifyReachability || VerifyLocalPortReachable(sess.port, 40)) {
                        if (!verifyEpheHttp || VerifyEpheHttpResponse(sess.port, 150)) {
                            report.sessions.push_back(std::move(sess));
                        } else {
                            ++report.staleCount;
                        }
                    } else {
                        ++report.staleCount;
                    }
                } else {
                    if (reason.find(L"Unsupported schemaVersion") != std::wstring::npos) {
                        ++report.unsupportedVersionCount;
                    } else if (reason.find(L"Malformed") != std::wstring::npos) {
                        ++report.malformedCount;
                    }
                }
            }
        }
    } while (++scanned < 64 && FindNextFileW(hFind, &findData));
    FindClose(hFind);

    if (!report.sessions.empty()) {
        report.status = EpheIntegrationStatus::Active;
        report.detail = std::to_wstring(report.sessions.size()) + L" active Ephe session(s) verified.";
    } else if (report.unsupportedVersionCount > 0) {
        report.status = EpheIntegrationStatus::UnsupportedProtocol;
        report.detail = L"Found an Ephe manifest using an unsupported protocol version.";
    } else if (report.malformedCount > 0) {
        report.status = EpheIntegrationStatus::MalformedManifest;
        report.detail = L"Ignored malformed Ephe session manifest(s).";
    } else if (report.staleCount > 0) {
        report.status = EpheIntegrationStatus::StaleOnly;
        report.detail = std::to_wstring(report.staleCount) + L" stale session manifest(s) skipped (listener stopped or identity mismatch).";
    } else {
        report.status = report.epheInstalled ? EpheIntegrationStatus::InstalledInactive : EpheIntegrationStatus::NotInstalled;
        report.detail = report.epheInstalled
            ? L"Ephe is installed. No active sessions found."
            : L"Ephe is an optional local integration and is not installed.";
    }
    return report;
}

std::vector<DiscoveredSession> EpheDiscoveryProvider::DiscoverFromDirectory(const std::wstring& directoryPath,
                                                                            bool verifyReachability) {
    // Keep existing fixture callers compatible (do not force HTTP banner probe when callers pass verifyReachability=false).
    return DiscoverDetailed(directoryPath, verifyReachability, false).sessions;
}

std::vector<DiscoveredSession> EpheDiscoveryProvider::DiscoverSessions() {
    return DiscoverDetailed(L"", true, false).sessions;
}

// ----------------------------------------------------------------------------
// AppDiscoveryManager Implementation
// ----------------------------------------------------------------------------

AppDiscoveryManager::AppDiscoveryManager() {
    RegisterProvider(std::make_unique<EpheDiscoveryProvider>());
}

AppDiscoveryManager& AppDiscoveryManager::Instance() {
    static AppDiscoveryManager s_instance;
    return s_instance;
}

void AppDiscoveryManager::RegisterProvider(std::unique_ptr<IAppDiscoveryProvider> provider) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (provider) m_providers.push_back(std::move(provider));
}

std::vector<DiscoveredSession> AppDiscoveryManager::DiscoverAllVerifiedSessions() {
    std::vector<DiscoveredSession> allSessions;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& provider : m_providers) {
            if (provider) {
                auto sessions = provider->DiscoverSessions();
                allSessions.insert(allSessions.end(), sessions.begin(), sessions.end());
            }
        }
        m_cachedSessions = allSessions;
    }
    return allSessions;
}

std::vector<DiscoveredSession> AppDiscoveryManager::GetCachedSessions() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_cachedSessions;
}

void AppDiscoveryManager::Refresh() {
    DiscoverAllVerifiedSessions();
}

// ----------------------------------------------------------------------------
// EpheLauncher Implementation
// ----------------------------------------------------------------------------

namespace {

bool FileExistsLocal(const std::wstring& path) {
    const DWORD attrib = GetFileAttributesW(path.c_str());
    return (attrib != INVALID_FILE_ATTRIBUTES && !(attrib & FILE_ATTRIBUTE_DIRECTORY));
}

std::wstring QueryAppPathsRegistry(HKEY rootKey, const wchar_t* subKey) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(rootKey, subKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t pathBuf[MAX_PATH] = { 0 };
        DWORD bufSize = sizeof(pathBuf);
        DWORD type = 0;
        const LONG res = RegQueryValueExW(hKey, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(pathBuf), &bufSize);
        RegCloseKey(hKey);
        if (res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            std::wstring found(pathBuf);
            if (FileExistsLocal(found)) return found;
        }
    }
    return L"";
}

} // anonymous namespace

std::wstring EpheLauncher::FindEpheExecutable() {
    std::wstring regPath = QueryAppPathsRegistry(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\ephe.exe");
    if (!regPath.empty()) return regPath;

    regPath = QueryAppPathsRegistry(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\ephe.exe");
    if (!regPath.empty()) return regPath;

    wchar_t localAppData[MAX_PATH] = { 0 };
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        std::wstring p1 = std::wstring(localAppData) + L"\\Programs\\Ephe\\ephe.exe";
        if (FileExistsLocal(p1)) return p1;
        std::wstring p2 = std::wstring(localAppData) + L"\\Ephe\\ephe.exe";
        if (FileExistsLocal(p2)) return p2;
    }

    wchar_t progFiles[MAX_PATH] = { 0 };
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, 0, progFiles))) {
        std::wstring p3 = std::wstring(progFiles) + L"\\Ephe\\ephe.exe";
        if (FileExistsLocal(p3)) return p3;
    }

    wchar_t progFilesX86[MAX_PATH] = { 0 };
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILESX86, nullptr, 0, progFilesX86))) {
        std::wstring p4 = std::wstring(progFilesX86) + L"\\Ephe\\ephe.exe";
        if (FileExistsLocal(p4)) return p4;
    }

    wchar_t foundInPath[MAX_PATH] = { 0 };
    const DWORD len = SearchPathW(nullptr, L"ephe.exe", nullptr, MAX_PATH, foundInPath, nullptr);
    if (len > 0 && len < MAX_PATH && FileExistsLocal(foundInPath)) {
        return std::wstring(foundInPath);
    }

    return L"";
}

bool EpheLauncher::IsEpheAvailable() {
    return !FindEpheExecutable().empty();
}

bool EpheLauncher::LaunchNewSession(const std::wstring& customExePath) {
    const std::wstring exePath = !customExePath.empty() ? customExePath : FindEpheExecutable();
    if (exePath.empty() || !FileExistsLocal(exePath)) return false;

    std::wstring cmdLine = L"\"" + exePath + L"\" --new-session";
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    const BOOL success = CreateProcessW(
        exePath.c_str(),
        cmdBuf.data(),
        nullptr, nullptr, FALSE,
        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP,
        nullptr, nullptr,
        &si, &pi);

    if (success) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    return false;
}
