#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

#include "core/canvas_model.h"

namespace MobileCanvas {

// Child-mode entry point invoked when PortPeek.exe is launched with "--canvas".
// Never acquires the tray single-instance mutex; owns its own WebView2 window
// and exits automatically if the parent process exits.
int RunCanvasChildProcess(HINSTANCE hInstance, LPWSTR lpCmdLine);

// Parent-side lightweight proxy that spawns and manages at most ONE isolated
// "PortPeek.exe --canvas" child process using the same executable binary.
// Keeps WebView2/EmbeddedBrowserWebView.dll completely out of the tray process!
class CanvasProcessHost {
public:
    static CanvasProcessHost& Instance();

    void OpenWithServices(const std::vector<PortPeekCore::CanvasServiceCandidate>& candidates,
                          const std::wstring& explicitUrl = L"",
                          const std::wstring& explicitTitle = L"",
                          int themeOverride = -1);
    void ToggleWithServices(const std::vector<PortPeekCore::CanvasServiceCandidate>& candidates,
                            int themeOverride = -1);
    void NotifyThemeChanged(int themeOverride);
    void Close();
    bool IsRunning();
    DWORD ChildPid() const { return m_childPid; }

private:
    CanvasProcessHost() = default;
    ~CanvasProcessHost();
    CanvasProcessHost(const CanvasProcessHost&) = delete;
    CanvasProcessHost& operator=(const CanvasProcessHost&) = delete;

    bool EnsureChildAlive();
    HWND FindOwnedChildHwnd() const;
    bool SendCommand(ULONG_PTR cmdId, const std::wstring& payload);

    HANDLE m_hChildProc = nullptr;
    DWORD  m_childPid = 0;
};

} // namespace MobileCanvas
