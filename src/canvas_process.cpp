#include "canvas_process.h"

#include "canvas.h"
#include "theme.h"

#include <commctrl.h>
#include <shellapi.h>
#pragma comment(lib, "comctl32.lib")
#include <algorithm>
#include <sstream>

namespace MobileCanvas {

namespace {

// Fixed WM_COPYDATA command tags (strictly validated; zero arbitrary command execution!).
constexpr ULONG_PTR kCmdOpenUrl     = 0x50504301; // payload: http/https URL
constexpr ULONG_PTR kCmdOpenEmpty   = 0x50504302; // payload: empty
constexpr ULONG_PTR kCmdOpenPicker  = 0x50504303; // payload: newline-separated "title\tsecondary\tport\turl"
constexpr ULONG_PTR kCmdSetTheme    = 0x50504304; // payload: "-1", "0", or "1"
constexpr ULONG_PTR kCmdFocus       = 0x50504305; // payload: empty
constexpr UINT_PTR  kWatchdogTimer  = 901;

struct OwnedHwndSearch {
    DWORD pid = 0;
    HWND found = nullptr;
};

BOOL CALLBACK FindChildHostProc(HWND hwnd, LPARAM lp) {
    auto* s = reinterpret_cast<OwnedHwndSearch*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == s->pid) {
        wchar_t cls[64]{};
        GetClassNameW(hwnd, cls, 64);
        if (wcscmp(cls, L"PortPeek_MobileCanvas_Host_Class") == 0) {
            s->found = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

std::wstring QuoteArg(const std::wstring& s) {
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        if (c == L'"') out += L"\\\"";
        else out.push_back(c);
    }
    out += L"\"";
    return out;
}

std::wstring SerializeCandidates(const std::vector<PortPeekCore::CanvasServiceCandidate>& list) {
    std::wostringstream oss;
    const size_t limit = std::min<size_t>(list.size(), 32);
    for (size_t i = 0; i < limit; ++i) {
        const auto& c = list[i];
        if (!PortPeekCore::IsCanvasAllowedUrl(c.url)) continue;
        auto clean = [](std::wstring v) {
            for (auto& ch : v) if (ch == L'\t' || ch == L'\n' || ch == L'\r') ch = L' ';
            return v;
        };
        oss << clean(c.displayName) << L"\t" << clean(c.secondaryText) << L"\t"
            << c.port << L"\t" << clean(c.url) << L"\n";
    }
    return oss.str();
}

std::vector<PortPeekCore::CanvasServiceCandidate> ParseCandidates(const std::wstring& raw) {
    std::vector<PortPeekCore::CanvasServiceCandidate> out;
    size_t pos = 0;
    while (pos < raw.size() && out.size() < 32) {
        size_t nl = raw.find(L'\n', pos);
        if (nl == std::wstring::npos) nl = raw.size();
        const std::wstring line = raw.substr(pos, nl - pos);
        pos = nl + 1;
        if (line.empty()) continue;

        size_t t1 = line.find(L'\t');
        size_t t2 = (t1 != std::wstring::npos) ? line.find(L'\t', t1 + 1) : std::wstring::npos;
        size_t t3 = (t2 != std::wstring::npos) ? line.find(L'\t', t2 + 1) : std::wstring::npos;
        if (t1 == std::wstring::npos || t2 == std::wstring::npos || t3 == std::wstring::npos) continue;

        PortPeekCore::CanvasServiceCandidate c;
        c.displayName = line.substr(0, t1);
        c.secondaryText = line.substr(t1 + 1, t2 - t1 - 1);
        c.port = static_cast<uint16_t>(_wtoi(line.substr(t2 + 1, t3 - t2 - 1).c_str()));
        c.url = line.substr(t3 + 1);
        c.isWebEligible = PortPeekCore::IsCanvasAllowedUrl(c.url);
        if (c.isWebEligible) out.push_back(std::move(c));
    }
    return out;
}

HANDLE g_hParentWatch = nullptr;

void HandleChildCopyData(const COPYDATASTRUCT* cds) {
    if (!cds) return;
    auto& mgr = MobileCanvasManager::Instance();
    std::wstring payload;
    if (cds->lpData && cds->cbData >= sizeof(wchar_t) && cds->cbData <= 64 * 1024) {
        const size_t chars = cds->cbData / sizeof(wchar_t);
        payload.assign(static_cast<const wchar_t*>(cds->lpData), chars);
        while (!payload.empty() && payload.back() == L'\0') payload.pop_back();
    }

    if (cds->dwData == kCmdOpenUrl) {
        if (PortPeekCore::IsCanvasAllowedUrl(payload)) {
            mgr.OpenCanvas(payload);
        }
    } else if (cds->dwData == kCmdOpenEmpty) {
        mgr.ShowEmptyState();
    } else if (cds->dwData == kCmdOpenPicker) {
        mgr.ShowServicePicker(ParseCandidates(payload));
    } else if (cds->dwData == kCmdSetTheme) {
        const int tm = _wtoi(payload.c_str());
        if (tm >= -1 && tm <= 1) mgr.SetThemeOverride(tm);
    } else if (cds->dwData == kCmdFocus) {
        if (HWND hw = mgr.GetHostHwnd()) SetForegroundWindow(hw);
    }
}

LRESULT CALLBACK WatchdogSubclassProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR, DWORD_PTR) {
    if (msg == WM_COPYDATA) {
        HandleChildCopyData(reinterpret_cast<const COPYDATASTRUCT*>(lp));
        return TRUE;
    }
    if (msg == WM_TIMER && wp == kWatchdogTimer) {
        if (g_hParentWatch && WaitForSingleObject(g_hParentWatch, 0) == WAIT_OBJECT_0) {
            MobileCanvasManager::Instance().CloseCanvas();
            PostQuitMessage(0);
        }
        return 0;
    }
    if (msg == WM_DESTROY) {
        KillTimer(hWnd, kWatchdogTimer);
        PostQuitMessage(0);
    }
    return DefSubclassProc(hWnd, msg, wp, lp);
}

} // namespace

// ----------------------------------------------------------------------------
// Child Process Entry Point (runs in separate "PortPeek.exe --canvas" process)
// ----------------------------------------------------------------------------

int RunCanvasChildProcess(HINSTANCE hInstance, LPWSTR) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    DWORD parentPid = 0;
    int themeOverride = -1;
    std::wstring initUrl;
    bool openEmpty = false;
    std::wstring pickerRaw;

    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--parent-pid") == 0 && i + 1 < argc) {
                parentPid = static_cast<DWORD>(_wtol(argv[++i]));
            } else if (wcscmp(argv[i], L"--theme") == 0 && i + 1 < argc) {
                themeOverride = _wtoi(argv[++i]);
                if (themeOverride < -1 || themeOverride > 1) themeOverride = -1;
            } else if (wcscmp(argv[i], L"--url") == 0 && i + 1 < argc) {
                initUrl = argv[++i];
            } else if (wcscmp(argv[i], L"--empty") == 0) {
                openEmpty = true;
            } else if (wcscmp(argv[i], L"--picker") == 0 && i + 1 < argc) {
                pickerRaw = argv[++i];
            }
        }
        LocalFree(argv);
    }

    // Security check: validate parent handle so child exits cleanly if parent disappears.
    if (parentPid > 0) {
        g_hParentWatch = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    }

    ThemeManager::Instance().Initialize();
    auto& mgr = MobileCanvasManager::Instance();
    mgr.Initialize(hInstance);
    mgr.SetThemeOverride(themeOverride);

    if (!initUrl.empty() && PortPeekCore::IsCanvasAllowedUrl(initUrl)) {
        mgr.OpenCanvas(initUrl);
    } else if (!pickerRaw.empty()) {
        mgr.ShowServicePicker(ParseCandidates(pickerRaw));
    } else if (openEmpty) {
        mgr.ShowEmptyState();
    } else {
        mgr.ShowEmptyState();
    }

    HWND hostHwnd = mgr.GetHostHwnd();
    if (!hostHwnd) {
        if (g_hParentWatch) { CloseHandle(g_hParentWatch); g_hParentWatch = nullptr; }
        mgr.Shutdown();
        return 1;
    }

    SetWindowSubclass(hostHwnd, WatchdogSubclassProc, 42, 0);
    if (g_hParentWatch) {
        SetTimer(hostHwnd, kWatchdogTimer, 500, nullptr);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    mgr.Shutdown();
    if (g_hParentWatch) { CloseHandle(g_hParentWatch); g_hParentWatch = nullptr; }
    return 0;
}

