#include "free_port_win32.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <shlobj.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")

namespace PortPeekPlatform {

namespace {

bool FileExistsLocal(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExistsLocal(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring GetEnvStr(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2] = { 0 };
    const DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
    return (n > 0 && n < std::size(buf)) ? std::wstring(buf, n) : L"";
}

} // namespace

PortPeekCore::PortAvailability Win32LocalPortBindChecker::CheckTcpBind(
    const std::wstring& bindingAddress, std::uint16_t port) {
    if (port == 0) return PortPeekCore::PortAvailability::InvalidPort;

    const std::wstring addr = bindingAddress.empty() ? L"127.0.0.1" : bindingAddress;
    const bool isIpv6 = (addr.find(L':') != std::wstring::npos);

    SOCKET s = socket(isIpv6 ? AF_INET6 : AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return PortPeekCore::PortAvailability::UnknownError;
    }

    // Use SO_EXCLUSIVEADDRUSE so another process listening with SO_REUSEADDR is detected properly.
    int exclusive = 1;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));

    int bindRes = SOCKET_ERROR;
    int lastErr = 0;

    if (isIpv6) {
        std::wstring clean = addr;
        if (clean.size() >= 2 && clean.front() == L'[' && clean.back() == L']') {
            clean = clean.substr(1, clean.size() - 2);
        }
        sockaddr_in6 sa{};
        sa.sin6_family = AF_INET6;
        sa.sin6_port = htons(port);
        if (InetPtonW(AF_INET6, clean.c_str(), &sa.sin6_addr) != 1) {
            closesocket(s);
            return PortPeekCore::PortAvailability::UnsupportedBinding;
        }
        bindRes = bind(s, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
        if (bindRes == SOCKET_ERROR) lastErr = WSAGetLastError();
    } else {
        sockaddr_in sa{};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        if (InetPtonW(AF_INET, addr.c_str(), &sa.sin_addr) != 1) {
            closesocket(s);
            return PortPeekCore::PortAvailability::UnsupportedBinding;
        }
        bindRes = bind(s, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
        if (bindRes == SOCKET_ERROR) lastErr = WSAGetLastError();
    }

    // Release temporary test socket immediately!
    closesocket(s);

    if (bindRes == 0) {
        return PortPeekCore::PortAvailability::AvailableAtCheckTime;
    }
    if (lastErr == WSAEADDRINUSE) {
        return PortPeekCore::PortAvailability::Occupied;
    }
    if (lastErr == WSAEACCES) {
        return PortPeekCore::PortAvailability::AccessDenied;
    }
    if (lastErr == WSAEADDRNOTAVAIL || lastErr == WSAEAFNOSUPPORT) {
        return PortPeekCore::PortAvailability::UnsupportedBinding;
    }
    return PortPeekCore::PortAvailability::UnknownError;
}

std::vector<PortPeekCore::EditorCandidate> DiscoverInstalledEditors() {
    std::vector<PortPeekCore::EditorCandidate> out;
    const std::wstring localApp = GetEnvStr(L"LOCALAPPDATA");
    const std::wstring progFiles = GetEnvStr(L"ProgramFiles");

    auto tryAdd = [&](const wchar_t* id, const wchar_t* name, const std::wstring& path) {
        if (path.empty() || !FileExistsLocal(path)) return;
        for (const auto& e : out) {
            if (e.id == id) return;
        }
        out.push_back({ id, name, path });
    };

    if (!localApp.empty()) {
        tryAdd(L"vscode", L"Visual Studio Code", localApp + L"\\Programs\\Microsoft VS Code\\Code.exe");
        tryAdd(L"cursor", L"Cursor", localApp + L"\\Programs\\cursor\\Cursor.exe");
        tryAdd(L"antigravity", L"Antigravity", localApp + L"\\Programs\\Antigravity\\Antigravity.exe");
        tryAdd(L"zed", L"Zed", localApp + L"\\Programs\\Zed\\Zed.exe");
    }
    if (!progFiles.empty()) {
        tryAdd(L"vscode", L"Visual Studio Code", progFiles + L"\\Microsoft VS Code\\Code.exe");
        tryAdd(L"cursor", L"Cursor", progFiles + L"\\Cursor\\Cursor.exe");
        tryAdd(L"vs", L"Visual Studio", progFiles + L"\\Microsoft Visual Studio\\2022\\Community\\Common7\\IDE\\devenv.exe");
        tryAdd(L"vs", L"Visual Studio", progFiles + L"\\Microsoft Visual Studio\\2022\\Professional\\Common7\\IDE\\devenv.exe");
    }
    return out;
}

bool LaunchEditorWithWorkspace(const std::wstring& editorExe, const std::wstring& workspaceFolder, std::wstring* outError) {
    std::wstring reason;
    if (!PortPeekCore::IsValidWorkspacePath(workspaceFolder, reason)) {
        if (outError) *outError = reason;
        return false;
    }
    if (!DirExistsLocal(workspaceFolder)) {
        if (outError) *outError = L"Workspace directory does not exist.";
        return false;
    }
    if (editorExe.empty() || !FileExistsLocal(editorExe)) {
        if (outError) *outError = L"Selected editor executable was not found.";
        return false;
    }

    const std::wstring cmdLine = PortPeekCore::QuoteProcessPathArgument(editorExe) + L" " +
                                 PortPeekCore::BuildEditorArguments(workspaceFolder);
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(editorExe.c_str(), buf.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                        workspaceFolder.c_str(), &si, &pi)) {
        if (outError) *outError = L"Failed to launch editor (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool LaunchTerminalAtWorkspace(const std::wstring& workspaceFolder, std::wstring* outError) {
    std::wstring reason;
    if (!PortPeekCore::IsValidWorkspacePath(workspaceFolder, reason)) {
        if (outError) *outError = reason;
        return false;
    }
    if (!DirExistsLocal(workspaceFolder)) {
        if (outError) *outError = L"Workspace directory does not exist.";
        return false;
    }

    const std::wstring localApp = GetEnvStr(L"LOCALAPPDATA");
    const std::wstring wtPath = localApp.empty() ? L"" : (localApp + L"\\Microsoft\\WindowsApps\\wt.exe");
    const std::wstring winDir = GetEnvStr(L"SystemRoot");
    const std::wstring psPath = winDir.empty() ? L"" : (winDir + L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe");

    std::wstring exe;
    std::wstring args;
    if (!wtPath.empty() && FileExistsLocal(wtPath)) {
        exe = wtPath;
        args = PortPeekCore::BuildTerminalArguments(L"wt.exe", workspaceFolder);
    } else if (!psPath.empty() && FileExistsLocal(psPath)) {
        exe = psPath;
    } else {
        if (outError) *outError = L"No supported terminal executable was found.";
        return false;
    }

    std::wstring cmdLine = PortPeekCore::QuoteProcessPathArgument(exe);
    if (!args.empty()) cmdLine += L" " + args;
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                        workspaceFolder.c_str(), &si, &pi)) {
        if (outError) *outError = L"Failed to open terminal (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

} // namespace PortPeekPlatform
