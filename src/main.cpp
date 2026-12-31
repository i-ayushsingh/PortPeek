#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>

#include "canvas_process.h"
#include "config.h"
#include "tray.h"
#include "theme.h"
#ifdef PORTPEEK_ENABLE_DEV_TOOLS
#include "ui/screenshot_harness.h"
#include "ui/canvas_verify.h"
#endif
#include <shellapi.h>

#pragma comment(linker, "/SUBSYSTEM:WINDOWS")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "psapi.lib")

namespace {
const wchar_t SINGLE_INSTANCE_MUTEX[] = L"PortPeek_SingleInstance_Mutex_7F8A";
const wchar_t SHOW_PORTPEEK_MSG[]      = L"PortPeek_ShowFlyout_Msg_7F8A";
}

int WINAPI wWinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ PWSTR lpCmdLine,
    _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    // Optional isolated Canvas child process mode (same distributed executable;
    // never acquires the tray single-instance mutex).
    if (lpCmdLine && wcsstr(lpCmdLine, L"--canvas") != nullptr
#ifdef PORTPEEK_ENABLE_DEV_TOOLS
        && wcsstr(lpCmdLine, L"--verify-batch4-canvas") == nullptr
        && wcsstr(lpCmdLine, L"--diag-batch4.5") == nullptr
#endif
        ) {
        return MobileCanvas::RunCanvasChildProcess(hInstance, lpCmdLine);
    }

#ifdef PORTPEEK_ENABLE_DEV_TOOLS
    // Optional isolated visual verification hooks (dev/QA builds only; excluded from distributed RC).
    if (lpCmdLine && wcsstr(lpCmdLine, L"--diag-batch4.5") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch4.5";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--diag-batch4.5") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RunBatch45Diagnostics(hInstance, outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--verify-batch4-canvas") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch4";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--verify-batch4-canvas") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RunBatch4CanvasVerification(hInstance, outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch6.5-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch6.5\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch6.5-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch65Screenshots(outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch6-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch6\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch6-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch6Screenshots(outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch5.5-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch5.5\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch5.5-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch55Screenshots(outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch5-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch5\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch5-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch5Screenshots(outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch3.5-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch3.5\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch3.5-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch35Screenshots(outDir);
    }
    if (lpCmdLine && wcsstr(lpCmdLine, L"--render-batch3-screenshots") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring outDir = L"out\\batch3\\screenshots";
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--render-batch3-screenshots") == 0) {
                    outDir = argv[i + 1];
                    break;
                }
            }
            LocalFree(argv);
        }
        return PortPeekUi::RenderBatch3Screenshots(outDir);
    }
#endif

#ifdef PORTPEEK_ENABLE_DEV_TOOLS
    // Optional isolated QA runtime mode (dev/QA builds only — excluded from distributed RC).
    const bool qaIsolated = (lpCmdLine && wcsstr(lpCmdLine, L"--qa-isolated") != nullptr);
#else
    const bool qaIsolated = false;
#endif
    const std::wstring qaSuffix = std::to_wstring(GetCurrentProcessId());
    std::wstring qaRegRoot;
    if (qaIsolated) {
        qaRegRoot = L"Software\\PortPeekQA\\" + qaSuffix;
        ConfigManager::SetRegistryKeysForTesting(qaRegRoot + L"\\Config", qaRegRoot + L"\\Run");
        TrayManager::Instance().EnableQaIsolatedMode(qaSuffix);
    }

    // 1. Enforce single instance so multiple launches don't clutter the system tray.
    // If already running, wake up the active instance and display the flyout immediately!
    const std::wstring mutexName = qaIsolated
        ? (std::wstring(SINGLE_INSTANCE_MUTEX) + L"_QA_" + qaSuffix)
        : std::wstring(SINGLE_INSTANCE_MUTEX);
    SetLastError(0);
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    if (!hMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        if (!qaIsolated) {
            AllowSetForegroundWindow(ASFW_ANY);
            UINT uMsgShow = RegisterWindowMessageW(SHOW_PORTPEEK_MSG);
            HWND hExisting = FindWindowW(L"PortPeek_Hidden_Msg_Class", nullptr);
            if (hExisting) {
                PostMessageW(hExisting, uMsgShow, 0, 0);
            } else {
                PostMessageW(HWND_BROADCAST, uMsgShow, 0, 0);
            }
        }
        return 0;
    }

    // 2. Initialize Dark Mode preference before creating any windows or menus
    ThemeManager::Instance().Initialize();

    // 3. Initialize Winsock
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
        return 1;
    }

    // 4. Initialize System Tray Manager and hidden message window
    if (!TrayManager::Instance().Initialize(hInstance)) {
        WSACleanup();
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
        return 1;
    }

    // 5. Native Win32 Message Loop
    MSG msg = {};
    BOOL bRet = 0;
    while ((bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // 6. Cleanup
    TrayManager::Instance().Shutdown();
    WSACleanup();

    if (qaIsolated && !qaRegRoot.empty()) {
        ConfigManager::SetRegistryKeysForTesting(L"", L"");
        RegDeleteTreeW(HKEY_CURRENT_USER, qaRegRoot.c_str());
    }

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }

    return static_cast<int>(msg.wParam);
}