// ----------------------------------------------------------------------------
// Parent-Side Lightweight Proxy (zero WebView2 loaded in main tray process!)
// ----------------------------------------------------------------------------

CanvasProcessHost& CanvasProcessHost::Instance() {
    static CanvasProcessHost inst;
    return inst;
}

CanvasProcessHost::~CanvasProcessHost() {
    Close();
}

bool CanvasProcessHost::IsRunning() {
    if (!m_hChildProc) return false;
    if (WaitForSingleObject(m_hChildProc, 0) == WAIT_OBJECT_0) {
        CloseHandle(m_hChildProc);
        m_hChildProc = nullptr;
        m_childPid = 0;
        return false;
    }
    return true;
}

bool CanvasProcessHost::EnsureChildAlive() {
    return IsRunning();
}

HWND CanvasProcessHost::FindOwnedChildHwnd() const {
    if (m_childPid == 0) return nullptr;
    OwnedHwndSearch s{ m_childPid, nullptr };
    EnumWindows(FindChildHostProc, reinterpret_cast<LPARAM>(&s));
    return s.found;
}

bool CanvasProcessHost::SendCommand(ULONG_PTR cmdId, const std::wstring& payload) {
    HWND hw = FindOwnedChildHwnd();
    if (!hw) return false;
    COPYDATASTRUCT cds{};
    cds.dwData = cmdId;
    cds.cbData = static_cast<DWORD>((payload.size() + 1) * sizeof(wchar_t));
    cds.lpData = const_cast<wchar_t*>(payload.c_str());
    DWORD_PTR res = 0;
    return SendMessageTimeoutW(hw, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                               SMTO_ABORTIFHUNG, 1000, &res) != 0;
}

