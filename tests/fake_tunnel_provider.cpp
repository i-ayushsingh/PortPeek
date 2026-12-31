// Deterministic test-owned fake tunnel provider executable.
// NEVER establishes a real public tunnel or exposes any network service.
// Used solely by portpeek_tests / batch5_tests to verify TunnelManager's real
// Win32 process launch, Job Object containment, pipe draining, cancellation,
// timeout, crash, partial output, and exact destination forwarding.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <string>

namespace {

void WriteOut(const char* s) {
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, static_cast<DWORD>(strlen(s)), &written, nullptr);
}

void WriteErr(const char* s) {
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, static_cast<DWORD>(strlen(s)), &written, nullptr);
}

std::wstring GetArgAfter(int argc, wchar_t** argv, const wchar_t* prefix) {
    const size_t len = wcslen(prefix);
    for (int i = 1; i < argc; ++i) {
        if (wcsncmp(argv[i], prefix, len) == 0) {
            return std::wstring(argv[i] + len);
        }
    }
    return L"";
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    std::wstring urlArg;
    for (int i = 1; i + 1 < argc; ++i) {
        if (wcscmp(argv[i], L"--url") == 0) {
            urlArg = argv[i + 1];
            break;
        }
    }

    const std::wstring mode = GetArgAfter(argc, argv, L"--mode=");
    const std::wstring recordFile = GetArgAfter(argc, argv, L"--record=");

    if (!recordFile.empty() && !urlArg.empty()) {
        std::ofstream f(recordFile, std::ios::binary | std::ios::trunc);
        const int n = WideCharToMultiByte(CP_UTF8, 0, urlArg.c_str(), static_cast<int>(urlArg.size()), nullptr, 0, nullptr, nullptr);
        if (n > 0) {
            std::string u(static_cast<size_t>(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, urlArg.c_str(), static_cast<int>(urlArg.size()), &u[0], n, nullptr, nullptr);
            f << u;
        }
    }

    if (mode == L"grandchild") {
        const std::wstring pidFile = GetArgAfter(argc, argv, L"--pidfile=");
        if (!pidFile.empty()) {
            std::ofstream f(pidFile, std::ios::binary | std::ios::trunc);
            f << GetCurrentProcessId();
        }
        Sleep(30000);
        return 0;
    }

    if (mode == L"normal") {
        WriteErr("INF Requesting new quick Tunnel on trycloudflare.com...\n");
        Sleep(80);
        WriteErr("INF +------------------------------------------+\n");
        WriteErr("INF |  https://fake-unit-test.trycloudflare.com |\n");
        WriteErr("INF +------------------------------------------+\n");
        Sleep(40);
        WriteErr("INF Registered tunnel connection connIndex=0\n");
        Sleep(15000);
        return 0;
    }

    if (mode == L"partial") {
        WriteOut("INF starting https://par");
        Sleep(60);
        WriteOut("tial-chunk.trycloudflare.com\n");
        Sleep(40);
        WriteOut("INF Registered tunnel connection\n");
        Sleep(15000);
        return 0;
    }

    if (mode == L"delayed") {
        Sleep(400);
        WriteErr("INF https://delayed-ok.trycloudflare.com\n");
        Sleep(15000);
        return 0;
    }

    if (mode == L"malformed") {
        WriteErr("INF https://not-trusted.example.com\n");
        WriteErr("INF https://bad.trycloudflare.com@evil.com\n");
        Sleep(15000);
        return 0;
    }

    if (mode == L"crash") {
        WriteErr("ERR Failed to request quick tunnel\n");
        Sleep(50);
        return 42;
    }

    if (mode == L"hang") {
        Sleep(30000);
        return 0;
    }

    if (mode == L"spawn_child") {
        const std::wstring pidFile = GetArgAfter(argc, argv, L"--pidfile=");
        wchar_t selfPath[MAX_PATH] = { 0 };
        GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(selfPath) + L"\" --mode=grandchild --pidfile=" + pidFile;
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(selfPath, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        WriteErr("INF https://job-tree-test.trycloudflare.com\n");
        WriteErr("INF Registered tunnel connection\n");
        Sleep(30000);
        return 0;
    }

    return 1;
}