void CanvasProcessHost::OpenWithServices(
    const std::vector<PortPeekCore::CanvasServiceCandidate>& candidates,
    const std::wstring& explicitUrl,
    const std::wstring&,
    int themeOverride) {
    const auto eligible = PortPeekCore::FilterCanvasCandidates(candidates);

    std::wstring cmdArgs = L"--canvas --parent-pid " + std::to_wstring(GetCurrentProcessId()) +
                           L" --theme " + std::to_wstring(themeOverride);
    ULONG_PTR ipcCmd = kCmdOpenEmpty;
    std::wstring ipcPayload;

    if (!explicitUrl.empty()) {
        if (!PortPeekCore::IsCanvasAllowedUrl(explicitUrl)) return;
        cmdArgs += L" --url " + QuoteArg(explicitUrl);
        ipcCmd = kCmdOpenUrl;
        ipcPayload = explicitUrl;
    } else if (eligible.empty()) {
        cmdArgs += L" --empty";
        ipcCmd = kCmdOpenEmpty;
    } else if (eligible.size() == 1) {
        cmdArgs += L" --url " + QuoteArg(eligible[0].url);
        ipcCmd = kCmdOpenUrl;
        ipcPayload = eligible[0].url;
    } else {
        const std::wstring ser = SerializeCandidates(eligible);
        cmdArgs += L" --picker " + QuoteArg(ser);
        ipcCmd = kCmdOpenPicker;
        ipcPayload = ser;
    }

    // Single-instance Canvas: reuse existing owned child process!
    if (EnsureChildAlive()) {
        SendCommand(kCmdSetTheme, std::to_wstring(themeOverride));
        SendCommand(ipcCmd, ipcPayload);
        SendCommand(kCmdFocus, L"");
        return;
    }

    // Launch ONLY our own verified executable binary (never an arbitrary path).
    wchar_t selfExe[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, selfExe, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return;

    std::wstring fullCmd = QuoteArg(selfExe) + L" " + cmdArgs;
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(selfExe, &fullCmd[0], nullptr, nullptr, FALSE,
                       DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        m_hChildProc = pi.hProcess;
        m_childPid = pi.dwProcessId;
    }
}

void CanvasProcessHost::ToggleWithServices(
    const std::vector<PortPeekCore::CanvasServiceCandidate>& candidates,
    int themeOverride) {
    if (IsRunning()) {
        Close();
    } else {
        OpenWithServices(candidates, L"", L"", themeOverride);
    }
}

void CanvasProcessHost::NotifyThemeChanged(int themeOverride) {
    if (IsRunning()) {
        SendCommand(kCmdSetTheme, std::to_wstring(themeOverride));
    }
}

void CanvasProcessHost::Close() {
    if (!m_hChildProc) return;
    if (HWND hw = FindOwnedChildHwnd()) {
        PostMessageW(hw, WM_CLOSE, 0, 0);
    }
    // Wait cooperatively for clean WebView2 teardown (never force-kill unrelated processes!).
    WaitForSingleObject(m_hChildProc, 2500);
    CloseHandle(m_hChildProc);
    m_hChildProc = nullptr;
    m_childPid = 0;
}

} // namespace MobileCanvas
