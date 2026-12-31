#include "tray.h"
#include "resource.h"
#include "ports.h"
#include "process_util.h"
#include "theme.h"
#include "config.h"
#include "lan.h"
#include "tunnel.h"
#include "alias.h"
#include "qrcode.h"
#include "canvas.h"
#include "canvas_process.h"
#include "radar.h"
#include "platform/win32_discovery_source.h"
#include "platform/win32_process.h"
#include "free_port_win32.h"
#include "core/service_share.h"

#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <uiautomation.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

namespace {

using ConfigManager::BrowserMode;
using PortPeekCore::ActionId;
using PortPeekCore::EasingCurve;
using PortPeekCore::EscapeAction;
using PortPeekCore::FeedbackTone;
using PortPeekCore::PanelId;
using PortPeekCore::ThemePreference;
using PortPeekShell::InvocationKind;
namespace Metrics = PortPeekUi::Metrics;

const wchar_t MSG_WINDOW_CLASS[]    = L"PortPeek_Hidden_Msg_Class";
const wchar_t FLYOUT_WINDOW_CLASS[] = L"PortPeek_Native_Flyout_Class";
const wchar_t WINDOW_TITLE[]        = L"PortPeek";

const UINT_PTR TRAY_RETRY_TIMER_ID       = 101;
const UINT     TRAY_RETRY_INTERVAL_MS    = 1500;
const UINT_PTR REFRESH_FEEDBACK_TIMER_ID = 103;
const UINT_PTR ANIM_TIMER_ID             = 104;
const UINT     ANIM_FRAME_MS             = 12; // ~83 Hz only while actively animating

const int GLOBAL_HOTKEY_ID        = 9001;
const int GLOBAL_HOTKEY_CANVAS_ID = 9002;
const int SEARCH_EDIT_ID          = 2001;
const UINT WM_APP_STOP_RESULT     = WM_APP + 42;
const UINT WM_APP_DISCOVERY       = WM_APP + 43;

double NowMs() {
    static LARGE_INTEGER s_freq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(s_freq.QuadPart > 0 ? s_freq.QuadPart : 1);
}

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    std::string str(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), &str[0], size, nullptr, nullptr);
    return str;
}

int DipToPx(float dip, UINT dpi) {
    return static_cast<int>(std::lround(dip * (static_cast<float>(dpi) / 96.0f)));
}

float PxToDip(int px, UINT dpi) {
    return static_cast<float>(px) * 96.0f / static_cast<float>(dpi > 0 ? dpi : 96);
}

} // namespace

TrayManager& TrayManager::Instance() {
    static TrayManager instance;
    return instance;
}

TrayManager::~TrayManager() {
    Shutdown();
}

void TrayManager::EnableQaIsolatedMode(const std::wstring& windowClassSuffix) {
    m_qaIsolated = true;
    m_qaWindowSuffix = windowClassSuffix;
}

bool TrayManager::Initialize(HINSTANCE hInstance) {
    m_hInstance = hInstance;
    m_processPlatform = PortPeekPlatform::CreateWin32ProcessPlatform();
    m_themePref = static_cast<ThemePreference>(ConfigManager::GetThemePreference());
    m_anchorMode = static_cast<PortPeekCore::AnchorMode>(ConfigManager::GetAnchorMode());
    m_hasRememberedPos = ConfigManager::GetRememberedPosition(m_rememberedNormX, m_rememberedNormY);
    m_pins.Deserialize(ConfigManager::LoadPinnedServicesRaw());
    m_prefs = ConfigManager::LoadUserPreferences();
    m_watches.Deserialize(ConfigManager::LoadPortWatchesRaw());
    m_history.SetEnabled(m_prefs.historyEnabled);
    m_history.SetRetention(m_prefs.historyMaxEntries, m_prefs.historyMaxAgeDays);
    m_history.Deserialize(ConfigManager::LoadDevHistoryRaw(), static_cast<uint64_t>(std::time(nullptr)));
    m_animToggleAuto.Snap(ConfigManager::IsAutoStartEnabled() ? 1.0 : 0.0);
    m_animToggleHotkey.Snap(ConfigManager::IsGlobalHotkeyEnabled() ? 1.0 : 0.0);
    m_animToggleSound.Snap(ConfigManager::IsSoundEnabled() ? 1.0 : 0.0);

    // Canvas runs in an isolated on-demand "--canvas" child process (zero WebView2 in tray!).
    m_renderer.InitializeFactories();

    m_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    m_wmShowPortPeek   = RegisterWindowMessageW(L"PortPeek_ShowFlyout_Msg_7F8A");

    int iconSize = GetSystemMetrics(SM_CXSMICON);
    if (iconSize <= 0) iconSize = 16;
    m_hIcon = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, iconSize, iconSize, LR_DEFAULTCOLOR | LR_SHARED));
    if (!m_hIcon) m_hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APPICON));
    if (!m_hIcon) m_hIcon = LoadIcon(nullptr, IDI_APPLICATION);

    const std::wstring msgClass = m_qaIsolated ? (std::wstring(MSG_WINDOW_CLASS) + L"_QA_" + m_qaWindowSuffix) : std::wstring(MSG_WINDOW_CLASS);
    const std::wstring flyClass = m_qaIsolated ? (std::wstring(FLYOUT_WINDOW_CLASS) + L"_QA_" + m_qaWindowSuffix) : std::wstring(FLYOUT_WINDOW_CLASS);
    const std::wstring msgTitle = m_qaIsolated ? (std::wstring(WINDOW_TITLE) + L" QA") : std::wstring(WINDOW_TITLE);

    WNDCLASSEXW wcMsg = { sizeof(wcMsg) };
    wcMsg.lpfnWndProc   = WndProc;
    wcMsg.hInstance     = hInstance;
    wcMsg.lpszClassName = msgClass.c_str();
    wcMsg.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wcMsg.hIcon         = m_hIcon;
    RegisterClassExW(&wcMsg);

    WNDCLASSEXW wcFlyout = { sizeof(wcFlyout) };
    wcFlyout.lpfnWndProc   = FlyoutWndProc;
    wcFlyout.hInstance     = hInstance;
    wcFlyout.lpszClassName = flyClass.c_str();
    wcFlyout.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wcFlyout.hbrBackground = nullptr;
    RegisterClassExW(&wcFlyout);

    m_hWnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        msgClass.c_str(), msgTitle.c_str(), WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, 0, 0,
        nullptr, nullptr, hInstance, this);
    if (!m_hWnd) return false;

    ThemeManager::Instance().ApplyTheme(m_hWnd);

    if (!m_qaIsolated) {
        if (!AddTrayIcon()) {
            SetTimer(m_hWnd, TRAY_RETRY_TIMER_ID, TRAY_RETRY_INTERVAL_MS, nullptr);
        }
    }

    m_discovery = std::make_unique<PortPeekPlatform::TrayDiscovery>(m_hWnd, WM_APP_DISCOVERY);
    ApplyRefreshIntervalsFromPrefs();

    if (!m_qaIsolated && ConfigManager::IsGlobalHotkeyEnabled()) {
        RegisterGlobalHotkey();
    }

    ShowFlyout(0, 0, InvocationKind::KeyboardHotkey, true);
    return true;
}

void TrayManager::Shutdown() {
    if (m_history.IsDirty()) {
        ConfigManager::SaveDevHistoryRaw(m_history.Serialize());
        m_history.ClearDirty();
    }
    m_discovery.reset();
    if (m_stopWorker) m_stopWorker->cancel.store(true);
    JoinStopThread();
    m_stopWorker.reset();
    m_stopInFlight = false;
    UnregisterGlobalHotkey();
    RemoveTrayIcon();
    TunnelManager::StopActiveTunnel();
    MobileCanvas::CanvasProcessHost::Instance().Close();

    DestroyFlyoutNow();

    if (m_hWnd) {
        KillTimer(m_hWnd, TRAY_RETRY_TIMER_ID);
        KillTimer(m_hWnd, REFRESH_FEEDBACK_TIMER_ID);
        DestroyWindow(m_hWnd);
        m_hWnd = nullptr;
    }

    UnregisterClassW(MSG_WINDOW_CLASS, m_hInstance);
    UnregisterClassW((m_qaIsolated ? (std::wstring(FLYOUT_WINDOW_CLASS) + L"_QA_" + m_qaWindowSuffix) : std::wstring(FLYOUT_WINDOW_CLASS)).c_str(), m_hInstance);
}

bool TrayManager::EffectiveReducedMotion() const {
    return !m_prefs.animationsEnabled || PortPeekUi::IsSystemReducedMotionActive();
}

void TrayManager::ApplyRefreshIntervalsFromPrefs() {
    if (!m_discovery) return;
    uint32_t visMs = 5000, hidMs = 30000;
    PortPeekCore::GetRefreshIntervalsMs(m_prefs.refreshPreset, visMs, hidMs);
    m_discovery->Coordinator().SetIntervals(visMs, hidMs);
}

void TrayManager::RegisterGlobalHotkey() {
    if (!m_hWnd || m_qaIsolated) return;
    std::wstring err;
    ApplyShortcutBindings(m_prefs.flyoutShortcut, m_prefs.canvasShortcut, false, err);
}

void TrayManager::UnregisterGlobalHotkey() {
    if (!m_hWnd) return;
    if (m_hotkeyRegistered) {
        UnregisterHotKey(m_hWnd, GLOBAL_HOTKEY_ID);
        m_hotkeyRegistered = false;
    }
    if (m_canvasHotkeyRegistered) {
        UnregisterHotKey(m_hWnd, GLOBAL_HOTKEY_CANVAS_ID);
        m_canvasHotkeyRegistered = false;
    }
}

bool TrayManager::ApplyShortcutBindings(const PortPeekCore::ShortcutBinding& nextFlyout,
                                        const PortPeekCore::ShortcutBinding& nextCanvas,
                                        bool persist,
                                        std::wstring& outError) {
    outError.clear();
    if (!PortPeekCore::ValidateShortcutPair(nextFlyout, nextCanvas, outError)) {
        m_shortcutConflictMessage = outError;
        return false;
    }

    const auto prevFlyout = m_prefs.flyoutShortcut;
    const auto prevCanvas = m_prefs.canvasShortcut;

    if (!m_qaIsolated && m_hWnd && ConfigManager::IsGlobalHotkeyEnabled()) {
        UnregisterGlobalHotkey();

        bool okFlyout = true;
        bool okCanvas = true;
        if (nextFlyout.enabled) {
            okFlyout = (RegisterHotKey(m_hWnd, GLOBAL_HOTKEY_ID, nextFlyout.modifiers | MOD_NOREPEAT, nextFlyout.vk) != 0);
            m_hotkeyRegistered = okFlyout;
        }
        if (okFlyout && nextCanvas.enabled) {
            okCanvas = (RegisterHotKey(m_hWnd, GLOBAL_HOTKEY_CANVAS_ID, nextCanvas.modifiers | MOD_NOREPEAT, nextCanvas.vk) != 0);
            m_canvasHotkeyRegistered = okCanvas;
        }

        if (!okFlyout || !okCanvas) {
            const auto& bad = !okFlyout ? nextFlyout : nextCanvas;
            outError = PortPeekCore::FormatShortcutBinding(bad) + L" is already in use by another application. Previous shortcuts preserved.";
            // Roll back to previous working bindings.
            UnregisterGlobalHotkey();
            if (prevFlyout.enabled) {
                m_hotkeyRegistered = (RegisterHotKey(m_hWnd, GLOBAL_HOTKEY_ID, prevFlyout.modifiers | MOD_NOREPEAT, prevFlyout.vk) != 0);
            }
            if (prevCanvas.enabled) {
                m_canvasHotkeyRegistered = (RegisterHotKey(m_hWnd, GLOBAL_HOTKEY_CANVAS_ID, prevCanvas.modifiers | MOD_NOREPEAT, prevCanvas.vk) != 0);
            }
            m_shortcutConflictMessage = outError;
            return false;
        }
    }

    m_prefs.flyoutShortcut = nextFlyout;
    m_prefs.canvasShortcut = nextCanvas;
    m_shortcutConflictMessage.clear();
    if (persist) {
        ConfigManager::SaveUserPreferences(m_prefs);
    }
    return true;
}

bool TrayManager::AddTrayIcon() {
    if (!m_hWnd) return false;
    NOTIFYICONDATAW nid = {};
    nid.cbSize           = sizeof(NOTIFYICONDATAW);
    nid.hWnd             = m_hWnd;
    nid.uID              = TRAY_ICON_ID;
    nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon            = m_hIcon;
    wcsncpy_s(nid.szTip, L"PortPeek", _TRUNCATE);

    if (!m_iconAdded) {
        if (!Shell_NotifyIconW(NIM_ADD, &nid)) {
            m_iconAdded = false;
            return false;
        }
    }
    NOTIFYICONDATAW nidVer = {};
    nidVer.cbSize   = sizeof(NOTIFYICONDATAW);
    nidVer.hWnd     = m_hWnd;
    nidVer.uID      = TRAY_ICON_ID;
    nidVer.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nidVer);

    m_iconAdded = true;
    if (m_hWnd) KillTimer(m_hWnd, TRAY_RETRY_TIMER_ID);
    if (m_discoveryGeneration) UpdateDiscoveryTooltip();
    return true;
}

void TrayManager::RemoveTrayIcon() {
    if (!m_hWnd || !m_iconAdded) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd   = m_hWnd;
    nid.uID    = TRAY_ICON_ID;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    m_iconAdded = false;
}

void TrayManager::UpdateTooltip(const wchar_t* tip) {
    if (!m_hWnd || !m_iconAdded) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd   = m_hWnd;
    nid.uID    = TRAY_ICON_ID;
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(nid.szTip, tip ? tip : L"PortPeek", _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

bool TrayManager::EffectiveDarkMode() const {
    if (m_themePref == ThemePreference::Dark) return true;
    if (m_themePref == ThemePreference::Light) return false;
    return ThemeManager::Instance().IsSystemDarkModeActive();
}

PortPeekUi::ColorPalette TrayManager::CurrentPalette() const {
    return PortPeekUi::ResolvePaletteEx(
        m_prefs.theme,
        ThemeManager::Instance().IsSystemDarkModeActive(),
        PortPeekUi::IsSystemHighContrastActive(),
        m_prefs.accent,
        m_prefs.customAccentRgb);
}

void TrayManager::PlayKillFeedbackSound() {
    if (!ConfigManager::IsSoundEnabled()) return;
    HANDLE hThread = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
        Beep(1600, 25);
        Beep(2200, 20);
        return 0;
    }, nullptr, 0, nullptr);
    if (hThread) CloseHandle(hThread);
}

bool TrayManager::ShowToastNotification(const std::wstring& title, const std::wstring& msg,
                                        const PortPeekCore::NotificationRecord& record) {
    if (!m_hWnd || !m_iconAdded) return false;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd   = m_hWnd;
    nid.uID    = TRAY_ICON_ID;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, msg.c_str(), _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) return false;

    m_lastNotification = record;
    m_hasLastNotification = true;
    m_notificationHistory.push_back(record);
    if (m_notificationHistory.size() > 16) m_notificationHistory.erase(m_notificationHistory.begin());
    return true;
}

void TrayManager::MaybeShowNotification(const ListeningPort& p) {
    if (!p.isDevServer || !p.isOrphaned) return;
    const bool notifiableDevPort = p.port == 3000 || p.port == 5173 || p.port == 8000 ||
                                   p.port == 8080 || p.port == 4200 || p.port == 3001;
    if (!notifiableDevPort) return;

    PortPeekCore::NotificationCandidate candidate;
    candidate.process = p.processIdentity;
    candidate.process.pid = p.pid;
    if (candidate.process.name.empty()) candidate.process.name = p.processName;
    if (!p.listeners.empty()) candidate.listener = p.listeners.front();
    else { candidate.listener.protocol = L"tcp"; candidate.listener.port = p.port; }
    candidate.evidence = PortPeekCore::EvidenceKind::PossibleOrphan;
    candidate.isDevServer = true;

    auto decision = PortPeekCore::EvaluateNotificationCandidate(
        candidate, m_notificationHistory, GetTickCount64());
    if (decision.shouldNotify) ShowToastNotification(decision.title, decision.message, decision.record);
}

void TrayManager::UpdateDiscoveryTooltip() {
    size_t devCount = 0;
    std::wstring devPortsList;
    for (const auto& p : m_activeMenuPorts) {
        if (p.isDevServer) {
            if (!devPortsList.empty()) devPortsList += L", ";
            devPortsList += std::to_wstring(p.port);
            ++devCount;
            MaybeShowNotification(p);
        }
    }
    std::wstring tip = L"PortPeek";
    if (devCount > 0) tip += L": " + std::to_wstring(devCount) + L" active (" + devPortsList + L")";
    else tip += L" (0 active dev servers)";
    UpdateTooltip(tip.c_str());
}

void TrayManager::OpenNotificationReview() {
    if (!m_hasLastNotification) return;
    m_reviewNotification = m_lastNotification;
    m_notificationReviewPortIndex = static_cast<size_t>(-1);
    m_notificationReviewText = L"Checking current listener ownership\u2026";
    if (m_discovery) m_notificationGeneration = m_discovery->Coordinator().Refresh();
    if (!m_hFlyoutWnd || !IsWindowVisible(m_hFlyoutWnd)) {
        ShowFlyout(0, 0, InvocationKind::KeyboardHotkey, true);
    }
    NavigateTo(PanelId::NotificationReview);
}

void TrayManager::ResolveNotificationReview(const PortPeekCore::DiscoverySnapshot& snapshot) {
    std::vector<PortPeekCore::ListenerIdentity> currentListeners;
    const bool available = snapshot.diagnostics.tcpIpv4.succeeded && snapshot.diagnostics.tcpIpv6.succeeded;
    m_notificationReviewPortIndex = static_cast<size_t>(-1);
    if (!available) {
        m_notificationReviewText = L"Listener ownership could not be verified; refresh to try again.";
        return;
    }
    for (const auto& row : m_activeMenuPorts) {
        if (row.port != m_reviewNotification.listener.port) continue;
        for (const auto& endpoint : row.listeners) currentListeners.push_back({ endpoint, row.processIdentity });
    }
    const auto decision = PortPeekCore::EvaluateNotificationClick(
        m_reviewNotification, currentListeners, GetTickCount64());
    m_notificationReviewText = decision.explanation;
    if (decision.kind == PortPeekCore::NotificationClickKind::PresentFresh ||
        decision.kind == PortPeekCore::NotificationClickKind::ExpiredStillPresent) {
        for (size_t i = 0; i < m_activeMenuPorts.size(); ++i) {
            const auto& p = m_activeMenuPorts[i];
            if (!PortPeekCore::SameProcessIdentity(p.processIdentity, m_reviewNotification.process)) continue;
            if (p.listeners.empty() || !PortPeekCore::SameListenerEndpoint(p.listeners.front(), m_reviewNotification.listener)) continue;
            m_notificationReviewPortIndex = i;
            break;
        }
    }
}

void TrayManager::OnDiscoveryUpdate() {
    if (!m_discovery) return;
    auto update = m_discovery->Latest();
    const auto& result = update.result;
    std::optional<std::vector<DiscoveredSession>> ephe;
    std::optional<EpheDiscoveryReport> epheRep;
    std::optional<ToolchainRadar::RadarScanResult> radar;
    m_discovery->ReadTools(ephe, radar, &epheRep);
    if (ephe) m_activeEpheSessions = std::move(*ephe);
    if (epheRep) m_epheReport = std::move(*epheRep);
    if (radar) m_radarScan = std::move(*radar);
    if ((ephe && m_nav.CurrentPanel() == PanelId::EpheSessions) ||
        (radar && m_nav.CurrentPanel() == PanelId::ToolchainRadar)) {
        m_toolsLoading = false;
    }

    if (result.generation > m_discoveryGeneration) {
        m_discoveryGeneration = result.generation;
        m_discoveryError = result.failureReason;
        if (!result.failed && result.snapshot && update.rows) {
            const auto& snapshot = *result.snapshot;
            m_currentSnapshot = result.snapshot;
            m_discoveryPartial = snapshot.diagnostics.partial;
            m_activeMenuPorts = *update.rows;

            auto keep = [&](std::wstring& key) {
                const auto sel = PortPeekCore::ResolveSelection(key, snapshot);
                if (!key.empty() && sel.serviceKey.empty()) {
                    m_selectionNotice = sel.explanation;
                    ShowFeedback(FeedbackTone::Warning, L"Selected service is no longer running");
                }
                key = sel.serviceKey;
            };
            keep(m_selectedServiceKey);
            keep(m_contextServiceKey);
            keep(m_detailsServiceKey);
            keep(m_verifyKey);
            keep(m_browserPickerKey);
            keep(m_phoneServiceKey);

            if (m_nav.CurrentPanel() == PanelId::BrowserPicker && m_browserPickerKey.empty()) {
                NavigateBack();
            }
            m_phoneTargetLanUrl.clear();
            m_phoneTargetName.clear();
            for (const auto& row : m_activeMenuPorts) {
                if (row.serviceKey == m_phoneServiceKey) {
                    m_phoneTargetName = !row.customAlias.empty() ? row.customAlias : (!row.projectName.empty() ? row.projectName : row.processName);
                    const std::wstring bindAddr = !row.listeners.empty() ? row.listeners.front().address : L"";
                    m_lanEvaluation = LanUtil::EvaluateEndpointLanShare(
                        bindAddr, row.port, row.protocol == L"https", row.framework, m_phonePreferredAddress);
                    m_phoneTargetLanUrl = m_lanEvaluation.url;
                }
            }
            // Validate any active managed tunnel against the fresh snapshot so stopped
            // or replaced local services cannot silently inherit a public tunnel.
            {
                const auto ts = TunnelManager::GetStatus();
                if (ts.isRunning && ts.port > 0) {
                    bool stillPresent = false;
                    uint32_t curPid = 0;
                    uint64_t curCreated = 0;
                    for (const auto& row : m_activeMenuPorts) {
                        if (row.port == ts.port && (ts.serviceKey.empty() || row.serviceKey == ts.serviceKey)) {
                            stillPresent = true;
                            curPid = row.processIdentity.pid ? row.processIdentity.pid : row.pid;
                            curCreated = row.processIdentity.creationTime;
                            break;
                        }
                    }
                    TunnelManager::ValidateSharedEndpoint(stillPresent, curPid, curCreated);
                }
            }
            if (m_nav.CurrentPanel() == PanelId::NotificationReview && result.generation >= m_notificationGeneration) {
                ResolveNotificationReview(snapshot);
            }
            UpdateDiscoveryTooltip();
            // Batch 6.5: Coalesced, privacy-safe Development History & passive Port Watch evaluation
            // (zero independent polling loops; never triggers destructive actions).
            {
                std::vector<PortPeekCore::WatchSnapshotEntry> wEntries;
                wEntries.reserve(m_activeMenuPorts.size());
                const uint64_t nowUnix = static_cast<uint64_t>(std::time(nullptr));
                bool histChanged = false;
                for (const auto& row : m_activeMenuPorts) {
                    const bool isUdp = (!row.listeners.empty() && PortPeekCore::EqualsIgnoreCase(row.listeners.front().protocol, L"udp"));
                    const std::wstring disp = !row.customAlias.empty() ? row.customAlias : (!row.projectName.empty() ? row.projectName : row.processName);
                    wEntries.push_back({ row.port, isUdp, row.processIdentity.pid ? row.processIdentity.pid : row.pid, row.processIdentity.creationTime, disp });
                    if (m_prefs.historyEnabled && row.isDevServer && !isUdp) {
                        const std::wstring rt = row.framework.empty() ? row.processName : (row.framework + L" \u00B7 " + row.processName);
                        if (m_history.RecordObservation(row.serviceKey, disp, row.port, rt, nowUnix)) {
                            histChanged = true;
                        }
                    }
                }
                if (histChanged && m_history.IsDirty()) {
                    ConfigManager::SaveDevHistoryRaw(m_history.Serialize());
                    m_history.ClearDirty();
                }

                // Always evaluate watches even when quiet/disabled so baselines stay coherent
                // and stale alerts do not fire when quiet mode ends. One-time watches do NOT
                // expire while delivery is suppressed.
                const bool suppressDelivery = (!m_prefs.watchNotifications || m_prefs.quietMode);
                const auto notes = m_watches.Evaluate(
                    wEntries, m_discoveryPartial, GetTickCount64(),
                    static_cast<uint64_t>(m_prefs.notificationCooldownSec) * 1000ULL,
                    suppressDelivery);
                if (!notes.empty()) {
                    bool anyExpired = false;
                    for (const auto& n : notes) {
                        if (n.expiredAfterFire) anyExpired = true;
                    }
                    if (anyExpired) {
                        ConfigManager::SavePortWatchesRaw(m_watches.Serialize());
                    }

                    PortPeekCore::NotificationRecord rec;
                    rec.evidence = PortPeekCore::EvidenceKind::ConfirmedConflict;
                    rec.listener.port = notes.front().port;
                    rec.listener.protocol = notes.front().isUdp ? L"udp" : L"tcp";
                    rec.createdMs = GetTickCount64();

                    if (notes.size() == 1) {
                        ShowToastNotification(notes.front().title, notes.front().body, rec);
                        ShowFeedback(FeedbackTone::Neutral, notes.front().title, 4000.0);
                    } else {
                        std::wstring portsList;
                        for (size_t i = 0; i < notes.size() && i < 5; ++i) {
                            if (!portsList.empty()) portsList += L", ";
                            portsList += L":" + std::to_wstring(notes[i].port);
                        }
                        if (notes.size() > 5) portsList += L"\u2026";
                        const std::wstring groupTitle = std::to_wstring(notes.size()) + L" port watch events";
                        const std::wstring groupBody = L"Activity observed on " + portsList + L". Click to review.";
                        ShowToastNotification(groupTitle, groupBody, rec);
                        ShowFeedback(FeedbackTone::Neutral, groupTitle + L" (" + portsList + L")", 4500.0);
                    }
                }
            }
        } else if (m_nav.CurrentPanel() == PanelId::NotificationReview) {
            m_notificationReviewPortIndex = static_cast<size_t>(-1);
            m_notificationReviewText = m_discoveryError;
        }
        if (m_refreshGeneration && result.generation >= m_refreshGeneration) {
            m_refreshGeneration = 0;
            m_justRefreshed = !result.failed && !m_discoveryPartial;
            if (m_justRefreshed) {
                ShowFeedback(FeedbackTone::Success, L"Services refreshed", 1600.0);
                SetTimer(m_hWnd, REFRESH_FEEDBACK_TIMER_ID, 1200, nullptr);
            } else if (!m_discoveryError.empty()) {
                ShowFeedback(FeedbackTone::Error, L"Refresh failed");
            }
        }
    } else if (!ephe && !radar) {
        return;
    }

    if (m_hFlyoutWnd) {
        UpdateFlyoutLayout(true);
        RequestPaint();
    }
}

void TrayManager::RefreshPortsAndState(bool verify, const std::wstring& serviceKey) {
    if (!m_discovery) return;
    m_verifyKey = serviceKey;
    m_selectionNotice.clear();
    m_justRefreshed = false;
    m_refreshGeneration = m_discovery->Coordinator().Refresh(serviceKey, verify);
    ShowFeedback(FeedbackTone::Neutral, verify ? L"Verifying endpoint\u2026" : L"Refreshing services\u2026", 1500.0);
    if (m_hFlyoutWnd) {
        UpdateFlyoutLayout(true);
        RequestPaint();
    }
}

std::wstring TrayManager::FirstWebUrl() const {
    if (!m_discoveryError.empty()) return {};
    for (const auto& row : m_activeMenuPorts) {
        if (!row.webUrl.empty()) return row.webUrl;
    }
    return {};
}

std::wstring TrayManager::ActiveSelectedWebUrl() const {
    if (!m_discoveryError.empty()) return {};
    if (!m_selectedServiceKey.empty()) {
        for (const auto& row : m_activeMenuPorts) {
            if (row.serviceKey == m_selectedServiceKey && !row.webUrl.empty()) return row.webUrl;
        }
    }
    return FirstWebUrl();
}

// ----------------------------------------------------------------------------
// Phase 2 Safe Stop Execution (preserved intact)
// ----------------------------------------------------------------------------

void TrayManager::BeginStopPreview(bool bulk, size_t portIndex) {
    if (m_stopInFlight) return;
    if (!m_processPlatform) m_processPlatform = PortPeekPlatform::CreateWin32ProcessPlatform();

    std::vector<PortPeekCore::StopTarget> requested;
    auto capturePort = [&](const ListeningPort& p) {
        PortPeekCore::StopTarget target;
        target.process = p.processIdentity;
        target.process.pid = p.pid;
        if (target.process.name.empty()) target.process.name = p.processName;
        for (const auto& binding : m_activeMenuPorts) {
            if (PortPeekCore::SameProcessIdentity(binding.processIdentity, p.processIdentity)) {
                target.listeners.insert(target.listeners.end(), binding.listeners.begin(), binding.listeners.end());
                target.otherListenerPids.insert(target.otherListenerPids.end(), binding.otherListenerPids.begin(), binding.otherListenerPids.end());
            }
        }
        target.snapshotGeneration = p.snapshotGeneration;
        target.projectName = p.projectName;
        target.projectFolder = p.projectFolder;
        std::sort(target.otherListenerPids.begin(), target.otherListenerPids.end());
        target.otherListenerPids.erase(std::unique(target.otherListenerPids.begin(), target.otherListenerPids.end()), target.otherListenerPids.end());
        requested.push_back(std::move(target));
    };

    if (bulk) {
        std::set<DWORD> captured;
        for (const auto& p : m_activeMenuPorts) {
            if (p.isDevServer && captured.insert(p.pid).second) capturePort(p);
        }
    } else if (portIndex < m_activeMenuPorts.size()) {
        capturePort(m_activeMenuPorts[portIndex]);
    }

    const PortPeekCore::Pid selfPid = m_processPlatform ? m_processPlatform->SelfPid() : static_cast<PortPeekCore::Pid>(GetCurrentProcessId());
    m_pendingStopPlan = PortPeekCore::BuildStopPlan(requested, selfPid);
    m_pendingStopMode = PortPeekCore::StopMode::Graceful;
    m_stopResultText.clear();
    m_stopResultAllSucceeded = false;
    NavigateTo(PanelId::StopPreview);
}

void TrayManager::BeginStopExecution(PortPeekCore::StopMode mode) {
    if (m_stopInFlight) return;
    m_pendingStopMode = mode;
    m_stopInFlight = true;
    m_stopResultAllSucceeded = false;
    m_stopResultText.clear();
    m_nav.ReplaceCurrent(PanelId::StopProgress);
    UpdateFlyoutLayout(true);
    RequestPaint();
    StartStopWorker();
}

void TrayManager::JoinStopThread() {
    if (m_stopThread) {
        WaitForSingleObject(m_stopThread, 5000);
        CloseHandle(m_stopThread);
        m_stopThread = nullptr;
    }
}

DWORD WINAPI TrayManager::StopWorkerProc(LPVOID param) {
    std::unique_ptr<std::shared_ptr<StopWorkerState>> holder(
        static_cast<std::shared_ptr<StopWorkerState>*>(param));
    if (!holder || !*holder) return 0;
    std::shared_ptr<StopWorkerState> state = *holder;
    auto platform = PortPeekPlatform::CreateWin32ProcessPlatform();
    PortPeekCore::StopBatchResult result = PortPeekCore::ExecuteStopBatch(
        *platform, state->targets, state->mode, platform->SelfPid(), &state->cancel, 1500, 1500);
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = std::move(result);
        state->hasResult = true;
    }
    if (state->notifyHwnd) PostMessageW(state->notifyHwnd, WM_APP_STOP_RESULT, 0, 0);
    return 0;
}

void TrayManager::StartStopWorker() {
    JoinStopThread();
    auto state = std::make_shared<StopWorkerState>();
    state->targets = m_pendingStopPlan.targets;
    state->mode = m_pendingStopMode;
    state->notifyHwnd = m_hWnd;
    m_stopWorker = state;
    auto* param = new std::shared_ptr<StopWorkerState>(state);
    m_stopThread = CreateThread(nullptr, 0, StopWorkerProc, param, 0, nullptr);
    if (!m_stopThread) {
        delete param;
        PortPeekCore::StopBatchResult result;
        result.outcome = PortPeekCore::StopBatchOutcome::Failed;
        for (const auto& target : state->targets) {
            PortPeekCore::StopTargetResult entry;
            entry.process = target.process;
            entry.mode = state->mode;
            entry.status = PortPeekCore::StopStatus::Failed;
            entry.detail = L"Could not start the safe stop worker thread; no action was taken.";
            result.results.push_back(std::move(entry));
        }
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->result = std::move(result);
            state->hasResult = true;
        }
        if (m_hWnd) PostMessageW(m_hWnd, WM_APP_STOP_RESULT, 0, 0);
    }
}

void TrayManager::OnStopWorkerComplete() {
    JoinStopThread();
    PortPeekCore::StopBatchResult result;
    bool hasResult = false;
    if (m_stopWorker) {
        {
            std::lock_guard<std::mutex> lock(m_stopWorker->mutex);
            if (m_stopWorker->hasResult) {
                result = std::move(m_stopWorker->result);
                m_stopWorker->hasResult = false;
                hasResult = true;
            }
        }
        m_stopWorker.reset();
    }
    if (!hasResult) return;

    m_stopInFlight = false;
    m_lastStopResult = result;
    m_stopResultAllSucceeded = result.AllSucceeded();
    m_stopResultText = PortPeekCore::FormatStopBatchResult(result);
    if (m_discovery) m_discovery->Coordinator().Refresh();

    m_nav.ReplaceCurrent(PanelId::StopResult);
    if (m_hFlyoutWnd) {
        UpdateFlyoutLayout(true);
        RequestPaint();
    }
    if (m_stopResultAllSucceeded) {
        PlayKillFeedbackSound();
        ShowFeedback(FeedbackTone::Success, L"Process stopped and port released");
    } else {
        ShowFeedback(FeedbackTone::Warning, L"Review stop outcome");
    }
}

// ----------------------------------------------------------------------------
// Flyout Window, DWM, Direct2D, Search Edit & Animations
// ----------------------------------------------------------------------------

void TrayManager::ApplyFlyoutDwmAndTheme() {
    if (!m_hFlyoutWnd) return;
    const auto pal = CurrentPalette();
    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(m_hFlyoutWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    BOOL bDark = pal.isDark ? TRUE : FALSE;
    DwmSetWindowAttribute(m_hFlyoutWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &bDark, sizeof(bDark));
    COLORREF borderCol = pal.border.ToColorRef();
    DwmSetWindowAttribute(m_hFlyoutWnd, DWMWA_BORDER_COLOR, &borderCol, sizeof(borderCol));
    SyncSearchEditColors();
}

void TrayManager::ApplyWindowOpacity(BYTE alpha) {
    if (!m_hFlyoutWnd) return;
    SetLayeredWindowAttributes(m_hFlyoutWnd, 0, alpha, LWA_ALPHA);
}

void TrayManager::RequestPaint() {
    if (m_hFlyoutWnd && IsWindow(m_hFlyoutWnd)) {
        InvalidateRect(m_hFlyoutWnd, nullptr, FALSE);
    }
}

void TrayManager::EnsureAnimationTimer() {
    if (!m_hFlyoutWnd || m_animTimerActive) return;
    if (SetTimer(m_hFlyoutWnd, ANIM_TIMER_ID, ANIM_FRAME_MS, nullptr)) {
        m_animTimerActive = true;
    }
}

void TrayManager::StopAnimationTimerIfIdle() {
    const double now = NowMs();
    const bool busy = m_animOpacity.active || m_animSlideY.active ||
                      m_animPanelX.active || m_animPanelAlpha.active ||
                      m_animToggleAuto.active || m_animToggleHotkey.active ||
                      m_animToggleSound.active || m_feedback.IsActive(now);
    if (!busy && m_animTimerActive && m_hFlyoutWnd) {
        KillTimer(m_hFlyoutWnd, ANIM_TIMER_ID);
        m_animTimerActive = false;
    }
}

void TrayManager::StepAnimations() {
    const double now = NowMs();
    const bool reduced = EffectiveReducedMotion();
    bool changed = false;

    const double prevOp = m_animOpacity.current;
    const double prevSlide = m_animSlideY.current;
    m_animOpacity.Step(now);
    m_animSlideY.Step(now);
    m_animPanelX.Step(now);
    m_animPanelAlpha.Step(now);
    m_animToggleAuto.Step(now);
    m_animToggleHotkey.Step(now);
    m_animToggleSound.Step(now);

    if (std::fabs(m_animOpacity.current - prevOp) > 0.001 || m_isClosing) {
        ApplyWindowOpacity(static_cast<BYTE>(std::max(0.0, std::min(255.0, m_animOpacity.current * 255.0))));
    }
    if (std::fabs(m_animSlideY.current - prevSlide) > 0.01 && m_hFlyoutWnd) {
        const int dy = DipToPx(static_cast<float>(m_animSlideY.current), m_currentDpi);
        SetWindowPos(m_hFlyoutWnd, HWND_TOPMOST,
                     m_lastPlacement.windowRect.left,
                     m_lastPlacement.windowRect.top + dy,
                     0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    }

    if (m_feedback.visible && !m_feedback.IsActive(now)) {
        m_feedback.Clear();
        changed = true;
    }

    if (m_isClosing && !m_animOpacity.active) {
        DestroyFlyoutNow();
        return;
    }

    // Update animated fields inside scene without rebuilding layout unnecessarily.
    m_scene.hasFeedback = m_feedback.visible;
    m_scene.feedbackTone = m_feedback.tone;
    m_scene.feedbackText = m_feedback.message;
    m_scene.feedbackOpacity = static_cast<float>(m_feedback.Opacity(now, reduced));
    if (m_nav.CurrentPanel() == PanelId::Preferences) {
        for (auto& n : m_scene.nodes) {
            if (n.command == PortPeekUi::SceneCommand::ToggleAutoStart) n.togglePos = static_cast<float>(m_animToggleAuto.current);
            else if (n.command == PortPeekUi::SceneCommand::ToggleHotkey) n.togglePos = static_cast<float>(m_animToggleHotkey.current);
            else if (n.command == PortPeekUi::SceneCommand::ToggleSound) n.togglePos = static_cast<float>(m_animToggleSound.current);
        }
    }

    (void)changed;
    RequestPaint();
    StopAnimationTimerIfIdle();
}

void TrayManager::ShowFeedback(FeedbackTone tone, const std::wstring& msg, double durationMs) {
    m_feedback.Show(tone, msg, NowMs(), durationMs);
    m_scene.hasFeedback = true;
    m_scene.feedbackTone = tone;
    m_scene.feedbackText = msg;
    m_scene.feedbackOpacity = 1.0f;
    EnsureAnimationTimer();
    RequestPaint();
}

void TrayManager::SyncSearchEditColors() {
    if (m_hSearchBgBrush) { DeleteObject(m_hSearchBgBrush); m_hSearchBgBrush = nullptr; }
    m_hSearchBgBrush = CreateSolidBrush(CurrentPalette().surface.ToColorRef());
    if (m_hSearchEdit) InvalidateRect(m_hSearchEdit, nullptr, TRUE);
}

std::wstring& TrayManager::ActiveSearchQuery() {
    if (m_nav.CurrentPanel() == PanelId::BackgroundServices) return m_backgroundSearchQuery;
    return m_searchQuery;
}

const std::wstring& TrayManager::ActiveSearchQuery() const {
    if (m_nav.CurrentPanel() == PanelId::BackgroundServices) return m_backgroundSearchQuery;
    return m_searchQuery;
}

void TrayManager::FetchServiceDescriptionsFor(const std::wstring& serviceKey) {
    if (!m_currentSnapshot || serviceKey.empty()) return;
    const auto* obs = m_currentSnapshot->FindService(serviceKey);
    if (!obs || obs->process.windowsServices.empty()) return;
    for (const auto& svc : obs->process.windowsServices) {
        if (svc.serviceName.empty()) continue;
        if (m_serviceDescriptions.find(svc.serviceName) != m_serviceDescriptions.end()) continue;
        // Bounded cache: prevent unbounded growth.
        if (m_serviceDescriptions.size() > 128) m_serviceDescriptions.clear();
        m_serviceDescriptions[svc.serviceName] = PortPeekPlatform::QueryWindowsServiceDescription(svc.serviceName);
    }
}

void TrayManager::SaveCurrentRememberedPosition() {
    if (!m_hFlyoutWnd) return;
    RECT wr{};
    if (!GetWindowRect(m_hFlyoutWnd, &wr)) return;
    HMONITOR hMon = MonitorFromRect(&wr, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (!GetMonitorInfoW(hMon, &mi)) return;
    const double waW = static_cast<double>(std::max<long>(1, mi.rcWork.right - mi.rcWork.left));
    const double waH = static_cast<double>(std::max<long>(1, mi.rcWork.bottom - mi.rcWork.top));
    m_rememberedNormX = std::max(0.0, std::min(1.0, static_cast<double>(wr.left - mi.rcWork.left) / waW));
    m_rememberedNormY = std::max(0.0, std::min(1.0, static_cast<double>(wr.top - mi.rcWork.top) / waH));
    m_hasRememberedPos = true;
    ConfigManager::SetRememberedPosition(m_rememberedNormX, m_rememberedNormY);
}

void TrayManager::SyncSearchEditControl() {
    if (!m_hFlyoutWnd) return;
    const bool show = m_scene.hasSearchBar;
    if (!show) {
        if (m_hSearchEdit) ShowWindow(m_hSearchEdit, SW_HIDE);
        return;
    }
    if (!m_hSearchEdit) {
        m_hSearchEdit = CreateWindowExW(
            0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT,
            0, 0, 100, 20,
            m_hFlyoutWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(SEARCH_EDIT_ID)),
            m_hInstance, nullptr);
        if (m_hSearchEdit) {
            SetWindowSubclass(m_hSearchEdit, SearchEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
            m_lastSearchPlaceholder = m_scene.searchPlaceholder;
            SendMessageW(m_hSearchEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(m_lastSearchPlaceholder.c_str()));
            if (m_hSearchFont) DeleteObject(m_hSearchFont);
            m_hSearchFont = m_renderer.CreateMatchingGdiFont(PortPeekUi::TextRole::Body, m_currentDpi);
            SendMessageW(m_hSearchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_hSearchFont), TRUE);
            SyncSearchEditColors();
        }
    }
    if (!m_hSearchEdit) return;

    if (m_lastSearchPlaceholder != m_scene.searchPlaceholder) {
        m_lastSearchPlaceholder = m_scene.searchPlaceholder;
        SendMessageW(m_hSearchEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(m_lastSearchPlaceholder.c_str()));
    }

    const float srRight = m_scene.searchEmpty ? (m_scene.searchRect.right - 66.0f) : (m_scene.searchRect.right - 12.0f);
    const float srLeft = m_scene.searchRect.left + 34.0f;
    const float editH = 20.0f;
    const float editTop = (m_scene.searchRect.top + m_scene.searchRect.bottom - editH) * 0.5f + 1.0f;
    SetWindowPos(m_hSearchEdit, nullptr,
                 DipToPx(srLeft, m_currentDpi), DipToPx(editTop, m_currentDpi),
                 std::max(40, DipToPx(srRight - srLeft, m_currentDpi)),
                 std::max(16, DipToPx(editH, m_currentDpi)),
                 SWP_NOZORDER | SWP_SHOWWINDOW);
    // Keep text synchronized when switching panels or clearing programmatically.
    const std::wstring& activeQ = ActiveSearchQuery();
    wchar_t buf[512]{};
    GetWindowTextW(m_hSearchEdit, buf, 512);
    if (activeQ != buf) {
        m_updatingSearchText = true;
        SetWindowTextW(m_hSearchEdit, activeQ.c_str());
        SendMessageW(m_hSearchEdit, EM_SETSEL, activeQ.size(), activeQ.size());
        m_updatingSearchText = false;
    }
}

void TrayManager::UpdateFlyoutLayout(bool keepAnchor) {
    const auto prevHover = m_scene.hoveredIndex;
    const auto prevHoverMore = m_scene.hoveredMoreButton;
    const auto prevScroll = m_scene.scrollYDip;

    PortPeekUi::FlyoutViewState st;
    st.panel = m_nav.CurrentPanel();
    st.searchQuery = m_searchQuery;
    st.searchFocused = (m_hSearchEdit && GetFocus() == m_hSearchEdit);
    st.selectedServiceKey = m_selectedServiceKey;
    st.contextServiceKey = m_contextServiceKey;
    st.detailsServiceKey = m_detailsServiceKey;
    st.discoveryGeneration = m_discoveryGeneration;
    st.isRefreshing = (m_refreshGeneration != 0);
    st.discoveryPartial = m_discoveryPartial;
    st.discoveryError = m_discoveryError;
    st.selectionNotice = m_selectionNotice;
    st.ports = m_activeMenuPorts;
    st.snapshot = m_currentSnapshot.get();
    st.epheSessions = m_activeEpheSessions;
    st.epheReport = m_epheReport;
    st.radarScan = m_radarScan;
    if (m_discoveryGeneration) {
        st.aliases = AliasManager::GetAliasEntries();
        st.aliasDiagnostics = AliasManager::GetAliasDiagnostics();
    }
    st.userAliasConfigPath = AliasManager::GetUserConfigPath();
    st.aliasEditorIsEdit = m_aliasEditorIsEdit;
    st.aliasEditorPortText = m_aliasEditorPortText;
    st.aliasEditorNameText = m_aliasEditorNameText;
    st.aliasEditorScopeWorkspace = m_aliasEditorScopeWorkspace;
    st.aliasEditorWorkspaceFolder = m_aliasEditorWorkspaceFolder;
    st.aliasEditorError = m_aliasEditorError;
    st.toolsLoading = m_toolsLoading;
    st.pins = m_pins;
    st.backgroundExpanded = m_backgroundExpanded;
    st.hasBackgroundCategoryFilter = m_hasBackgroundCategoryFilter;
    st.activeBackgroundCategory = m_activeBackgroundCategory;
    st.expandedGroupKeys = m_expandedGroupKeys;
    st.serviceDescriptions = m_serviceDescriptions;
    st.backgroundSearchQuery = m_backgroundSearchQuery;
    st.anchorMode = m_anchorMode;
    st.phoneTargetPort = m_phoneTargetPort;
    st.phoneTargetName = m_phoneTargetName;
    st.phoneTargetLanUrl = m_phoneTargetLanUrl;
    st.phonePreferredAddress = m_phonePreferredAddress;
    st.lanEvaluation = m_lanEvaluation;
    if (st.panel == PanelId::TestOnPhone && !m_phoneTargetLanUrl.empty()) {
        st.qrMatrix = QrCode::Generate(WideToUtf8(m_phoneTargetLanUrl));
        m_currentQr = st.qrMatrix;
    }
    st.browserPickerPort = m_browserPickerTargetPort;
    if (st.panel == PanelId::BrowserPicker || st.panel == PanelId::BrowserSettings) {
        st.installedBrowsers = ConfigManager::GetInstalledBrowsers();
    }
    st.browserMode = ConfigManager::GetBrowserMode();
    st.customBrowserPath = ConfigManager::GetCustomBrowserPath();
    st.customBrowserName = ConfigManager::GetCustomBrowserName();
    st.autoStartEnabled = ConfigManager::IsAutoStartEnabled();
    st.hotkeyEnabled = ConfigManager::IsGlobalHotkeyEnabled();
    st.soundEnabled = ConfigManager::IsSoundEnabled();
    st.themePref = m_themePref;
    st.prefs = m_prefs;
    st.freePortResult = m_freePortResult;
    st.watches = m_watches.Rules();
    st.historyEntries = m_history.Entries();
    if (st.panel == PanelId::EditorPicker) {
        st.installedEditors = PortPeekPlatform::DiscoverInstalledEditors();
    }
    st.editorTargetFolder = m_editorTargetFolder;
    st.shortcutConflictMessage = m_shortcutConflictMessage;
    st.importPreviewError = m_importPreviewError;
    st.importPreviewSummary = m_importPreviewSummary;
    st.toggleAutoStartPos = static_cast<float>(m_animToggleAuto.current);
    st.toggleHotkeyPos = static_cast<float>(m_animToggleHotkey.current);
    st.toggleSoundPos = static_cast<float>(m_animToggleSound.current);
    if (st.panel == PanelId::PublicTunnel) st.tunnelStatus = TunnelManager::GetStatus();
    st.pendingStopPlan = m_pendingStopPlan;
    st.pendingStopMode = m_pendingStopMode;
    st.stopCancelRequested = m_stopWorker && m_stopWorker->cancel.load();
    st.stopResultText = m_stopResultText;
    st.stopResultAllSucceeded = m_stopResultAllSucceeded;
    st.lastStopResult = m_lastStopResult;
    st.notificationReviewText = m_notificationReviewText;
    st.notificationReviewPortIndex = m_notificationReviewPortIndex;
    st.hasFeedback = m_feedback.visible;
    st.feedbackTone = m_feedback.tone;
    st.feedbackText = m_feedback.message;
    st.feedbackOpacity = static_cast<float>(m_feedback.Opacity(NowMs(), EffectiveReducedMotion()));
    st.scrollYDip = prevScroll;
    st.focusedIndex = m_nav.Current().focusIndex;
    st.showFocusRing = m_showFocusRing;

    const auto probePlacement = m_placement.Compute(
        Metrics::FlyoutWidth, 500.0f, m_currentDpi, false,
        m_anchorMode, m_hasRememberedPos, m_rememberedNormX, m_rememberedNormY);
    st.maxHeightDip = PxToDip(probePlacement.maxAllowedHeightPx, m_currentDpi);

    const bool prevHasTip = m_scene.hasTooltip;
    const std::wstring prevTipText = m_scene.tooltipText;
    const auto prevTipRect = m_scene.tooltipAnchorRect;

    m_scene = PortPeekUi::BuildFlyoutScene(st, &m_renderer);
    m_lastPlacement = m_placement.Compute(
        m_scene.widthDip, m_scene.heightDip, m_currentDpi, false,
        m_anchorMode, m_hasRememberedPos, m_rememberedNormX, m_rememberedNormY);
    // Pointer indicator disabled to avoid resembling a resize handle.
    m_scene.pointerSide = PortPeekCore::PointerSide::None;
    m_scene.pointerOffsetDip = 0.0f;
    m_scene.hoveredIndex = (prevHover >= 0 && prevHover < static_cast<int>(m_scene.nodes.size())) ? prevHover : -1;
    m_scene.hoveredMoreButton = prevHoverMore;
    if (prevHasTip && (m_scene.hoveredIndex >= 0 || m_scene.hoveredHeaderBtn >= 0)) {
        m_scene.hasTooltip = true;
        m_scene.tooltipText = prevTipText;
        m_scene.tooltipAnchorRect = prevTipRect;
    }

    if (m_hFlyoutWnd) {
        const int dy = m_animSlideY.active ? DipToPx(static_cast<float>(m_animSlideY.current), m_currentDpi) : 0;
        const int wPx = m_lastPlacement.windowRect.Width();
        const int hPx = m_lastPlacement.windowRect.Height();
        m_renderer.Resize(static_cast<UINT>(wPx), static_cast<UINT>(hPx), m_currentDpi);
        SetWindowPos(m_hFlyoutWnd, HWND_TOPMOST,
                     m_lastPlacement.windowRect.left,
                     m_lastPlacement.windowRect.top + dy,
                     wPx, hPx,
                     SWP_NOACTIVATE | (keepAnchor ? 0 : SWP_SHOWWINDOW));
        SyncSearchEditControl();
        if (m_uiaRoot) m_uiaRoot->NotifyStructureChanged();
    }
}

void TrayManager::ShowFlyout(int x, int y, InvocationKind kind, bool forceShow) {
    const ULONGLONG nowTick = GetTickCount64();
    if (!forceShow) {
        if (m_hFlyoutWnd && IsWindowVisible(m_hFlyoutWnd) && !m_isClosing) {
            if (nowTick - m_lastOpenTime < 180) return;
            BeginCloseFlyout();
            return;
        }
        if (nowTick - m_lastDismissTime < 160) return;
    } else if (m_hFlyoutWnd && IsWindowVisible(m_hFlyoutWnd) && !m_isClosing) {
        SetForegroundWindow(m_hFlyoutWnd);
        SetFocus(m_hSearchEdit && IsWindowVisible(m_hSearchEdit) ? m_hSearchEdit : m_hFlyoutWnd);
        return;
    }

    if (m_isClosing) DestroyFlyoutNow();

    m_lastOpenTime = nowTick;
    m_isClosing = false;
    m_showFocusRing = (kind == InvocationKind::KeyboardHotkey);

    POINT clickPt{ x, y };
    m_placement.CaptureAnchor(m_hWnd, TRAY_ICON_ID, clickPt, kind);
    m_currentDpi = m_placement.GetAnchorDpi();

    m_nav.ResetToMain();
    m_searchQuery.clear();
    m_scene.scrollYDip = 0.0f;
    m_scene.hoveredIndex = -1;
    m_scene.hoveredHeaderBtn = -1;
    m_scene.hoveredFooterSide = -1;
    m_scene.hasTooltip = false;
    m_scene.tooltipText.clear();
    m_lastTooltipText.clear();
    if (m_discovery) m_discovery->Coordinator().SetVisible(true);

    UpdateFlyoutLayout(false);

    const bool reduced = EffectiveReducedMotion();
    const double tNow = NowMs();
    m_openSlideStartDip = static_cast<double>(m_lastPlacement.slideOffsetY);
    m_animOpacity.Snap(reduced ? 1.0 : 0.0);
    m_animSlideY.Snap(reduced ? 0.0 : m_openSlideStartDip);
    m_animPanelX.Snap(0.0);
    m_animPanelAlpha.Snap(1.0);

    const int startY = m_lastPlacement.windowRect.top + DipToPx(static_cast<float>(m_animSlideY.current), m_currentDpi);
    m_hFlyoutWnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        (m_qaIsolated ? (std::wstring(FLYOUT_WINDOW_CLASS) + L"_QA_" + m_qaWindowSuffix) : std::wstring(FLYOUT_WINDOW_CLASS)).c_str(),
        L"PortPeek",
        WS_POPUP | WS_CLIPCHILDREN,
        m_lastPlacement.windowRect.left, startY,
        m_lastPlacement.windowRect.Width(), m_lastPlacement.windowRect.Height(),
        nullptr, nullptr, m_hInstance, nullptr);
    if (!m_hFlyoutWnd) {
        DestroyFlyoutNow();
        return;
    }

    m_uiaRoot = new PortPeekUi::FlyoutUiaRootProvider(
        m_hFlyoutWnd,
        [this]() -> const PortPeekUi::SceneModel& { return m_scene; },
        [this](int idx) {
            if (idx >= 0 && static_cast<size_t>(idx) < m_scene.nodes.size()) {
                DispatchSceneCommand(m_scene.nodes[idx]);
            }
        },
        [this](int idx) {
            m_nav.CurrentMutable().focusIndex = idx;
            m_scene.focusedIndex = idx;
            m_showFocusRing = true;
            RequestPaint();
        });

    m_renderer.AttachHwnd(m_hFlyoutWnd, m_currentDpi);
    ApplyFlyoutDwmAndTheme();
    ApplyWindowOpacity(static_cast<BYTE>(reduced ? 255 : 0));

    // Theme-aware tooltips are rendered directly inside the Direct2D scene
    // (never native white Win32 tooltips overlapping footer actions).

    SyncSearchEditControl();

    ShowWindow(m_hFlyoutWnd, SW_SHOW);
    SetForegroundWindow(m_hFlyoutWnd);
    SetActiveWindow(m_hFlyoutWnd);
    SetFocus(m_hSearchEdit && IsWindowVisible(m_hSearchEdit) ? m_hSearchEdit : m_hFlyoutWnd);
    RequestPaint();

    if (!reduced) {
        m_animOpacity.AnimateTo(1.0, tNow, 155.0, EasingCurve::EaseOutCubic, false);
        m_animSlideY.AnimateTo(0.0, tNow, 165.0, EasingCurve::EaseOutCubic, false);
        EnsureAnimationTimer();
    }
}

void TrayManager::BeginCloseFlyout() {
    if (!m_hFlyoutWnd || m_isClosing) return;
    if (EffectiveReducedMotion()) {
        DestroyFlyoutNow();
        return;
    }
    m_isClosing = true;
    m_lastDismissTime = GetTickCount64();
    if (m_discovery) m_discovery->Coordinator().SetVisible(false);
    m_animOpacity.AnimateTo(0.0, NowMs(), 95.0, EasingCurve::EaseInCubic, false);
    // Always re-arm the animation timer on the current flyout HWND so a close
    // transition can never stall even after rapid reopen/refresh sequences.
    m_animTimerActive = false;
    EnsureAnimationTimer();
    if (!m_animTimerActive) {
        DestroyFlyoutNow();
    }
}

void TrayManager::DestroyFlyoutNow() {
    m_isClosing = false;
    m_lastDismissTime = GetTickCount64();
    if (m_discovery) m_discovery->Coordinator().SetVisible(false);
    m_refreshGeneration = 0;
    m_verifyKey.clear();
    m_browserPickerKey.clear();
    m_phoneServiceKey.clear();
    m_selectionNotice.clear();

    if (m_hFlyoutWnd && m_animTimerActive) {
        KillTimer(m_hFlyoutWnd, ANIM_TIMER_ID);
        m_animTimerActive = false;
    }
    if (m_hSearchEdit) {
        RemoveWindowSubclass(m_hSearchEdit, SearchEditSubclassProc, 1);
        DestroyWindow(m_hSearchEdit);
        m_hSearchEdit = nullptr;
    }
    if (m_hSearchFont) { DeleteObject(m_hSearchFont); m_hSearchFont = nullptr; }
    if (m_hSearchBgBrush) { DeleteObject(m_hSearchBgBrush); m_hSearchBgBrush = nullptr; }
    m_draggingHeader = false;
    m_renderer.DetachHwnd();
    if (m_uiaRoot) {
        UiaReturnRawElementProvider(m_hFlyoutWnd, 0, 0, nullptr);
        m_uiaRoot->InvalidateChildren();
        m_uiaRoot->Release();
        m_uiaRoot = nullptr;
    }
    if (m_hFlyoutWnd) {
        DestroyWindow(m_hFlyoutWnd);
        m_hFlyoutWnd = nullptr;
    }
    m_scene.hoveredIndex = -1;
    m_scene.hoveredHeaderBtn = -1;
    m_scene.hoveredFooterSide = -1;
    m_pressedNodeIndex = -1;
    m_isMouseTracking = false;
}

// ----------------------------------------------------------------------------
// Navigation, Focus & Actions
// ----------------------------------------------------------------------------

void TrayManager::NavigateTo(PanelId nextPanel, const std::wstring& serviceKey) {
    PortPeekCore::NavSnapshot leaving;
    leaving.panel = m_nav.CurrentPanel();
    leaving.searchQuery = m_searchQuery;
    leaving.selectedServiceKey = m_selectedServiceKey;
    leaving.scrollY = static_cast<int>(m_scene.scrollYDip);
    leaving.focusIndex = m_scene.focusedIndex;

    if (!serviceKey.empty()) {
        if (nextPanel == PanelId::ContextualActions) m_contextServiceKey = serviceKey;
        else if (nextPanel == PanelId::ServiceDetails) {
            m_detailsServiceKey = serviceKey;
            FetchServiceDescriptionsFor(serviceKey);
        }
        m_selectedServiceKey = serviceKey;
    }

    m_nav.Push(nextPanel, leaving);
    m_scene.scrollYDip = 0.0f;
    m_scene.hasTooltip = false;
    m_scene.tooltipText.clear();
    m_lastTooltipText.clear();
    m_nav.CurrentMutable().focusIndex = -1;

    if (!EffectiveReducedMotion()) {
        const double tNow = NowMs();
        m_animPanelX.Snap(14.0);
        m_animPanelX.AnimateTo(0.0, tNow, 145.0, EasingCurve::EaseOutCubic, false);
        m_animPanelAlpha.Snap(0.25);
        m_animPanelAlpha.AnimateTo(1.0, tNow, 145.0, EasingCurve::EaseOutCubic, false);
        EnsureAnimationTimer();
    }

    UpdateFlyoutLayout(true);
    if (m_hFlyoutWnd && !m_scene.hasSearchBar) SetFocus(m_hFlyoutWnd);
    RequestPaint();
}

void TrayManager::NavigateBack() {
    PortPeekCore::NavSnapshot restored;
    if (!m_nav.Pop(restored)) {
        BeginCloseFlyout();
        return;
    }
    m_searchQuery = restored.searchQuery;
    m_selectedServiceKey = restored.selectedServiceKey;
    m_scene.scrollYDip = static_cast<float>(restored.scrollY);
    m_scene.hasTooltip = false;
    m_scene.tooltipText.clear();
    m_lastTooltipText.clear();
    m_nav.CurrentMutable().focusIndex = restored.focusIndex;

    if (!EffectiveReducedMotion()) {
        const double tNow = NowMs();
        m_animPanelX.Snap(-12.0);
        m_animPanelX.AnimateTo(0.0, tNow, 140.0, EasingCurve::EaseOutCubic, false);
        m_animPanelAlpha.Snap(0.35);
        m_animPanelAlpha.AnimateTo(1.0, tNow, 140.0, EasingCurve::EaseOutCubic, false);
        EnsureAnimationTimer();
    }

    UpdateFlyoutLayout(true);
    RequestPaint();
}

void TrayManager::HandleEscape() {
    const std::wstring& activeQ = ActiveSearchQuery();
    const auto act = m_nav.ResolveEscape(!activeQ.empty());
    switch (act) {
    case EscapeAction::ClosePopup:
    case EscapeAction::NavigateBack:
        if (m_nav.CurrentPanel() == PanelId::StopProgress) return; // Don't drop active stop progress
        if (m_nav.CurrentPanel() == PanelId::BackgroundServices && !m_backgroundSearchQuery.empty()) {
            m_backgroundSearchQuery.clear();
            m_scene.scrollYDip = 0.0f;
            UpdateFlyoutLayout(true);
            RequestPaint();
            return;
        }
        if (m_nav.CurrentPanel() == PanelId::BackgroundServices && m_hasBackgroundCategoryFilter) {
            m_hasBackgroundCategoryFilter = false;
            m_scene.scrollYDip = 0.0f;
            UpdateFlyoutLayout(true);
            RequestPaint();
            return;
        }
        NavigateBack();
        break;
    case EscapeAction::ClearSearch:
        ActiveSearchQuery().clear();
        m_scene.scrollYDip = 0.0f;
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case EscapeAction::DismissFlyout:
    default:
        BeginCloseFlyout();
        break;
    }
}

void TrayManager::MoveKeyboardFocus(int delta, bool jumpEnd, bool jumpHome) {
    std::vector<int> focusables;
    for (size_t i = 0; i < m_scene.nodes.size(); ++i) {
        if (m_scene.nodes[i].focusable && m_scene.nodes[i].enabled) {
            focusables.push_back(static_cast<int>(i));
        }
    }
    if (focusables.empty()) return;

    m_showFocusRing = true;
    int curPos = -1;
    for (size_t i = 0; i < focusables.size(); ++i) {
        if (focusables[i] == m_scene.focusedIndex) { curPos = static_cast<int>(i); break; }
    }

    int nextPos = 0;
    if (jumpHome) nextPos = 0;
    else if (jumpEnd) nextPos = static_cast<int>(focusables.size()) - 1;
    else if (curPos < 0) nextPos = (delta >= 0) ? 0 : (static_cast<int>(focusables.size()) - 1);
    else nextPos = (curPos + delta + static_cast<int>(focusables.size())) % static_cast<int>(focusables.size());

    const int nodeIdx = focusables[nextPos];
    m_nav.CurrentMutable().focusIndex = nodeIdx;
    m_scene.focusedIndex = nodeIdx;
    if (!m_scene.nodes[nodeIdx].serviceKey.empty()) {
        SelectServiceByKey(m_scene.nodes[nodeIdx].serviceKey);
    }
    EnsureFocusedVisible();
    if (m_uiaRoot) m_uiaRoot->NotifyFocusChanged(nodeIdx);
    RequestPaint();
}

void TrayManager::EnsureFocusedVisible() {
    const int idx = m_scene.focusedIndex;
    if (idx < 0 || static_cast<size_t>(idx) >= m_scene.nodes.size()) return;
    const auto& r = m_scene.nodes[idx].rect;
    const float visTop = m_scene.scrollTopDip + m_scene.scrollYDip;
    const float visBot = m_scene.scrollBottomDip + m_scene.scrollYDip;
    if (r.top < visTop) m_scene.scrollYDip = std::max(0.0f, r.top - m_scene.scrollTopDip);
    else if (r.bottom > visBot) m_scene.scrollYDip = std::min(m_scene.maxScrollYDip, r.bottom - m_scene.scrollBottomDip);
}

void TrayManager::SelectServiceByKey(const std::wstring& key) {
    if (m_selectedServiceKey == key) return;
    m_selectedServiceKey = key;
    // Update selected flags and dynamic footer inline without losing scroll or focus.
    for (auto& n : m_scene.nodes) {
        if (n.kind == PortPeekUi::NodeKind::ServiceRow) {
            n.isSelected = (!key.empty() && n.serviceKey == key);
        }
    }
    if (m_nav.CurrentPanel() == PanelId::Main && m_searchQuery.empty()) {
        for (const auto& p : m_activeMenuPorts) {
            if (p.serviceKey == key) {
                const bool hasWeb = !p.webUrl.empty() && m_discoveryError.empty();
                m_scene.footer.leftLabel = hasWeb ? L"Open" : L"Details";
                m_scene.footer.leftShortcut = hasWeb ? L"Enter" : L"Ctrl I";
                m_scene.footer.leftCommand = hasWeb ? PortPeekUi::SceneCommand::OpenService : PortPeekUi::SceneCommand::OpenServiceDetails;
                m_scene.footer.leftEnabled = true;
                m_scene.footer.rightLabel = L"Actions";
                m_scene.footer.rightShortcut = L"Ctrl K";
                m_scene.footer.rightCommand = PortPeekUi::SceneCommand::OpenServiceContextMenu;
                m_scene.footer.rightEnabled = true;
                break;
            }
        }
    }
}

void TrayManager::UpdateHoverTooltip(int nodeIdx, int headerBtnIdx) {
    std::wstring tip;
    PortPeekUi::SceneRect anchorRect;
    if (headerBtnIdx >= 0 && static_cast<size_t>(headerBtnIdx) < m_scene.header.buttons.size()) {
        tip = m_scene.header.buttons[headerBtnIdx].tooltip;
        anchorRect = m_scene.header.buttons[headerBtnIdx].rect;
    } else if (nodeIdx >= 0 && static_cast<size_t>(nodeIdx) < m_scene.nodes.size()) {
        tip = m_scene.nodes[nodeIdx].tooltip;
        anchorRect = m_scene.nodes[nodeIdx].rect;
        // Convert content-space rect to viewport-space DIPs.
        anchorRect.top -= m_scene.scrollYDip;
        anchorRect.bottom -= m_scene.scrollYDip;
    }
    m_lastTooltipText = tip;
    m_scene.hasTooltip = !tip.empty();
    m_scene.tooltipText = tip;
    m_scene.tooltipAnchorRect = anchorRect;
}

void TrayManager::ExecuteFooterSide(int side) {
    const auto cmd = (side == 0) ? m_scene.footer.leftCommand : m_scene.footer.rightCommand;
    const bool en = (side == 0) ? m_scene.footer.leftEnabled : m_scene.footer.rightEnabled;
    if (!en || cmd == PortPeekUi::SceneCommand::None) return;
    PortPeekUi::SceneNode fake;
    fake.command = cmd;
    fake.serviceKey = m_selectedServiceKey;
    for (size_t i = 0; i < m_activeMenuPorts.size(); ++i) {
        if (m_activeMenuPorts[i].serviceKey == m_selectedServiceKey) { fake.portIndex = i; break; }
    }
    DispatchSceneCommand(fake);
}

void TrayManager::DispatchActionId(ActionId id, size_t portIndex, const std::wstring& serviceKey) {
    if (portIndex >= m_activeMenuPorts.size()) {
        for (size_t i = 0; i < m_activeMenuPorts.size(); ++i) {
            if (m_activeMenuPorts[i].serviceKey == serviceKey) { portIndex = i; break; }
        }
    }
    const bool hasPort = portIndex < m_activeMenuPorts.size();
    const ListeningPort* p = hasPort ? &m_activeMenuPorts[portIndex] : nullptr;
    const PortPeekCore::ObservedService* obs = (p && m_currentSnapshot) ? m_currentSnapshot->FindService(p->serviceKey) : nullptr;

    switch (id) {
    case ActionId::OpenInBrowser:
        if (p && !p->webUrl.empty() && m_discoveryError.empty()) {
            const auto mode = ConfigManager::GetBrowserMode();
            if (mode == BrowserMode::AlwaysAsk) {
                m_browserPickerTargetPort = p->port;
                m_browserPickerKey = p->serviceKey;
                NavigateTo(PanelId::BrowserPicker);
                return;
            }
            if (!OpenUrlInBrowser(p->webUrl, mode == BrowserMode::CustomBrowser ? ConfigManager::GetCustomBrowserPath() : L"")) {
                ShowFeedback(FeedbackTone::Error, L"Could not launch browser");
                return;
            }
            BeginCloseFlyout();
        }
        break;
    case ActionId::OpenWithBrowser:
        if (p && !p->webUrl.empty()) {
            m_browserPickerTargetPort = p->port;
            m_browserPickerKey = p->serviceKey;
            NavigateTo(PanelId::BrowserPicker);
        }
        break;
    case ActionId::OpenApiDocs:
        if (p && !p->swaggerUrl.empty()) {
            const auto mode = ConfigManager::GetBrowserMode();
            if (mode == BrowserMode::AlwaysAsk) {
                m_browserPickerTargetPort = p->port;
                m_browserPickerKey = p->serviceKey;
                NavigateTo(PanelId::BrowserPicker);
                return;
            }
            if (!OpenUrlInBrowser(p->swaggerUrl, mode == BrowserMode::CustomBrowser ? ConfigManager::GetCustomBrowserPath() : L"")) {
                ShowFeedback(FeedbackTone::Error, L"Could not launch browser");
                return;
            }
            BeginCloseFlyout();
        }
        break;
    case ActionId::OpenMobileCanvas: {
        std::vector<PortPeekCore::CanvasServiceCandidate> candidates;
        if (m_discoveryError.empty()) {
            for (const auto& row : m_activeMenuPorts) {
                if (row.webUrl.empty()) continue;
                if (row.category == PortPeekCore::ServiceCategory::Database ||
                    row.category == PortPeekCore::ServiceCategory::CacheOrMessageBroker ||
                    row.category == PortPeekCore::ServiceCategory::WindowsSystemService) continue;
                const auto* rowObs = m_currentSnapshot ? m_currentSnapshot->FindService(row.serviceKey) : nullptr;
                if (rowObs && !PortPeekCore::IsServiceEligibleForCanvas(*rowObs)) continue;
                PortPeekCore::CanvasServiceCandidate c;
                c.serviceKey = row.serviceKey;
                c.displayName = !row.customAlias.empty() ? row.customAlias : (!row.projectName.empty() ? row.projectName : (!row.framework.empty() ? row.framework : row.processName));
                c.url = row.webUrl;
                c.secondaryText = row.framework.empty() ? row.processName : (row.framework + L" \u00B7 " + row.processName);
                c.port = row.port;
                c.isDevServer = row.isDevServer;
                c.isWebEligible = true;
                c.isVerifiedHttp = rowObs && (rowObs->protocol.status == PortPeekCore::ProtocolVerification::HttpConfirmed ||
                                              rowObs->protocol.status == PortPeekCore::ProtocolVerification::HttpsConfirmed);
                candidates.push_back(std::move(c));
            }
        }
        const int themeMode = (m_themePref == ThemePreference::FollowWindows) ? -1 : (m_themePref == ThemePreference::Dark ? 1 : 0);
        auto& ch = MobileCanvas::CanvasProcessHost::Instance();
        if (p) {
            if (p->webUrl.empty() || (m_currentSnapshot && !m_currentSnapshot->FindService(p->serviceKey))) {
                ShowFeedback(FeedbackTone::Warning, L"Selected service is unavailable for preview");
                return;
            }
            const auto* targetObs = m_currentSnapshot ? m_currentSnapshot->FindService(p->serviceKey) : nullptr;
            if (targetObs && !PortPeekCore::IsServiceEligibleForCanvas(*targetObs)) {
                ShowFeedback(FeedbackTone::Warning, L"Only HTTP/HTTPS web services can open in Mobile Canvas");
                return;
            }
            const std::wstring title = !p->customAlias.empty() ? p->customAlias : (!p->projectName.empty() ? p->projectName : p->processName);
            ch.OpenWithServices(candidates, p->webUrl, title, themeMode);
        } else {
            ch.OpenWithServices(candidates, L"", L"", themeMode);
        }
        BeginCloseFlyout();
        break;
    }
    case ActionId::CopyUrl:
        if (p && !p->webUrl.empty()) {
            const bool ok = CopyTextToClipboard(m_hWnd, p->webUrl);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error,
                         ok ? L"Copied URL" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CopyPort:
        if (p) {
            const bool ok = CopyTextToClipboard(m_hWnd, std::to_wstring(p->port));
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied port" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CopyPid:
        if (p) {
            const bool ok = CopyTextToClipboard(m_hWnd, std::to_wstring(p->pid));
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied PID" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CopyExecutablePath:
        if (p && !p->processIdentity.imagePath.empty()) {
            const bool ok = CopyTextToClipboard(m_hWnd, p->processIdentity.imagePath);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied executable path" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CopyLanUrl:
        if (p && !p->lanUrl.empty()) {
            const bool ok = CopyTextToClipboard(m_hWnd, p->lanUrl);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied LAN URL" : L"Clipboard unavailable");
        }
        break;
    case ActionId::ServiceDetails:
        if (p) NavigateTo(PanelId::ServiceDetails, p->serviceKey);
        break;
    case ActionId::VerifyHttp:
    case ActionId::CheckApiDocs:
        if (p) RefreshPortsAndState(true, p->serviceKey);
        break;
    case ActionId::RevealExecutable:
        if (p && !p->processIdentity.imagePath.empty()) {
            ToolchainRadar::RevealInExplorer(p->processIdentity.imagePath);
            BeginCloseFlyout();
        }
        break;
    case ActionId::OpenWorkspace:
        if (p && !p->projectFolder.empty()) {
            ShellExecuteW(nullptr, L"open", p->projectFolder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            BeginCloseFlyout();
        }
        break;
    case ActionId::CopyServiceDetails:
        if (p) {
            PortPeekCore::QuickShareDetailsInput in;
            in.displayName = !p->customAlias.empty() ? p->customAlias : (!p->projectName.empty() ? p->projectName : p->processName);
            in.localUrl = p->webUrl;
            in.framework = p->framework;
            in.runtime = p->processName;
            in.transport = (!p->listeners.empty() && PortPeekCore::EqualsIgnoreCase(p->listeners.front().protocol, L"udp")) ? L"UDP" : L"TCP";
            in.port = p->port;
            in.isWebEligible = !p->webUrl.empty();
            in.verificationStatus = p->verificationLabel;
            const std::wstring txt = PortPeekCore::FormatQuickShareDetails(in);
            const bool ok = !txt.empty() && CopyTextToClipboard(m_hWnd, txt);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied service details" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CopyWorkspacePath:
        if (p && !p->projectFolder.empty()) {
            const bool ok = CopyTextToClipboard(m_hWnd, p->projectFolder);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied workspace path" : L"Clipboard unavailable");
        }
        break;
    case ActionId::CheckFreePort:
        if (p) {
            PortPeekPlatform::Win32LocalPortBindChecker checker;
            const std::wstring disp = !p->customAlias.empty() ? p->customAlias : (!p->projectName.empty() ? p->projectName : p->processName);
            m_freePortResult = PortPeekCore::QueryFreePort(p->port, L"127.0.0.1", checker, disp, 3, 32);
            NavigateTo(PanelId::FreePortFinder);
        }
        break;
    case ActionId::WatchPort:
        if (p) {
            const bool isUdp = (!p->listeners.empty() && PortPeekCore::EqualsIgnoreCase(p->listeners.front().protocol, L"udp"));
            OpenCreateWatchDialog(p->port, isUdp);
        }
        break;
    case ActionId::HideApp:
        if (p && !p->processName.empty()) {
            std::wstring err;
            PortPeekCore::ExclusionRule rule;
            rule.kind = PortPeekCore::ExclusionKind::Application;
            rule.appName = p->processName;
            if (PortPeekCore::AddExclusionRule(m_prefs.exclusions, rule, err)) {
                ConfigManager::SaveUserPreferences(m_prefs);
                ShowFeedback(FeedbackTone::Success, L"Hidden " + PortPeekCore::NormalizeExclusionAppName(p->processName) + L" (presentation only)");
                NavigateTo(PanelId::Main);
            } else {
                ShowFeedback(FeedbackTone::Warning, err);
            }
        }
        break;
    case ActionId::HidePort:
        if (p && p->port > 0) {
            std::wstring err;
            PortPeekCore::ExclusionRule rule;
            rule.kind = PortPeekCore::ExclusionKind::Port;
            rule.port = p->port;
            if (PortPeekCore::AddExclusionRule(m_prefs.exclusions, rule, err)) {
                ConfigManager::SaveUserPreferences(m_prefs);
                ShowFeedback(FeedbackTone::Success, L"Hidden :" + std::to_wstring(p->port) + L" (presentation only)");
                NavigateTo(PanelId::Main);
            } else {
                ShowFeedback(FeedbackTone::Warning, err);
            }
        }
        break;
    case ActionId::OpenWithEditor:
        if (p && !p->projectFolder.empty()) {
            m_editorTargetFolder = p->projectFolder;
            NavigateTo(PanelId::EditorPicker);
        }
        break;
    case ActionId::OpenInVsCode:
        if (p && !p->projectFolder.empty()) {
            const auto editors = PortPeekPlatform::DiscoverInstalledEditors();
            std::wstring exe;
            if (!m_prefs.preferredEditorId.empty()) {
                for (const auto& ed : editors) {
                    if (ed.id == m_prefs.preferredEditorId) { exe = ed.exePath; break; }
                }
            }
            if (exe.empty() && !editors.empty()) exe = editors.front().exePath;
            std::wstring err;
            if (!exe.empty() && PortPeekPlatform::LaunchEditorWithWorkspace(exe, p->projectFolder, &err)) {
                BeginCloseFlyout();
            } else {
                ShowFeedback(FeedbackTone::Warning, err.empty() ? L"No supported editor found" : err);
            }
        }
        break;
    case ActionId::OpenInTerminal:
        if (p && !p->projectFolder.empty()) {
            std::wstring err;
            if (PortPeekPlatform::LaunchTerminalAtWorkspace(p->projectFolder, &err)) {
                BeginCloseFlyout();
            } else {
                ShowFeedback(FeedbackTone::Warning, err.empty() ? L"Could not open terminal" : err);
            }
        }
        break;
    case ActionId::TogglePin:
        if (p) {
            const bool nowPinned = m_pins.TogglePin(PortPeekUi::MakePinInput(*p, obs));
            ConfigManager::SavePinnedServicesRaw(m_pins.Serialize());
            ShowFeedback(FeedbackTone::Success, nowPinned ? L"Pinned service" : L"Unpinned service");
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    case ActionId::AssignAlias:
        if (p) {
            OpenAliasEditorDialog(p->port, p->customAlias, !p->customAlias.empty(),
                                  !p->projectFolder.empty(), p->projectFolder);
        }
        break;
    case ActionId::ViewAliases:
        NavigateTo(PanelId::PortAliases);
        break;
    case ActionId::TestOnPhone:
        if (p && !p->webUrl.empty()) {
            m_phoneTargetPort = p->port;
            m_phoneTargetName = !p->customAlias.empty() ? p->customAlias : (!p->projectName.empty() ? p->projectName : p->processName);
            m_phoneServiceKey = p->serviceKey;
            const std::wstring bindAddr = !p->listeners.empty() ? p->listeners.front().address : L"";
            m_lanEvaluation = LanUtil::EvaluateEndpointLanShare(
                bindAddr, p->port, p->protocol == L"https", p->framework, m_phonePreferredAddress);
            m_phoneTargetLanUrl = m_lanEvaluation.url;
            NavigateTo(PanelId::TestOnPhone);
        }
        break;
    case ActionId::PublicTunnel:
        NavigateTo(PanelId::PublicTunnel);
        break;
    case ActionId::ReviewStop:
        if (hasPort) BeginStopPreview(false, portIndex);
        break;
    default:
        break;
    }
}

void TrayManager::DispatchSceneCommand(const PortPeekUi::SceneNode& node, float clickXDip) {
    using PortPeekUi::SceneCommand;
    switch (node.command) {
    case SceneCommand::Back: NavigateBack(); break;
    case SceneCommand::Close: BeginCloseFlyout(); break;
    case SceneCommand::Refresh: RefreshPortsAndState(false); break;
    case SceneCommand::OpenSettings: NavigateTo(PanelId::Preferences); break;
    case SceneCommand::ClearSearch:
        ActiveSearchQuery().clear();
        m_scene.scrollYDip = 0.0f;
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::OpenService:
        DispatchActionId(ActionId::OpenInBrowser, node.portIndex, node.serviceKey);
        break;
    case SceneCommand::OpenServiceContextMenu:
        if (!node.serviceKey.empty()) NavigateTo(PanelId::ContextualActions, node.serviceKey);
        else if (!m_selectedServiceKey.empty()) NavigateTo(PanelId::ContextualActions, m_selectedServiceKey);
        break;
    case SceneCommand::OpenServiceDetails:
        if (!node.serviceKey.empty()) NavigateTo(PanelId::ServiceDetails, node.serviceKey);
        else if (!m_selectedServiceKey.empty()) NavigateTo(PanelId::ServiceDetails, m_selectedServiceKey);
        break;
    case SceneCommand::VerifyService:
        if (node.portIndex < m_activeMenuPorts.size()) {
            RefreshPortsAndState(true, m_activeMenuPorts[node.portIndex].serviceKey);
        }
        break;
    case SceneCommand::ExecuteActionId:
        DispatchActionId(node.actionId, node.portIndex, node.serviceKey);
        break;
    case SceneCommand::ToggleBackgroundExpand:
        m_backgroundExpanded = !m_backgroundExpanded;
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleGroupExpand:
        if (!node.extraData.empty()) {
            if (m_expandedGroupKeys.count(node.extraData) > 0) m_expandedGroupKeys.erase(node.extraData);
            else m_expandedGroupKeys.insert(node.extraData);
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    case SceneCommand::NavBackground:
        m_hasBackgroundCategoryFilter = false;
        NavigateTo(PanelId::BackgroundServices);
        break;
    case SceneCommand::NavBackgroundCategory: {
        const int ci = node.extraData.empty() ? 0 : _wtoi(node.extraData.c_str());
        if (ci >= 0 && ci < 9) {
            m_activeBackgroundCategory = static_cast<PortPeekCore::BackgroundCategory>(ci);
            m_hasBackgroundCategoryFilter = true;
        }
        if (m_nav.CurrentPanel() == PanelId::BackgroundServices) {
            m_scene.scrollYDip = 0.0f;
            UpdateFlyoutLayout(true);
            RequestPaint();
        } else {
            NavigateTo(PanelId::BackgroundServices);
        }
        break;
    }
    case SceneCommand::CopyMetaValue:
        if (!node.extraData.empty()) {
            const bool ok = CopyTextToClipboard(m_hWnd, node.extraData);
            ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error,
                         ok ? L"Copied to clipboard" : L"Clipboard unavailable");
        }
        break;
    case SceneCommand::NavSysIde: NavigateTo(PanelId::SysIdeTools); break;
    case SceneCommand::NavSysWin: NavigateTo(PanelId::SysWinServices); break;
    case SceneCommand::NavSysInternal: NavigateTo(PanelId::SysInternal); break;
    case SceneCommand::NavDeveloperTools: NavigateTo(PanelId::DeveloperTools); break;
    case SceneCommand::NavStopProcess: NavigateTo(PanelId::StopProcess); break;
    case SceneCommand::NavPreferences: NavigateTo(PanelId::Preferences); break;
    case SceneCommand::NavBrowserSettings: NavigateTo(PanelId::BrowserSettings); break;
    case SceneCommand::NavTestOnPhone: {
        std::vector<size_t> lanIdx;
        for (size_t i = 0; i < m_activeMenuPorts.size(); ++i) {
            if (!m_activeMenuPorts[i].lanUrl.empty()) lanIdx.push_back(i);
        }
        if (lanIdx.size() == 1) {
            m_phoneTargetPort = m_activeMenuPorts[lanIdx[0]].port;
            m_phoneTargetLanUrl = m_activeMenuPorts[lanIdx[0]].lanUrl;
            m_phoneServiceKey = m_activeMenuPorts[lanIdx[0]].serviceKey;
            NavigateTo(PanelId::TestOnPhone);
        } else {
            NavigateTo(PanelId::SelectPhonePort);
        }
        break;
    }
    case SceneCommand::SelectPhonePort:
        if (node.portIndex < m_activeMenuPorts.size()) {
            const auto& row = m_activeMenuPorts[node.portIndex];
            m_phoneTargetPort = row.port;
            m_phoneTargetName = !row.customAlias.empty() ? row.customAlias : (!row.projectName.empty() ? row.projectName : row.processName);
            m_phoneServiceKey = row.serviceKey;
            const std::wstring bindAddr = !row.listeners.empty() ? row.listeners.front().address : L"";
            m_lanEvaluation = LanUtil::EvaluateEndpointLanShare(
                bindAddr, row.port, row.protocol == L"https", row.framework, m_phonePreferredAddress);
            m_phoneTargetLanUrl = m_lanEvaluation.url;
            NavigateTo(PanelId::TestOnPhone);
        }
        break;
    case SceneCommand::SelectLanInterface:
        m_phonePreferredAddress = node.extraData;
        for (const auto& row : m_activeMenuPorts) {
            if (row.serviceKey == m_phoneServiceKey) {
                const std::wstring bindAddr = !row.listeners.empty() ? row.listeners.front().address : L"";
                m_lanEvaluation = LanUtil::EvaluateEndpointLanShare(
                    bindAddr, row.port, row.protocol == L"https", row.framework, m_phonePreferredAddress);
                m_phoneTargetLanUrl = m_lanEvaluation.url;
                break;
            }
        }
        ShowFeedback(FeedbackTone::Success, L"Updated LAN interface");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::CopyLanUrl: {
        const std::wstring url = !node.extraData.empty() ? node.extraData : m_phoneTargetLanUrl;
        const bool ok = !url.empty() && CopyTextToClipboard(m_hWnd, url);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied LAN URL" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::CopyLanBindCommand: {
        const bool ok = !node.extraData.empty() && CopyTextToClipboard(m_hWnd, node.extraData);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied example command" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::NavPublicTunnel: NavigateTo(PanelId::PublicTunnel); break;
    case SceneCommand::NavPortAliases: NavigateTo(PanelId::PortAliases); break;
    case SceneCommand::NavEpheSessions:
        m_toolsLoading = true;
        if (m_discovery) m_discovery->ScanEphe();
        NavigateTo(PanelId::EpheSessions);
        break;
    case SceneCommand::NavToolchainRadar:
        m_toolsLoading = true;
        if (m_discovery) m_discovery->ScanRadar();
        NavigateTo(PanelId::ToolchainRadar);
        break;
    case SceneCommand::OpenMobileCanvas:
        // From Developer Tools menu, pass empty key so 0->empty, 1->direct, N->service picker.
        DispatchActionId(ActionId::OpenMobileCanvas, node.portIndex,
                         node.serviceKey.empty() ? L"" : node.serviceKey);
        break;
    case SceneCommand::OpenWithBrowser: {
        bool launched = false;
        for (const auto& row : m_activeMenuPorts) {
            if (row.serviceKey == m_browserPickerKey && !row.webUrl.empty() && m_discoveryError.empty()) {
                launched = OpenUrlInBrowser(row.webUrl, node.extraData);
                break;
            }
        }
        if (!launched) {
            ShowFeedback(FeedbackTone::Error, L"Could not launch selected browser");
            return;
        }
        BeginCloseFlyout();
        break;
    }
    case SceneCommand::SetBrowserModeDefault:
        ConfigManager::SetBrowserMode(BrowserMode::SystemDefault);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::SetBrowserModeAlwaysAsk:
        ConfigManager::SetBrowserMode(BrowserMode::AlwaysAsk);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::SetBrowserModeCustom:
        ConfigManager::SetBrowserMode(BrowserMode::CustomBrowser);
        ConfigManager::SetCustomBrowserPath(node.extraData);
        ConfigManager::SetCustomBrowserName(node.targetFolder);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleAutoStart: {
        const bool next = !ConfigManager::IsAutoStartEnabled();
        const bool ok = ConfigManager::SetAutoStartEnabled(next);
        m_animToggleAuto.AnimateTo(next ? 1.0 : 0.0, NowMs(), 135.0, EasingCurve::EaseOutCubic,
                                   EffectiveReducedMotion());
        EnsureAnimationTimer();
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error,
                     ok ? (next ? L"Start with Windows enabled" : L"Start with Windows disabled") : L"Failed to update startup setting");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ToggleHotkey: {
        const bool next = !ConfigManager::IsGlobalHotkeyEnabled();
        const bool ok = ConfigManager::SetGlobalHotkeyEnabled(next);
        if (next) RegisterGlobalHotkey(); else UnregisterGlobalHotkey();
        m_animToggleHotkey.AnimateTo(next ? 1.0 : 0.0, NowMs(), 135.0, EasingCurve::EaseOutCubic,
                                     EffectiveReducedMotion());
        EnsureAnimationTimer();
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error,
                     ok ? (next ? L"Global hotkey enabled" : L"Global hotkey disabled") : L"Failed to save hotkey setting");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ToggleSound: {
        const bool next = !ConfigManager::IsSoundEnabled();
        ConfigManager::SetSoundEnabled(next);
        m_prefs.soundEnabled = next;
        ConfigManager::SaveUserPreferences(m_prefs);
        m_animToggleSound.AnimateTo(next ? 1.0 : 0.0, NowMs(), 135.0, EasingCurve::EaseOutCubic,
                                    EffectiveReducedMotion());
        EnsureAnimationTimer();
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::SetThemeSystem:
    case SceneCommand::SetThemeDark:
    case SceneCommand::SetThemeLight:
    case SceneCommand::SetThemeOled: {
        ThemePreference nextPref = ThemePreference::FollowWindows;
        PortPeekCore::ThemeModeEx nextEx = PortPeekCore::ThemeModeEx::FollowWindows;
        if (node.command == SceneCommand::SetThemeDark) { nextPref = ThemePreference::Dark; nextEx = PortPeekCore::ThemeModeEx::Dark; }
        else if (node.command == SceneCommand::SetThemeLight) { nextPref = ThemePreference::Light; nextEx = PortPeekCore::ThemeModeEx::Light; }
        else if (node.command == SceneCommand::SetThemeOled) { nextPref = ThemePreference::Dark; nextEx = PortPeekCore::ThemeModeEx::OledBlack; }
        m_themePref = nextPref;
        m_prefs.theme = nextEx;
        ConfigManager::SaveUserPreferences(m_prefs);
        ApplyFlyoutDwmAndTheme();
        MobileCanvas::CanvasProcessHost::Instance().NotifyThemeChanged(
            nextEx == PortPeekCore::ThemeModeEx::FollowWindows ? -1 : (nextEx == PortPeekCore::ThemeModeEx::Light ? 0 : 1));
        ShowFeedback(FeedbackTone::Success, std::wstring(L"Theme: ") + PortPeekCore::ThemeModeExLabel(nextEx));
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::SetDensityComfortable:
    case SceneCommand::SetDensityCompact: {
        if (node.kind == PortPeekUi::NodeKind::SegmentedControl && clickXDip >= 0.0f && !node.segments.empty()) {
            const float segW = node.rect.Width() / static_cast<float>(node.segments.size());
            const int segIdx = std::max(0, std::min(1, static_cast<int>((clickXDip - node.rect.left) / segW)));
            m_prefs.density = (segIdx == 1) ? PortPeekCore::DensityMode::Compact : PortPeekCore::DensityMode::Comfortable;
        } else {
            m_prefs.density = (node.command == SceneCommand::SetDensityCompact) ? PortPeekCore::DensityMode::Compact : PortPeekCore::DensityMode::Comfortable;
        }
        ConfigManager::SaveUserPreferences(m_prefs);
        ShowFeedback(FeedbackTone::Success, std::wstring(L"Density: ") + PortPeekCore::DensityModeLabel(m_prefs.density));
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ToggleAnimations:
        m_prefs.animationsEnabled = !m_prefs.animationsEnabled;
        ConfigManager::SaveUserPreferences(m_prefs);
        ShowFeedback(FeedbackTone::Success, m_prefs.animationsEnabled ? L"Animations enabled" : L"Animations disabled");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::SetAccentPreset:
        m_prefs.accent = static_cast<PortPeekCore::AccentPreset>(std::max(0, std::min(6, _wtoi(node.extraData.c_str()))));
        ConfigManager::SaveUserPreferences(m_prefs);
        ApplyFlyoutDwmAndTheme();
        ShowFeedback(FeedbackTone::Success, std::wstring(L"Accent: ") + PortPeekCore::AccentPresetLabel(m_prefs.accent));
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::SetRefreshPreset:
        m_prefs.refreshPreset = static_cast<PortPeekCore::RefreshPreset>(std::max(0, std::min(2, _wtoi(node.extraData.c_str()))));
        ConfigManager::SaveUserPreferences(m_prefs);
        ApplyRefreshIntervalsFromPrefs();
        ShowFeedback(FeedbackTone::Success, std::wstring(L"Refresh: ") + PortPeekCore::RefreshPresetLabel(m_prefs.refreshPreset));
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleShowBackground:
        m_prefs.showBackgroundServices = !m_prefs.showBackgroundServices;
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleShowUdp:
        m_prefs.showUdpBindings = !m_prefs.showUdpBindings;
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::SetSortOrder:
        m_prefs.sortOrder = static_cast<PortPeekCore::ServiceSortOrder>(std::max(0, std::min(3, _wtoi(node.extraData.c_str()))));
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleWatchNotifications:
        m_prefs.watchNotifications = !m_prefs.watchNotifications;
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleServerNotifications:
        m_prefs.serverNotifications = !m_prefs.serverNotifications;
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleQuietMode:
        m_prefs.quietMode = !m_prefs.quietMode;
        ConfigManager::SaveUserPreferences(m_prefs);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::ToggleHistoryEnabled: {
        const bool next = !m_prefs.historyEnabled;
        if (!next && !m_history.Entries().empty() && !m_qaIsolated) {
            const bool prevIgnore = m_ignoreNextDeactivate;
            m_ignoreNextDeactivate = true;
            const int ans = MessageBoxW(
                m_hFlyoutWnd,
                L"Do you also want to delete saved recent-service history entries?",
                L"Disable Development History",
                MB_YESNO | MB_ICONQUESTION);
            m_ignoreNextDeactivate = prevIgnore;
            if (ans == IDYES) {
                m_history.Clear();
                ConfigManager::SaveDevHistoryRaw(L"");
                m_history.ClearDirty();
            }
        }
        m_prefs.historyEnabled = next;
        m_history.SetEnabled(next);
        ConfigManager::SaveUserPreferences(m_prefs);
        ShowFeedback(FeedbackTone::Success, next ? L"History enabled" : L"History disabled");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ClearDevHistory:
        m_history.Clear();
        m_history.ClearDirty();
        ConfigManager::SaveDevHistoryRaw(L"");
        ShowFeedback(FeedbackTone::Success, L"Cleared development history");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::RemoveHistoryEntry: {
        const size_t sep = node.extraData.rfind(L'|');
        if (sep != std::wstring::npos) {
            const std::wstring key = node.extraData.substr(0, sep);
            const uint16_t port = static_cast<uint16_t>(_wtoi(node.extraData.substr(sep + 1).c_str()));
            if (m_history.RemoveEntry(key, port)) {
                ConfigManager::SaveDevHistoryRaw(m_history.Serialize());
                m_history.ClearDirty();
                ShowFeedback(FeedbackTone::Neutral, L"Removed history entry");
                UpdateFlyoutLayout(true);
                RequestPaint();
            }
        }
        break;
    }
    case SceneCommand::NavFreePortFinder: {
        PortPeekPlatform::Win32LocalPortBindChecker checker;
        uint32_t target = 0;
        if (!node.extraData.empty()) {
            const int parsed = _wtoi(node.extraData.c_str());
            if (parsed >= 1 && parsed <= 65535) target = static_cast<uint32_t>(parsed);
        }
        if (target == 0 && !m_selectedServiceKey.empty()) {
            for (const auto& r : m_activeMenuPorts) {
                if (r.serviceKey == m_selectedServiceKey) { target = r.port; break; }
            }
        }
        if (target > 0) {
            std::wstring owner;
            for (const auto& r : m_activeMenuPorts) {
                if (r.port == target) {
                    owner = !r.customAlias.empty() ? r.customAlias : (!r.projectName.empty() ? r.projectName : r.processName);
                    break;
                }
            }
            m_freePortResult = PortPeekCore::QueryFreePort(target, L"127.0.0.1", checker, owner, 3, 32);
        } else {
            m_freePortResult = PortPeekCore::FreePortQueryResult{};
        }
        NavigateTo(PanelId::FreePortFinder);
        break;
    }
    case SceneCommand::CheckFreePortAction: {
        const int parsed = _wtoi(node.extraData.c_str());
        if (parsed >= 1 && parsed <= 65535) {
            PortPeekPlatform::Win32LocalPortBindChecker checker;
            std::wstring owner;
            for (const auto& r : m_activeMenuPorts) {
                if (r.port == parsed) {
                    owner = !r.customAlias.empty() ? r.customAlias : (!r.projectName.empty() ? r.projectName : r.processName);
                    break;
                }
            }
            m_freePortResult = PortPeekCore::QueryFreePort(static_cast<uint32_t>(parsed), L"127.0.0.1", checker, owner, 3, 32);
            NavigateTo(PanelId::FreePortFinder);
        } else {
            ShowFeedback(FeedbackTone::Warning, L"Enter a valid port from 1 to 65535");
        }
        break;
    }
    case SceneCommand::OpenFreePortInput:
        OpenFreePortInputDialog(static_cast<uint16_t>(m_freePortResult.requested.port));
        break;
    case SceneCommand::InspectFreePortOwner:
        if (!node.serviceKey.empty()) {
            NavigateTo(PanelId::ServiceDetails, node.serviceKey);
        }
        break;
    case SceneCommand::OpenCreateWatchDialog: {
        uint16_t prePort = 0;
        bool preUdp = false;
        for (const auto& r : m_activeMenuPorts) {
            if (r.serviceKey == m_selectedServiceKey) {
                prePort = r.port;
                preUdp = (!r.listeners.empty() && PortPeekCore::EqualsIgnoreCase(r.listeners.front().protocol, L"udp"));
                break;
            }
        }
        OpenCreateWatchDialog(prePort, preUdp);
        break;
    }
    case SceneCommand::RemovePortWatch: {
        const uint64_t id = static_cast<uint64_t>(_wtoi64(node.extraData.c_str()));
        if (m_watches.RemoveWatch(id)) {
            ConfigManager::SavePortWatchesRaw(m_watches.Serialize());
            ShowFeedback(FeedbackTone::Success, L"Removed port watch");
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::PickCustomAccent: {
        static COLORREF s_customColors[16] = {
            RGB(59, 130, 246), RGB(34, 197, 94), RGB(168, 85, 247), RGB(249, 115, 22),
            RGB(236, 72, 153), RGB(20, 184, 166), RGB(234, 179, 8), RGB(239, 68, 68),
            RGB(99, 102, 241), RGB(14, 165, 233), RGB(132, 204, 22), RGB(244, 63, 94),
            RGB(148, 163, 184), RGB(100, 116, 139), RGB(71, 85, 105), RGB(226, 232, 240)
        };
        const uint32_t cur = m_prefs.customAccentRgb & 0xFFFFFF;
        CHOOSECOLORW cc{ sizeof(cc) };
        cc.hwndOwner = m_hFlyoutWnd;
        cc.lpCustColors = s_customColors;
        cc.rgbResult = RGB((cur >> 16) & 0xFF, (cur >> 8) & 0xFF, cur & 0xFF);
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        const bool prevIgnore = m_ignoreNextDeactivate;
        m_ignoreNextDeactivate = true;
        const BOOL ok = ChooseColorW(&cc);
        m_ignoreNextDeactivate = prevIgnore;
        if (ok) {
            const uint32_t nextRgb =
                (static_cast<uint32_t>(GetRValue(cc.rgbResult)) << 16) |
                (static_cast<uint32_t>(GetGValue(cc.rgbResult)) << 8) |
                static_cast<uint32_t>(GetBValue(cc.rgbResult));
            m_prefs.accent = PortPeekCore::AccentPreset::Custom;
            m_prefs.customAccentRgb = nextRgb;
            ConfigManager::SaveUserPreferences(m_prefs);
            ApplyFlyoutDwmAndTheme();
            const auto pal = CurrentPalette();
            const float ratio = PortPeekUi::ComputeContrastRatio(
                PortPeekUi::ColorRgba::Hex(nextRgb), pal.background);
            if (ratio < 3.0f) {
                ShowFeedback(FeedbackTone::Warning, L"Custom accent applied (low contrast on current theme)");
            } else {
                ShowFeedback(FeedbackTone::Success, L"Custom accent applied");
            }
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::CycleNotificationCooldown: {
        static const uint32_t kSteps[] = { 30, 60, 120, 300, 600 };
        uint32_t next = kSteps[0];
        for (size_t i = 0; i < 5; ++i) {
            if (m_prefs.notificationCooldownSec == kSteps[i]) {
                next = kSteps[(i + 1) % 5];
                break;
            }
        }
        m_prefs.notificationCooldownSec = next;
        ConfigManager::SaveUserPreferences(m_prefs);
        ShowFeedback(FeedbackTone::Success, L"Cooldown: " + std::to_wstring(next) + L" s");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::CycleHistoryRetention: {
        static const struct { uint32_t entries; uint32_t days; } kRet[] = {
            { 10, 3 }, { 20, 7 }, { 50, 14 }, { 100, 30 }
        };
        size_t nextIdx = 1;
        for (size_t i = 0; i < 4; ++i) {
            if (m_prefs.historyMaxEntries == kRet[i].entries && m_prefs.historyMaxAgeDays == kRet[i].days) {
                nextIdx = (i + 1) % 4;
                break;
            }
        }
        m_prefs.historyMaxEntries = kRet[nextIdx].entries;
        m_prefs.historyMaxAgeDays = kRet[nextIdx].days;
        m_history.SetRetention(m_prefs.historyMaxEntries, m_prefs.historyMaxAgeDays);
        m_history.PruneExpired(static_cast<uint64_t>(std::time(nullptr)));
        ConfigManager::SaveUserPreferences(m_prefs);
        if (m_history.IsDirty()) {
            ConfigManager::SaveDevHistoryRaw(m_history.Serialize());
            m_history.ClearDirty();
        }
        ShowFeedback(FeedbackTone::Success,
                     L"Retention: " + std::to_wstring(m_prefs.historyMaxEntries) +
                     L" services \u00B7 " + std::to_wstring(m_prefs.historyMaxAgeDays) + L"d");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::OpenAddExclusionAppDialog:
        OpenAddExclusionDialog(PortPeekCore::ExclusionKind::Application);
        break;
    case SceneCommand::OpenAddExclusionPortDialog:
        OpenAddExclusionDialog(PortPeekCore::ExclusionKind::Port);
        break;
    case SceneCommand::ClearAllExclusions: {
        if (m_prefs.exclusions.empty()) break;
        const bool prevIgnore = m_ignoreNextDeactivate;
        m_ignoreNextDeactivate = true;
        const int ans = m_qaIsolated ? IDYES : MessageBoxW(
            m_hFlyoutWnd,
            L"Clear all presentation exclusion rules and restore every hidden service?",
            L"Clear Exclusions",
            MB_YESNO | MB_ICONQUESTION);
        m_ignoreNextDeactivate = prevIgnore;
        if (ans == IDYES) {
            m_prefs.exclusions.clear();
            ConfigManager::SaveUserPreferences(m_prefs);
            ShowFeedback(FeedbackTone::Success, L"Cleared all exclusions");
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::EditShortcutFlyout:
        OpenShortcutEditorDialog(false);
        break;
    case SceneCommand::EditShortcutCanvas:
        OpenShortcutEditorDialog(true);
        break;
    case SceneCommand::ToggleShortcutFlyout: {
        auto nextFlyout = m_prefs.flyoutShortcut;
        nextFlyout.enabled = !nextFlyout.enabled;
        std::wstring err;
        if (ApplyShortcutBindings(nextFlyout, m_prefs.canvasShortcut, true, err)) {
            ShowFeedback(FeedbackTone::Success, nextFlyout.enabled ? L"Flyout shortcut enabled" : L"Flyout shortcut disabled");
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ToggleShortcutCanvas: {
        auto nextCanvas = m_prefs.canvasShortcut;
        nextCanvas.enabled = !nextCanvas.enabled;
        std::wstring err;
        if (ApplyShortcutBindings(m_prefs.flyoutShortcut, nextCanvas, true, err)) {
            ShowFeedback(FeedbackTone::Success, nextCanvas.enabled ? L"Canvas shortcut enabled" : L"Canvas shortcut disabled");
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::RestoreShortcutFlyoutDefault: {
        std::wstring err;
        if (ApplyShortcutBindings(PortPeekCore::DefaultFlyoutShortcut(), m_prefs.canvasShortcut, true, err)) {
            ShowFeedback(FeedbackTone::Success, L"Restored flyout shortcut default");
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::RestoreShortcutCanvasDefault: {
        std::wstring err;
        if (ApplyShortcutBindings(m_prefs.flyoutShortcut, PortPeekCore::DefaultCanvasShortcut(), true, err)) {
            ShowFeedback(FeedbackTone::Success, L"Restored Canvas shortcut default");
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::NavPortWatches: NavigateTo(PanelId::PortWatches); break;
    case SceneCommand::NavRecentHistory: NavigateTo(PanelId::RecentHistory); break;
    case SceneCommand::NavEditorPicker: NavigateTo(PanelId::EditorPicker); break;
    case SceneCommand::NavPreferencesAppearance: NavigateTo(PanelId::PreferencesAppearance); break;
    case SceneCommand::NavPreferencesDiscovery: NavigateTo(PanelId::PreferencesDiscovery); break;
    case SceneCommand::NavPreferencesNotifications: NavigateTo(PanelId::PreferencesNotifications); break;
    case SceneCommand::NavPreferencesAdvanced: NavigateTo(PanelId::PreferencesAdvanced); break;
    case SceneCommand::NavShortcutsSettings: NavigateTo(PanelId::ShortcutsSettings); break;
    case SceneCommand::NavExclusionsSettings: NavigateTo(PanelId::ExclusionsSettings); break;
    case SceneCommand::NavSettingsResetConfirm: NavigateTo(PanelId::SettingsResetConfirm); break;
    case SceneCommand::CopyPortNumber: {
        const bool ok = !node.extraData.empty() && CopyTextToClipboard(m_hWnd, node.extraData);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? (L"Copied port " + node.extraData) : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::TogglePortWatchPause: {
        const uint64_t id = static_cast<uint64_t>(_wtoi64(node.extraData.c_str()));
        for (const auto& r : m_watches.Rules()) {
            if (r.id == id) { m_watches.SetPaused(id, !r.paused); break; }
        }
        ConfigManager::SavePortWatchesRaw(m_watches.Serialize());
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::LaunchWithEditor: {
        std::wstring err;
        if (PortPeekPlatform::LaunchEditorWithWorkspace(node.extraData, node.targetFolder, &err)) {
            if (!node.badgeText.empty()) {
                m_prefs.preferredEditorId = node.badgeText;
                ConfigManager::SaveUserPreferences(m_prefs);
            }
            BeginCloseFlyout();
        } else {
            ShowFeedback(FeedbackTone::Error, err.empty() ? L"Could not launch editor" : err);
        }
        break;
    }
    case SceneCommand::RemoveExclusionRule: {
        const size_t idx = static_cast<size_t>(_wtoi(node.extraData.c_str()));
        if (idx < m_prefs.exclusions.size()) {
            m_prefs.exclusions.erase(m_prefs.exclusions.begin() + idx);
            ConfigManager::SaveUserPreferences(m_prefs);
            ShowFeedback(FeedbackTone::Success, L"Restored excluded entry");
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::RestoreShortcutDefaults: {
        std::wstring err;
        if (ApplyShortcutBindings(PortPeekCore::DefaultFlyoutShortcut(), PortPeekCore::DefaultCanvasShortcut(), true, err)) {
            ShowFeedback(FeedbackTone::Success, L"Restored default shortcuts");
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::ExportSettingsJson: {
        wchar_t path[MAX_PATH] = L"portpeek-settings.json";
        OPENFILENAMEW ofn{ sizeof(ofn) };
        ofn.hwndOwner = m_hFlyoutWnd;
        ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        ofn.lpstrDefExt = L"json";
        if (GetSaveFileNameW(&ofn)) {
            const std::string json = PortPeekCore::ExportPreferencesJson(m_prefs);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (out) {
                out.write(json.data(), static_cast<std::streamsize>(json.size()));
                ShowFeedback(FeedbackTone::Success, L"Settings exported");
            } else {
                ShowFeedback(FeedbackTone::Error, L"Could not write settings file");
            }
        }
        break;
    }
    case SceneCommand::ImportSettingsJson: {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW ofn{ sizeof(ofn) };
        ofn.hwndOwner = m_hFlyoutWnd;
        ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            std::ifstream in(path, std::ios::binary);
            std::string content;
            if (in) {
                content.resize(PortPeekCore::kMaxSettingsImportBytes + 1);
                in.read(&content[0], static_cast<std::streamsize>(content.size()));
                content.resize(static_cast<size_t>(in.gcount()));
            }
            const auto imp = PortPeekCore::ImportPreferencesJson(content, m_prefs);
            m_pendingImportPrefs = imp.prefs;
            m_importPreviewError = imp.valid ? L"" : imp.errorMessage;
            m_importPreviewSummary = imp.previewSummary;
            NavigateTo(PanelId::SettingsImportPreview);
        }
        break;
    }
    case SceneCommand::ApplySettingsImport:
        if (m_importPreviewError.empty()) {
            const auto imported = PortPeekCore::SanitizePreferences(m_pendingImportPrefs);
            m_prefs = imported;
            m_themePref = (imported.theme == PortPeekCore::ThemeModeEx::Light) ? ThemePreference::Light
                        : ((imported.theme == PortPeekCore::ThemeModeEx::Dark || imported.theme == PortPeekCore::ThemeModeEx::OledBlack) ? ThemePreference::Dark : ThemePreference::FollowWindows);
            m_anchorMode = static_cast<PortPeekCore::AnchorMode>(imported.anchorMode);
            m_history.SetEnabled(imported.historyEnabled);
            m_history.SetRetention(imported.historyMaxEntries, imported.historyMaxAgeDays);
            ConfigManager::SaveUserPreferences(m_prefs);
            ApplyRefreshIntervalsFromPrefs();
            std::wstring err;
            ApplyShortcutBindings(imported.flyoutShortcut, imported.canvasShortcut, false, err);
            ApplyFlyoutDwmAndTheme();
            ShowFeedback(err.empty() ? FeedbackTone::Success : FeedbackTone::Warning,
                         err.empty() ? L"Imported settings applied" : err);
            NavigateBack();
        }
        break;
    case SceneCommand::CancelSettingsImport:
        m_importPreviewError.clear();
        m_importPreviewSummary.clear();
        NavigateBack();
        break;
    case SceneCommand::ConfirmResetSettings: {
        ConfigManager::ResetUserPreferencesToDefaults(false, false);
        m_prefs = ConfigManager::LoadUserPreferences();
        m_themePref = ThemePreference::FollowWindows;
        m_anchorMode = PortPeekCore::AnchorMode::Automatic;
        m_history.SetEnabled(m_prefs.historyEnabled);
        m_history.SetRetention(m_prefs.historyMaxEntries, m_prefs.historyMaxAgeDays);
        ApplyRefreshIntervalsFromPrefs();
        std::wstring err;
        ApplyShortcutBindings(m_prefs.flyoutShortcut, m_prefs.canvasShortcut, false, err);
        ApplyFlyoutDwmAndTheme();
        ShowFeedback(FeedbackTone::Success, L"Preferences restored to defaults");
        NavigateBack();
        break;
    }
    case SceneCommand::CopyDiagnostics: {
        std::wstringstream ss;
        ss << L"PortPeek v0.3.0 Diagnostics\n";
        ss << L"Theme: " << PortPeekCore::ThemeModeExLabel(m_prefs.theme) << L"\n";
        ss << L"Density: " << PortPeekCore::DensityModeLabel(m_prefs.density) << L"\n";
        ss << L"Refresh preset: " << PortPeekCore::RefreshPresetLabel(m_prefs.refreshPreset) << L"\n";
        ss << L"Observed services: " << m_activeMenuPorts.size() << L"\n";
        ss << L"Active watches: " << m_watches.Rules().size() << L"\n";
        ss << L"History enabled: " << (m_prefs.historyEnabled ? L"yes" : L"no") << L"\n";
        ss << L"(Secrets, tokens, and command lines intentionally omitted.)";
        const bool ok = CopyTextToClipboard(m_hWnd, ss.str());
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied diagnostics" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::SetAnchorAuto:
    case SceneCommand::SetAnchorFollow:
    case SceneCommand::SetAnchorRemember: {
        PortPeekCore::AnchorMode nextMode = PortPeekCore::AnchorMode::Automatic;
        if (node.kind == PortPeekUi::NodeKind::SegmentedControl && clickXDip >= 0.0f && !node.segments.empty()) {
            const float segW = node.rect.Width() / static_cast<float>(node.segments.size());
            const int segIdx = std::max(0, std::min(static_cast<int>(node.segments.size()) - 1,
                                                    static_cast<int>((clickXDip - node.rect.left) / segW)));
            nextMode = static_cast<PortPeekCore::AnchorMode>(segIdx);
        } else if (node.command == SceneCommand::SetAnchorFollow) nextMode = PortPeekCore::AnchorMode::FollowIcon;
        else if (node.command == SceneCommand::SetAnchorRemember) nextMode = PortPeekCore::AnchorMode::RememberPosition;

        m_anchorMode = nextMode;
        ConfigManager::SetAnchorMode(static_cast<int>(nextMode));
        if (nextMode == PortPeekCore::AnchorMode::RememberPosition) {
            SaveCurrentRememberedPosition();
        }
        const wchar_t* modeName = (nextMode == PortPeekCore::AnchorMode::FollowIcon) ? L"Follow icon"
                                : (nextMode == PortPeekCore::AnchorMode::RememberPosition) ? L"Remember position (drag header)"
                                : L"Automatic";
        ShowFeedback(FeedbackTone::Success, std::wstring(L"Position: ") + modeName);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::CopyRadarAudit: {
        const bool ok = CopyTextToClipboard(m_hWnd, ToolchainRadar::GenerateAuditMarkdown(m_radarScan));
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied audit report" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::CopyRadarPath: {
        const bool ok = !node.extraData.empty() && CopyTextToClipboard(m_hWnd, node.extraData);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied active path" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::OpenEnvVariables:
        ToolchainRadar::OpenEnvironmentVariablesEditor();
        BeginCloseFlyout();
        break;
    case SceneCommand::RevealToolchainBinary:
        if (!node.extraData.empty()) ToolchainRadar::RevealInExplorer(node.extraData);
        BeginCloseFlyout();
        break;
    case SceneCommand::ReloadAliases:
        HandleAliasMutationRefresh();
        ShowFeedback(FeedbackTone::Success, L"Reloaded port aliases");
        break;
    case SceneCommand::AddAliasPrompt: {
        uint16_t prePort = 0;
        std::wstring ws;
        for (const auto& row : m_activeMenuPorts) {
            if (row.serviceKey == m_selectedServiceKey) {
                prePort = row.port;
                ws = row.projectFolder;
                break;
            }
        }
        OpenAliasEditorDialog(prePort, L"", false, !ws.empty(), ws);
        break;
    }
    case SceneCommand::EditAliasEntry: {
        const uint16_t port = static_cast<uint16_t>(_wtoi(node.extraData.c_str()));
        OpenAliasEditorDialog(port, node.badgeText, true, !node.targetFolder.empty(), node.targetFolder);
        break;
    }
    case SceneCommand::SetAliasScopeWorkspace:
        if (node.kind == PortPeekUi::NodeKind::SegmentedControl && clickXDip >= 0.0f && !node.segments.empty()) {
            const float segW = node.rect.Width() / static_cast<float>(node.segments.size());
            const int segIdx = std::max(0, std::min(1, static_cast<int>((clickXDip - node.rect.left) / segW)));
            m_aliasEditorScopeWorkspace = (segIdx == 0);
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    case SceneCommand::SetAliasScopeUser:
        m_aliasEditorScopeWorkspace = false;
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::CancelAliasEditor:
        NavigateBack();
        break;
    case SceneCommand::SaveAliasEditor: {
        const int portInt = _wtoi(m_aliasEditorPortText.c_str());
        const auto scope = m_aliasEditorScopeWorkspace
            ? PortPeekCore::AliasSourceKind::Workspace
            : PortPeekCore::AliasSourceKind::User;
        const auto res = AliasManager::SaveAliasPersistent(
            static_cast<uint16_t>(std::max(0, std::min(65535, portInt))),
            m_aliasEditorNameText, scope, m_aliasEditorWorkspaceFolder);
        if (res.Ok()) {
            m_aliasEditorError.clear();
            HandleAliasMutationRefresh();
            ShowFeedback(FeedbackTone::Success, L"Alias saved");
            NavigateBack();
        } else {
            m_aliasEditorError = res.message;
            ShowFeedback(FeedbackTone::Warning, res.message);
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::OpenAliasConfigLocation:
        if (!node.extraData.empty()) {
            ToolchainRadar::RevealInExplorer(node.extraData);
        }
        break;
    case SceneCommand::RemoveAliasEntry: {
        const uint16_t port = static_cast<uint16_t>(_wtoi(node.extraData.c_str()));
        const auto scope = node.targetFolder.empty()
            ? PortPeekCore::AliasSourceKind::User
            : PortPeekCore::AliasSourceKind::Workspace;
        const auto res = AliasManager::RemoveAliasPersistent(port, scope, node.targetFolder);
        if (res.Ok()) {
            HandleAliasMutationRefresh();
            ShowFeedback(FeedbackTone::Success, L"Alias removed");
            if (m_nav.CurrentPanel() == PanelId::AliasEditor) NavigateBack();
        } else {
            ShowFeedback(FeedbackTone::Warning, res.message);
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    }
    case SceneCommand::OpenEpheSession:
        if (!node.extraData.empty()) {
            const auto mode = ConfigManager::GetBrowserMode();
            const std::wstring exe = (mode == BrowserMode::CustomBrowser) ? ConfigManager::GetCustomBrowserPath() : L"";
            if (!OpenUrlInBrowser(node.extraData, exe)) {
                ShowFeedback(FeedbackTone::Error, L"Could not open Ephe session URL");
                return;
            }
        }
        BeginCloseFlyout();
        break;
    case SceneCommand::OpenAllEpheSessions: {
        const auto mode = ConfigManager::GetBrowserMode();
        const std::wstring exe = (mode == BrowserMode::CustomBrowser) ? ConfigManager::GetCustomBrowserPath() : L"";
        int opened = 0;
        for (const auto& s : m_activeEpheSessions) {
            if (!s.GetLaunchUrl().empty() && OpenUrlInBrowser(s.GetLaunchUrl(), exe)) ++opened;
        }
        if (opened == 0 && !m_activeEpheSessions.empty()) {
            ShowFeedback(FeedbackTone::Error, L"Could not launch browser for Ephe sessions");
            return;
        }
        BeginCloseFlyout();
        break;
    }
    case SceneCommand::LaunchNewEpheSession:
        if (!EpheLauncher::LaunchNewSession()) {
            ShowFeedback(FeedbackTone::Warning, L"Ephe executable not found or failed to start");
            return;
        }
        BeginCloseFlyout();
        break;
    case SceneCommand::StartCloudflareTunnel: {
        if (m_qaIsolated) {
            ShowFeedback(FeedbackTone::Warning, L"Public tunnels are disabled in QA isolated mode");
            return;
        }
        if (node.serviceKey.empty() || node.extraData.empty()) {
            ShowFeedback(FeedbackTone::Error, L"Missing verified service target or approved destination");
            return;
        }
        const ListeningPort* matched = nullptr;
        for (const auto& row : m_activeMenuPorts) {
            if (row.serviceKey == node.serviceKey) {
                matched = &row;
                break;
            }
        }
        if (!matched || matched->listeners.empty()) {
            ShowFeedback(FeedbackTone::Warning, L"Selected service is no longer running; refresh and retry");
            return;
        }
        const auto& ep = matched->listeners.front();
        const uint32_t ownerPid = matched->processIdentity.pid ? matched->processIdentity.pid : matched->pid;
        const uint64_t ownerCt = matched->processIdentity.creationTime;
        const bool isUdp = PortPeekCore::EqualsIgnoreCase(ep.protocol, L"udp");
        const bool isIpv6 = PortPeekCore::EqualsIgnoreCase(ep.addressFamily, L"ipv6") || (ep.address.find(L':') != std::wstring::npos);
        const bool isDb = (matched->category == PortPeekCore::ServiceCategory::Database ||
                           matched->category == PortPeekCore::ServiceCategory::CacheOrMessageBroker);
        const bool isSys = (matched->category == PortPeekCore::ServiceCategory::WindowsSystemService);

        TunnelManager::StartRequest req;
        req.notifyHwnd = m_hWnd;
        req.port = ep.port;
        req.isHttps = (matched->protocol == L"https");
        req.isUdp = isUdp;
        req.isIpv6 = isIpv6;
        req.isDatabase = isDb;
        req.isWindowsSystem = isSys;
        req.hasWebProtocol = !matched->webUrl.empty();
        req.explicitConsent = true;
        req.scopeId = ep.scopeId;
        req.bindingAddress = ep.address;
        req.approvedDestination = node.extraData;
        req.serviceKey = matched->serviceKey;
        req.serviceName = !matched->customAlias.empty() ? matched->customAlias : matched->projectName;
        req.workspaceFolder = matched->projectFolder;
        req.expectedPid = ownerPid;
        req.expectedCreationTime = ownerCt;
        req.provider = PortPeekCore::TunnelProviderKind::Cloudflare;

        // Fresh process AND listener ownership revalidation immediately before launch.
        req.revalidateBeforeLaunch = [this, ownerPid, ownerCt, ep](std::wstring& outReason) -> bool {
            if (!m_processPlatform) return true;
            const auto obs = m_processPlatform->Inspect(ownerPid);
            if (!obs.exists || obs.identity.creationTime != ownerCt) {
                outReason = L"Target process changed or exited immediately before tunnel start.";
                return false;
            }
            const auto probe = m_processPlatform->InspectListeners(ep.port);
            if (!probe.available) {
                outReason = L"Could not revalidate listener ownership before tunnel start.";
                return false;
            }
            bool ownerConfirmed = false;
            for (const auto& l : probe.listeners) {
                if (l.owner.pid == ownerPid && l.owner.creationTime == ownerCt &&
                    PortPeekCore::SameListenerEndpoint(l.endpoint, ep)) {
                    ownerConfirmed = true;
                    break;
                }
            }
            if (!ownerConfirmed) {
                outReason = L"Selected binding ownership changed immediately before tunnel start.";
                return false;
            }
            return true;
        };

        std::wstring err;
        if (!TunnelManager::StartTunnel(req, &err)) {
            ShowFeedback(FeedbackTone::Error, err.empty() ? L"Could not start tunnel" : err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    }
    case SceneCommand::CopyTunnelPublicUrl: {
        const bool ok = !node.extraData.empty() && CopyTextToClipboard(m_hWnd, node.extraData);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied public URL" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::OpenTunnelPublicUrl: {
        if (!node.extraData.empty()) {
            const auto mode = ConfigManager::GetBrowserMode();
            const std::wstring exe = (mode == BrowserMode::CustomBrowser) ? ConfigManager::GetCustomBrowserPath() : L"";
            if (!OpenUrlInBrowser(node.extraData, exe)) {
                ShowFeedback(FeedbackTone::Error, L"Could not launch browser");
                return;
            }
        }
        BeginCloseFlyout();
        break;
    }
    case SceneCommand::CopyTunnelCliCommand: {
        const bool ok = !node.extraData.empty() && CopyTextToClipboard(m_hWnd, node.extraData);
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied CLI command" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::StopActiveTunnel:
        TunnelManager::StopActiveTunnel();
        ShowFeedback(FeedbackTone::Neutral, L"Tunnel stopped");
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::CopyAllMarkdown: {
        const bool ok = CopyTextToClipboard(m_hWnd, GeneratePortsMarkdown(m_activeMenuPorts));
        ShowFeedback(ok ? FeedbackTone::Success : FeedbackTone::Error, ok ? L"Copied Markdown summary" : L"Clipboard unavailable");
        break;
    }
    case SceneCommand::OpenInVsCode:
        if (!node.targetFolder.empty()) ProcessUtil::OpenProjectInEditor(node.targetFolder, L"code");
        BeginCloseFlyout();
        break;
    case SceneCommand::OpenInTerminal:
        if (!node.targetFolder.empty()) ProcessUtil::OpenProjectInTerminal(node.targetFolder);
        BeginCloseFlyout();
        break;
    case SceneCommand::RequestStopSingle:
        if (node.portIndex < m_activeMenuPorts.size()) BeginStopPreview(false, node.portIndex);
        break;
    case SceneCommand::RequestStopAllDev:
        BeginStopPreview(true, 0);
        break;
    case SceneCommand::StopRequestGraceful:
        BeginStopExecution(PortPeekCore::StopMode::Graceful);
        break;
    case SceneCommand::StopRequestForce:
        if (!m_pendingStopPlan.targets.empty()) NavigateTo(PanelId::StopForceConfirm);
        break;
    case SceneCommand::StopConfirmForce:
        BeginStopExecution(PortPeekCore::StopMode::Forced);
        break;
    case SceneCommand::StopCancelPending:
        if (m_stopWorker) m_stopWorker->cancel.store(true);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::StopBackToList:
        m_nav.ReplaceCurrent(PanelId::StopProcess);
        UpdateFlyoutLayout(true);
        RequestPaint();
        break;
    case SceneCommand::StopBackToPreview:
        NavigateBack();
        break;
    case SceneCommand::NotificationReviewStop:
        if (node.portIndex < m_activeMenuPorts.size()) BeginStopPreview(false, node.portIndex);
        break;
    case SceneCommand::TogglePinService:
        if (!node.extraData.empty() && m_pins.RemovePinById(node.extraData)) {
            ConfigManager::SavePinnedServicesRaw(m_pins.Serialize());
            ShowFeedback(FeedbackTone::Neutral, L"Unpinned unavailable service");
            UpdateFlyoutLayout(true);
            RequestPaint();
        }
        break;
    case SceneCommand::ExitApp:
        DestroyFlyoutNow();
        PostQuitMessage(0);
        break;
    default:
        break;
    }
}

// ----------------------------------------------------------------------------
// Subclassed Native Search EDIT (full IME, clipboard, selection & keyboard routing)
// ----------------------------------------------------------------------------

LRESULT CALLBACK TrayManager::SearchEditSubclassProc(
    HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    auto* mgr = reinterpret_cast<TrayManager*>(dwRefData);
    if (!mgr) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

    if (uMsg == WM_SETFOCUS || uMsg == WM_KILLFOCUS) {
        mgr->m_scene.searchFocused = (uMsg == WM_SETFOCUS);
        mgr->RequestPaint();
    } else if (uMsg == WM_KEYDOWN) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        DWORD selStart = 0, selEnd = 0;
        SendMessageW(hWnd, EM_GETSEL, reinterpret_cast<WPARAM>(&selStart), reinterpret_cast<LPARAM>(&selEnd));
        const bool hasTextSel = (selEnd > selStart);

        if (wParam == VK_ESCAPE) { mgr->HandleEscape(); return 0; }
        if (wParam == VK_DOWN) { mgr->MoveKeyboardFocus(1); return 0; }
        if (wParam == VK_UP) { mgr->MoveKeyboardFocus(-1); return 0; }
        if (wParam == VK_NEXT) { mgr->MoveKeyboardFocus(5); return 0; }
        if (wParam == VK_PRIOR) { mgr->MoveKeyboardFocus(-5); return 0; }
        if (wParam == VK_F5) { mgr->RefreshPortsAndState(false); return 0; }
        if (wParam == VK_TAB) { mgr->MoveKeyboardFocus(shift ? -1 : 1); return 0; }
        if (wParam == VK_RETURN) {
            if (ctrl && !mgr->m_selectedServiceKey.empty()) {
                mgr->DispatchActionId(ActionId::OpenWithBrowser, static_cast<size_t>(-1), mgr->m_selectedServiceKey);
                return 0;
            }
            if (mgr->m_scene.focusedIndex >= 0 && static_cast<size_t>(mgr->m_scene.focusedIndex) < mgr->m_scene.nodes.size()) {
                mgr->DispatchSceneCommand(mgr->m_scene.nodes[mgr->m_scene.focusedIndex]);
                return 0;
            }
            // Activate first focusable result row.
            for (const auto& n : mgr->m_scene.nodes) {
                if (n.focusable && n.enabled) { mgr->DispatchSceneCommand(n); return 0; }
            }
            return 0;
        }
        if (ctrl && wParam == 'K') {
            if (!mgr->m_selectedServiceKey.empty()) mgr->NavigateTo(PanelId::ContextualActions, mgr->m_selectedServiceKey);
            return 0;
        }
        if (ctrl && wParam == 'I') {
            if (!mgr->m_selectedServiceKey.empty()) mgr->NavigateTo(PanelId::ServiceDetails, mgr->m_selectedServiceKey);
            return 0;
        }
        if (ctrl && wParam == 'D') {
            if (!mgr->m_selectedServiceKey.empty()) mgr->DispatchActionId(ActionId::TogglePin, static_cast<size_t>(-1), mgr->m_selectedServiceKey);
            return 0;
        }
        if (ctrl && shift && wParam == 'C') {
            if (!mgr->m_selectedServiceKey.empty()) mgr->DispatchActionId(ActionId::CopyPort, static_cast<size_t>(-1), mgr->m_selectedServiceKey);
            return 0;
        }
        if (ctrl && wParam == 'C' && !hasTextSel && !mgr->m_selectedServiceKey.empty()) {
            mgr->DispatchActionId(ActionId::CopyUrl, static_cast<size_t>(-1), mgr->m_selectedServiceKey);
            return 0;
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

// ----------------------------------------------------------------------------
// Flyout Window Procedure (Direct2D Paint, Input, DPI, UIA)
// ----------------------------------------------------------------------------

LRESULT CALLBACK TrayManager::FlyoutWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    TrayManager& mgr = TrayManager::Instance();

    switch (uMsg) {
    case WM_GETOBJECT: {
        if (static_cast<long>(lParam) == UiaRootObjectId && mgr.m_uiaRoot) {
            return UiaReturnRawElementProvider(hWnd, wParam, lParam, static_cast<IRawElementProviderSimple*>(mgr.m_uiaRoot));
        }
        break;
    }

    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        const auto pal = mgr.CurrentPalette();
        SetTextColor(hdc, pal.textPrimary.ToColorRef());
        SetBkColor(hdc, pal.surface.ToColorRef());
        return reinterpret_cast<LRESULT>(mgr.m_hSearchBgBrush ? mgr.m_hSearchBgBrush : GetStockObject(BLACK_BRUSH));
    }

    case WM_COMMAND: {
        if (LOWORD(wParam) == SEARCH_EDIT_ID && HIWORD(wParam) == EN_CHANGE && !mgr.m_updatingSearchText) {
            wchar_t buf[512]{};
            GetWindowTextW(mgr.m_hSearchEdit, buf, 512);
            mgr.ActiveSearchQuery() = buf;
            mgr.m_scene.scrollYDip = 0.0f;
            mgr.m_nav.CurrentMutable().focusIndex = -1;
            mgr.UpdateFlyoutLayout(true);
            mgr.RequestPaint();
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        const auto pal = mgr.CurrentPalette();
        if (ID2D1RenderTarget* rt = mgr.m_renderer.BeginFrame(pal.background)) {
            PortPeekUi::DrawScene(mgr.m_renderer, rt, pal, mgr.m_scene,
                                  static_cast<float>(mgr.m_animPanelX.current),
                                  static_cast<float>(mgr.m_animPanelAlpha.current));
            if (!mgr.m_renderer.EndFrame()) {
                // Target recreated after device loss; repaint once immediately.
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        }
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_TIMER: {
        if (wParam == ANIM_TIMER_ID) {
            mgr.StepAnimations();
        }
        return 0;
    }

    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam);
        if (newDpi > 0) {
            mgr.m_currentDpi = newDpi;
            if (mgr.m_hSearchEdit) {
                if (mgr.m_hSearchFont) DeleteObject(mgr.m_hSearchFont);
                mgr.m_hSearchFont = mgr.m_renderer.CreateMatchingGdiFont(PortPeekUi::TextRole::Body, newDpi);
                SendMessageW(mgr.m_hSearchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(mgr.m_hSearchFont), TRUE);
            }
            mgr.UpdateFlyoutLayout(true);
            mgr.RequestPaint();
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        if (mgr.m_scene.maxScrollYDip > 0.5f) {
            const short zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            const float step = (static_cast<float>(zDelta) / static_cast<float>(WHEEL_DELTA)) * 48.0f;
            const float next = std::max(0.0f, std::min(mgr.m_scene.maxScrollYDip, mgr.m_scene.scrollYDip - step));
            if (std::fabs(next - mgr.m_scene.scrollYDip) > 0.1f) {
                mgr.m_scene.scrollYDip = next;
                mgr.RequestPaint();
            }
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (mgr.m_draggingHeader && mgr.m_anchorMode == PortPeekCore::AnchorMode::RememberPosition) {
            POINT cur{};
            GetCursorPos(&cur);
            const int nx = mgr.m_dragStartWinRect.left + (cur.x - mgr.m_dragStartCursor.x);
            const int ny = mgr.m_dragStartWinRect.top + (cur.y - mgr.m_dragStartCursor.y);
            SetWindowPos(hWnd, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            return 0;
        }
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_currentDpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_currentDpi);
        if (!mgr.m_isMouseTracking) {
            TRACKMOUSEEVENT tme = { sizeof(tme) };
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hWnd;
            TrackMouseEvent(&tme);
            mgr.m_isMouseTracking = true;
        }

        int hBtn = -1;
        for (size_t i = 0; i < mgr.m_scene.header.buttons.size(); ++i) {
            if (mgr.m_scene.header.buttons[i].rect.Contains(mx, my)) { hBtn = static_cast<int>(i); break; }
        }
        int hFoot = -1;
        if (mgr.m_scene.footer.visible) {
            if (mgr.m_scene.footer.leftRect.Contains(mx, my)) hFoot = 0;
            else if (mgr.m_scene.footer.rightRect.Contains(mx, my)) hFoot = 1;
        }
        int hNode = -1;
        bool hMore = false;
        if (hBtn < 0 && hFoot < 0 && my >= mgr.m_scene.scrollTopDip && my <= mgr.m_scene.scrollBottomDip) {
            const float vy = my + mgr.m_scene.scrollYDip;
            for (int i = static_cast<int>(mgr.m_scene.nodes.size()) - 1; i >= 0; --i) {
                const auto& n = mgr.m_scene.nodes[i];
                if (n.rect.Contains(mx, vy)) {
                    hNode = i;
                    if (n.hasMoreButton && n.secondaryRect.Contains(mx, vy)) hMore = true;
                    break;
                }
            }
        }

        if (hBtn != mgr.m_scene.hoveredHeaderBtn || hFoot != mgr.m_scene.hoveredFooterSide ||
            hNode != mgr.m_scene.hoveredIndex || hMore != mgr.m_scene.hoveredMoreButton) {
            mgr.m_scene.hoveredHeaderBtn = hBtn;
            mgr.m_scene.hoveredFooterSide = hFoot;
            mgr.m_scene.hoveredIndex = hNode;
            mgr.m_scene.hoveredMoreButton = hMore;
            mgr.UpdateHoverTooltip(hNode, hBtn);
            mgr.RequestPaint();
        }
        const bool clickable = hBtn >= 0 || hFoot >= 0 || (hNode >= 0 && mgr.m_scene.nodes[hNode].focusable && mgr.m_scene.nodes[hNode].enabled);
        SetCursor(LoadCursor(nullptr, clickable ? IDC_HAND : IDC_ARROW));
        return 0;
    }

    case WM_MOUSELEAVE:
        mgr.m_isMouseTracking = false;
        mgr.m_scene.hoveredIndex = -1;
        mgr.m_scene.hoveredMoreButton = false;
        mgr.m_scene.hoveredHeaderBtn = -1;
        mgr.m_scene.hoveredFooterSide = -1;
        mgr.m_scene.hasTooltip = false;
        mgr.m_scene.tooltipText.clear();
        mgr.m_lastTooltipText.clear();
        mgr.RequestPaint();
        return 0;

    case WM_LBUTTONDOWN: {
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_currentDpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_currentDpi);
        mgr.m_showFocusRing = false;
        mgr.m_pressedNodeIndex = -1;
        mgr.m_pressedMoreButton = false;
        mgr.m_pressedServiceKey.clear();
        mgr.m_draggingHeader = false;

        if (mgr.m_anchorMode == PortPeekCore::AnchorMode::RememberPosition && my < mgr.m_scene.headerBottomDip) {
            bool overHeaderBtn = false;
            for (const auto& btn : mgr.m_scene.header.buttons) {
                if (btn.rect.Contains(mx, my)) { overHeaderBtn = true; break; }
            }
            if (!overHeaderBtn) {
                mgr.m_draggingHeader = true;
                GetCursorPos(&mgr.m_dragStartCursor);
                GetWindowRect(hWnd, &mgr.m_dragStartWinRect);
                SetCapture(hWnd);
                return 0;
            }
        }

        if (mgr.m_scene.hasSearchBar && mgr.m_scene.searchRect.Contains(mx, my) && mgr.m_hSearchEdit) {
            SetFocus(mgr.m_hSearchEdit);
            return 0;
        }
        if (my >= mgr.m_scene.scrollTopDip && my <= mgr.m_scene.scrollBottomDip) {
            const float vy = my + mgr.m_scene.scrollYDip;
            for (int i = static_cast<int>(mgr.m_scene.nodes.size()) - 1; i >= 0; --i) {
                const auto& n = mgr.m_scene.nodes[i];
                if (n.rect.Contains(mx, vy) && n.focusable && n.enabled) {
                    mgr.m_pressedNodeIndex = i;
                    mgr.m_pressedMoreButton = n.hasMoreButton && n.secondaryRect.Contains(mx, vy);
                    mgr.m_pressedServiceKey = n.serviceKey;
                    mgr.m_scene.pressedIndex = i;
                    mgr.RequestPaint();
                    break;
                }
            }
        }
        SetCapture(hWnd);
        return 0;
    }

    case WM_LBUTTONUP: {
        ReleaseCapture();
        if (mgr.m_draggingHeader) {
            mgr.m_draggingHeader = false;
            mgr.SaveCurrentRememberedPosition();
            return 0;
        }
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_currentDpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_currentDpi);
        mgr.m_scene.pressedIndex = -1;

        for (const auto& btn : mgr.m_scene.header.buttons) {
            if (btn.rect.Contains(mx, my)) { mgr.DispatchSceneCommand(btn); return 0; }
        }
        if (mgr.m_scene.footer.visible) {
            if (mgr.m_scene.footer.leftRect.Contains(mx, my)) { mgr.ExecuteFooterSide(0); return 0; }
            if (mgr.m_scene.footer.rightRect.Contains(mx, my)) { mgr.ExecuteFooterSide(1); return 0; }
        }
        if (mgr.m_pressedNodeIndex >= 0 && static_cast<size_t>(mgr.m_pressedNodeIndex) < mgr.m_scene.nodes.size()) {
            const float vy = my + mgr.m_scene.scrollYDip;
            const auto nodeCopy = mgr.m_scene.nodes[mgr.m_pressedNodeIndex];
            if (nodeCopy.rect.Contains(mx, vy)) {
                if (mgr.m_pressedMoreButton && nodeCopy.hasMoreButton && nodeCopy.secondaryRect.Contains(mx, vy)) {
                    mgr.NavigateTo(PanelId::ContextualActions, nodeCopy.serviceKey);
                } else {
                    if (!nodeCopy.serviceKey.empty()) mgr.SelectServiceByKey(nodeCopy.serviceKey);
                    mgr.DispatchSceneCommand(nodeCopy, mx);
                }
            }
        }
        mgr.m_pressedNodeIndex = -1;
        mgr.RequestPaint();
        return 0;
    }

    case WM_RBUTTONUP: {
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_currentDpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_currentDpi);
        if (my >= mgr.m_scene.scrollTopDip && my <= mgr.m_scene.scrollBottomDip) {
            const float vy = my + mgr.m_scene.scrollYDip;
            for (const auto& n : mgr.m_scene.nodes) {
                if (n.rect.Contains(mx, vy) && !n.serviceKey.empty()) {
                    mgr.SelectServiceByKey(n.serviceKey);
                    mgr.NavigateTo(PanelId::ContextualActions, n.serviceKey);
                    return 0;
                }
            }
        }
        return 0;
    }

    case WM_ACTIVATE: {
        if (LOWORD(wParam) == WA_INACTIVE && !mgr.m_isClosing && !mgr.m_ignoreNextDeactivate) {
            if (GetTickCount64() - mgr.m_lastOpenTime > 120) {
                mgr.BeginCloseFlyout();
            }
        }
        return 0;
    }

    case WM_KEYDOWN: {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        switch (wParam) {
        case VK_ESCAPE: mgr.HandleEscape(); return 0;
        case VK_F5: mgr.RefreshPortsAndState(false); return 0;
        case VK_DOWN: mgr.MoveKeyboardFocus(1); return 0;
        case VK_UP: mgr.MoveKeyboardFocus(-1); return 0;
        case VK_TAB: mgr.MoveKeyboardFocus(shift ? -1 : 1); return 0;
        case VK_HOME: mgr.MoveKeyboardFocus(0, false, true); return 0;
        case VK_END: mgr.MoveKeyboardFocus(0, true, false); return 0;
        case VK_NEXT: mgr.MoveKeyboardFocus(5); return 0;
        case VK_PRIOR: mgr.MoveKeyboardFocus(-5); return 0;
        case VK_LEFT:
            if (mgr.m_nav.CurrentPanel() != PanelId::Main) { mgr.NavigateBack(); return 0; }
            break;
        case VK_RIGHT:
            if (!mgr.m_selectedServiceKey.empty() && mgr.m_nav.CurrentPanel() == PanelId::Main) {
                mgr.NavigateTo(PanelId::ServiceDetails, mgr.m_selectedServiceKey);
                return 0;
            }
            break;
        case VK_RETURN:
            if (ctrl && !mgr.m_selectedServiceKey.empty()) {
                mgr.DispatchActionId(ActionId::OpenWithBrowser, static_cast<size_t>(-1), mgr.m_selectedServiceKey);
                return 0;
            }
            if (mgr.m_scene.focusedIndex >= 0 && static_cast<size_t>(mgr.m_scene.focusedIndex) < mgr.m_scene.nodes.size()) {
                mgr.DispatchSceneCommand(mgr.m_scene.nodes[mgr.m_scene.focusedIndex]);
                return 0;
            }
            break;
        case 'F':
            if (ctrl && mgr.m_hSearchEdit && IsWindowVisible(mgr.m_hSearchEdit)) {
                SetFocus(mgr.m_hSearchEdit);
                SendMessageW(mgr.m_hSearchEdit, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        case 'K':
            if (ctrl && !mgr.m_selectedServiceKey.empty()) {
                mgr.NavigateTo(PanelId::ContextualActions, mgr.m_selectedServiceKey);
                return 0;
            }
            break;
        case 'I':
            if (ctrl && !mgr.m_selectedServiceKey.empty()) {
                mgr.NavigateTo(PanelId::ServiceDetails, mgr.m_selectedServiceKey);
                return 0;
            }
            break;
        case 'D':
            if (ctrl && !mgr.m_selectedServiceKey.empty()) {
                mgr.DispatchActionId(ActionId::TogglePin, static_cast<size_t>(-1), mgr.m_selectedServiceKey);
                return 0;
            }
            break;
        case 'C':
            if (ctrl && shift && !mgr.m_selectedServiceKey.empty()) {
                mgr.DispatchActionId(ActionId::CopyPort, static_cast<size_t>(-1), mgr.m_selectedServiceKey);
                return 0;
            }
            if (ctrl && !mgr.m_selectedServiceKey.empty()) {
                mgr.DispatchActionId(ActionId::CopyUrl, static_cast<size_t>(-1), mgr.m_selectedServiceKey);
                return 0;
            }
            break;
        default: break;
        }
        break;
    }

    default:
        break;
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

// ----------------------------------------------------------------------------
// Hidden Tray Message Window Procedure
// ----------------------------------------------------------------------------

LRESULT CALLBACK TrayManager::WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    TrayManager& mgr = TrayManager::Instance();

    if (uMsg != 0 && uMsg == mgr.m_wmTaskbarCreated) {
        mgr.AddTrayIcon();
        return 0;
    }
    if (uMsg != 0 && uMsg == mgr.m_wmShowPortPeek) {
        mgr.ShowFlyout(0, 0, InvocationKind::KeyboardHotkey, true);
        return 0;
    }
    if (uMsg == WM_APP_STOP_RESULT) { mgr.OnStopWorkerComplete(); return 0; }
    if (uMsg == WM_APP_DISCOVERY)   { mgr.OnDiscoveryUpdate(); return 0; }

    switch (uMsg) {
    case WM_TIMER:
        if (wParam == TRAY_RETRY_TIMER_ID) mgr.AddTrayIcon();
        else if (wParam == REFRESH_FEEDBACK_TIMER_ID) {
            KillTimer(hWnd, REFRESH_FEEDBACK_TIMER_ID);
            mgr.m_justRefreshed = false;
        }
        return 0;

    case WM_HOTKEY:
        if (wParam == GLOBAL_HOTKEY_ID) {
            POINT pt{};
            GetCursorPos(&pt);
            mgr.ShowFlyout(pt.x, pt.y, InvocationKind::KeyboardHotkey);
        } else if (wParam == GLOBAL_HOTKEY_CANVAS_ID) {
            const int themeMode = (mgr.m_themePref == ThemePreference::FollowWindows) ? -1 : (mgr.m_themePref == ThemePreference::Dark ? 1 : 0);
            auto& ch = MobileCanvas::CanvasProcessHost::Instance();
            if (ch.IsRunning()) {
                ch.Close();
            } else {
                std::vector<PortPeekCore::CanvasServiceCandidate> candidates;
                if (mgr.m_discoveryError.empty()) {
                    for (const auto& row : mgr.m_activeMenuPorts) {
                        if (row.webUrl.empty()) continue;
                        const auto* obs = mgr.m_currentSnapshot ? mgr.m_currentSnapshot->FindService(row.serviceKey) : nullptr;
                        if (obs && !PortPeekCore::IsServiceEligibleForCanvas(*obs)) continue;
                        PortPeekCore::CanvasServiceCandidate c;
                        c.serviceKey = row.serviceKey;
                        c.displayName = !row.customAlias.empty() ? row.customAlias : (!row.projectName.empty() ? row.projectName : row.processName);
                        c.url = row.webUrl;
                        c.secondaryText = row.framework.empty() ? row.processName : (row.framework + L" \u00B7 " + row.processName);
                        c.port = row.port;
                        c.isDevServer = row.isDevServer;
                        c.isWebEligible = true;
                        c.isVerifiedHttp = obs && (obs->protocol.status == PortPeekCore::ProtocolVerification::HttpConfirmed ||
                                                   obs->protocol.status == PortPeekCore::ProtocolVerification::HttpsConfirmed);
                        candidates.push_back(std::move(c));
                    }
                }
                ch.OpenWithServices(candidates, L"", L"", themeMode);
            }
        }
        return 0;

    case WM_TRAYICON: {
        const UINT eventMsg = LOWORD(lParam);
        switch (eventMsg) {
        case NIN_BALLOONUSERCLICK:
            mgr.OpenNotificationReview();
            break;
        case WM_CONTEXTMENU:
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_LBUTTONUP:
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(wParam);
            int y = GET_Y_LPARAM(wParam);
            if (x == 0 && y == 0) {
                POINT pt{};
                GetCursorPos(&pt);
                x = pt.x;
                y = pt.y;
            }
            const auto kind = (eventMsg == NIN_KEYSELECT) ? InvocationKind::KeyboardHotkey : InvocationKind::MouseTrayIcon;
            mgr.ShowFlyout(x, y, kind);
            break;
        }
        default: break;
        }
        return 0;
    }

    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        ThemeManager::Instance().OnThemeChanged(hWnd);
        MobileCanvas::CanvasProcessHost::Instance().NotifyThemeChanged(
            mgr.m_themePref == ThemePreference::FollowWindows ? -1 : (mgr.m_themePref == ThemePreference::Dark ? 1 : 0));
        if (mgr.m_hFlyoutWnd) {
            mgr.ApplyFlyoutDwmAndTheme();
            mgr.RequestPaint();
        }
        return 0;

    case WM_DISPLAYCHANGE:
        if (mgr.m_hFlyoutWnd && IsWindowVisible(mgr.m_hFlyoutWnd)) {
            mgr.m_currentDpi = mgr.m_placement.GetAnchorDpi();
            mgr.UpdateFlyoutLayout(true);
            mgr.RequestPaint();
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }
}

void TrayManager::HandleAliasMutationRefresh() {
    AliasManager::Reload();
    if (m_discovery) {
        m_discovery->Coordinator().Refresh();
    }
    UpdateFlyoutLayout(true);
    RequestPaint();
}

namespace {

struct AliasDlgState {
    HWND hPort = nullptr;
    HWND hName = nullptr;
    HWND hScope = nullptr;
    HWND hStatus = nullptr;
    HFONT hFont = nullptr;
    bool isEdit = false;
    bool done = false;
    bool mutated = false;
    std::wstring workspaceFolder;
    AliasManager::FileStamp expectedUserStamp;
    AliasManager::FileStamp expectedWsStamp;
    TrayManager* mgr = nullptr;
    std::wstring feedbackMsg;
};

constexpr int IDC_ALIAS_PORT   = 3101;
constexpr int IDC_ALIAS_NAME   = 3102;
constexpr int IDC_ALIAS_SCOPE  = 3103;
constexpr int IDC_ALIAS_SAVE   = 3104;
constexpr int IDC_ALIAS_CANCEL = 3105;
constexpr int IDC_ALIAS_REMOVE = 3106;
constexpr int IDC_ALIAS_STATUS = 3107;

std::wstring GetDlgCtrlText(HWND hCtrl) {
    if (!hCtrl) return L"";
    const int len = GetWindowTextLengthW(hCtrl);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    GetWindowTextW(hCtrl, &out[0], len + 1);
    return out;
}

LRESULT CALLBACK AliasDialogProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<AliasDlgState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (uMsg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = reinterpret_cast<AliasDlgState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hWnd, uMsg, wParam, lParam);

    switch (uMsg) {
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        if (id == IDC_ALIAS_CANCEL || id == IDCANCEL) {
            st->done = true;
            DestroyWindow(hWnd);
            return 0;
        }
        if (id == IDC_ALIAS_SAVE || id == IDOK) {
            const std::wstring portStr = GetDlgCtrlText(st->hPort);
            const std::wstring nameStr = GetDlgCtrlText(st->hName);
            const int portInt = _wtoi(portStr.c_str());
            if (portInt < 1 || portInt > 65535) {
                SetWindowTextW(st->hStatus, L"Port must be between 1 and 65535.");
                SetFocus(st->hPort);
                return 0;
            }
            const LRESULT sel = SendMessageW(st->hScope, CB_GETCURSEL, 0, 0);
            const bool useWs = (sel == 0 && !st->workspaceFolder.empty());
            const auto scope = useWs
                ? PortPeekCore::AliasSourceKind::Workspace
                : PortPeekCore::AliasSourceKind::User;
            const auto* stamp = useWs ? &st->expectedWsStamp : &st->expectedUserStamp;
            const auto res = AliasManager::SaveAliasPersistent(
                static_cast<uint16_t>(portInt), nameStr, scope,
                useWs ? st->workspaceFolder : L"", stamp);
            if (res.Ok()) {
                st->mutated = true;
                st->feedbackMsg = L"Saved alias for :" + std::to_wstring(portInt);
                st->done = true;
                DestroyWindow(hWnd);
            } else {
                SetWindowTextW(st->hStatus, res.message.c_str());
                if (res.status == AliasManager::AliasWriteStatus::ManualEditRequired && !res.targetPath.empty()) {
                    ToolchainRadar::RevealInExplorer(res.targetPath);
                }
            }
            return 0;
        }
        if (id == IDC_ALIAS_REMOVE) {
            const std::wstring portStr = GetDlgCtrlText(st->hPort);
            const int portInt = _wtoi(portStr.c_str());
            if (portInt < 1 || portInt > 65535) {
                SetWindowTextW(st->hStatus, L"Enter a valid port to remove.");
                return 0;
            }
            const LRESULT sel = SendMessageW(st->hScope, CB_GETCURSEL, 0, 0);
            const bool useWs = (sel == 0 && !st->workspaceFolder.empty());
            const auto scope = useWs
                ? PortPeekCore::AliasSourceKind::Workspace
                : PortPeekCore::AliasSourceKind::User;
            const auto* stamp = useWs ? &st->expectedWsStamp : &st->expectedUserStamp;
            const auto res = AliasManager::RemoveAliasPersistent(
                static_cast<uint16_t>(portInt), scope,
                useWs ? st->workspaceFolder : L"", stamp);
            if (res.Ok()) {
                st->mutated = true;
                st->feedbackMsg = L"Removed alias for :" + std::to_wstring(portInt);
                st->done = true;
                DestroyWindow(hWnd);
            } else {
                SetWindowTextW(st->hStatus, res.message.c_str());
            }
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hWnd);
        return 0;
    default:
        return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }
}

} // namespace

bool TrayManager::OpenAliasEditorDialog(uint16_t initialPort,
                                        const std::wstring& initialName,
                                        bool isEdit,
                                        bool preferWorkspace,
                                        const std::wstring& workspaceFolder) {
    m_aliasEditorIsEdit = isEdit;
    m_aliasEditorPortText = initialPort > 0 ? std::to_wstring(initialPort) : L"";
    m_aliasEditorNameText = initialName;
    m_aliasEditorWorkspaceFolder = workspaceFolder;
    m_aliasEditorScopeWorkspace = preferWorkspace && !workspaceFolder.empty();
    m_aliasEditorError.clear();

    const wchar_t* dlgClass = L"PortPeek_AliasEditor_Dialog";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = AliasDialogProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = dlgClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        registered = (RegisterClassExW(&wc) != 0);
    }

    AliasDlgState st;
    st.isEdit = isEdit;
    st.workspaceFolder = workspaceFolder;
    st.expectedUserStamp = AliasManager::GetFileStamp(AliasManager::GetUserConfigPath());
    if (!workspaceFolder.empty()) {
        st.expectedWsStamp = AliasManager::GetFileStamp(AliasManager::GetWorkspaceConfigPath(workspaceFolder));
    }
    st.mgr = this;
    st.hFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    const int dlgW = 380;
    const int dlgH = 268;
    const int sx = GetSystemMetrics(SM_CXSCREEN);
    const int sy = GetSystemMetrics(SM_CYSCREEN);

    const bool prevIgnore = m_ignoreNextDeactivate;
    m_ignoreNextDeactivate = true;

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        dlgClass, isEdit ? L"Edit Port Alias" : L"Add Port Alias",
        WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        (sx - dlgW) / 2, (sy - dlgH) / 2, dlgW, dlgH,
        m_hFlyoutWnd, nullptr, m_hInstance, &st);

    if (!hDlg) {
        m_ignoreNextDeactivate = prevIgnore;
        if (st.hFont) DeleteObject(st.hFont);
        ShowFeedback(FeedbackTone::Error, L"Could not open alias editor");
        return false;
    }

    auto makeCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                        int x, int y, int w, int h, int id) -> HWND {
        HWND hc = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                  x, y, w, h, hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  m_hInstance, nullptr);
        if (hc && st.hFont) SendMessageW(hc, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);
        return hc;
    };

    makeCtrl(L"STATIC", L"Port (1-65535):", 0, 16, 16, 120, 20, 0);
    st.hPort = makeCtrl(L"EDIT", m_aliasEditorPortText.c_str(), WS_BORDER | WS_TABSTOP | ES_NUMBER,
                        16, 36, 330, 24, IDC_ALIAS_PORT);

    makeCtrl(L"STATIC", L"Alias name:", 0, 16, 68, 120, 20, 0);
    st.hName = makeCtrl(L"EDIT", m_aliasEditorNameText.c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                        16, 88, 330, 24, IDC_ALIAS_NAME);

    makeCtrl(L"STATIC", L"Scope:", 0, 16, 120, 120, 20, 0);
    st.hScope = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                         16, 140, 330, 90, IDC_ALIAS_SCOPE);
    if (!workspaceFolder.empty()) {
        SendMessageW(st.hScope, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"This workspace (portpeek.json)"));
        SendMessageW(st.hScope, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"This computer (~/.portpeek.json)"));
        SendMessageW(st.hScope, CB_SETCURSEL, preferWorkspace ? 0 : 1, 0);
    } else {
        SendMessageW(st.hScope, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"This computer (~/.portpeek.json)"));
        SendMessageW(st.hScope, CB_SETCURSEL, 0, 0);
    }

    st.hStatus = makeCtrl(L"STATIC", L"", 0, 16, 170, 330, 22, IDC_ALIAS_STATUS);

    if (isEdit) {
        makeCtrl(L"BUTTON", L"Remove", WS_TABSTOP | BS_PUSHBUTTON, 16, 196, 86, 28, IDC_ALIAS_REMOVE);
    }
    makeCtrl(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, 176, 196, 82, 28, IDC_ALIAS_SAVE);
    makeCtrl(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 264, 196, 82, 28, IDC_ALIAS_CANCEL);

    if (initialPort > 0) SetFocus(st.hName);
    else SetFocus(st.hPort);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (st.hFont) DeleteObject(st.hFont);
    m_ignoreNextDeactivate = prevIgnore;

    if (st.mutated) {
        HandleAliasMutationRefresh();
        ShowFeedback(FeedbackTone::Success, st.feedbackMsg);
    }
    return st.mutated;
}

// ============================================================================
// Batch 6.5 Native Modal Dialogs (Free Port, Watch Create, Exclusions, Shortcut)
// ============================================================================

namespace {

void ApplyDialogTheme(HWND hDlg, bool isDark) {
    BOOL dark = isDark ? TRUE : FALSE;
    DwmSetWindowAttribute(hDlg, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(hDlg, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
}

HFONT CreateDialogFont() {
    return CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

void RunModalDialogLoop(HWND hDlg, bool& done) {
    MSG msg{};
    while (!done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

// --- Free Port Input Dialog ---
struct FreePortDlgState {
    bool done = false;
    bool accepted = false;
    uint16_t port = 0;
    HWND hPort = nullptr;
    HWND hStatus = nullptr;
};
constexpr int IDC_FP_PORT   = 3201;
constexpr int IDC_FP_CHECK  = 3202;
constexpr int IDC_FP_CANCEL = 3203;
constexpr int IDC_FP_STATUS = 3204;

LRESULT CALLBACK FreePortDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<FreePortDlgState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (uMsg == WM_NCCREATE) {
        st = reinterpret_cast<FreePortDlgState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    if (uMsg == WM_COMMAND) {
        const int id = LOWORD(wParam);
        if (id == IDC_FP_CANCEL || id == IDCANCEL) { st->done = true; DestroyWindow(hWnd); return 0; }
        if (id == IDC_FP_CHECK || id == IDOK) {
            const std::wstring s = GetDlgCtrlText(st->hPort);
            bool allDigits = !s.empty() && s.size() <= 5;
            for (wchar_t c : s) { if (!iswdigit(c)) { allDigits = false; break; } }
            const int v = allDigits ? _wtoi(s.c_str()) : 0;
            if (!allDigits || v < 1 || v > 65535) {
                SetWindowTextW(st->hStatus, L"Enter a valid port number (1\u201365535).");
                SetFocus(st->hPort);
                return 0;
            }
            st->port = static_cast<uint16_t>(v);
            st->accepted = true;
            st->done = true;
            DestroyWindow(hWnd);
            return 0;
        }
    } else if (uMsg == WM_CLOSE) {
        st->done = true;
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

// --- Create Watch Dialog ---
struct WatchDlgState {
    bool done = false;
    bool accepted = false;
    uint16_t port = 0;
    bool isUdp = false;
    PortPeekCore::WatchEventKind event = PortPeekCore::WatchEventKind::BecomesAvailable;
    bool oneTime = false;
    PortPeekCore::PortWatchManager* mgr = nullptr;
    HWND hPort = nullptr;
    HWND hProto = nullptr;
    HWND hEvent = nullptr;
    HWND hOneTime = nullptr;
    HWND hStatus = nullptr;
};
constexpr int IDC_W_PORT    = 3301;
constexpr int IDC_W_PROTO   = 3302;
constexpr int IDC_W_EVENT   = 3303;
constexpr int IDC_W_ONETIME = 3304;
constexpr int IDC_W_CREATE  = 3305;
constexpr int IDC_W_CANCEL  = 3306;
constexpr int IDC_W_STATUS  = 3307;

LRESULT CALLBACK WatchDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<WatchDlgState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (uMsg == WM_NCCREATE) {
        st = reinterpret_cast<WatchDlgState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    if (uMsg == WM_COMMAND) {
        const int id = LOWORD(wParam);
        if (id == IDC_W_CANCEL || id == IDCANCEL) { st->done = true; DestroyWindow(hWnd); return 0; }
        if (id == IDC_W_CREATE || id == IDOK) {
            const std::wstring s = GetDlgCtrlText(st->hPort);
            bool allDigits = !s.empty() && s.size() <= 5;
            for (wchar_t c : s) { if (!iswdigit(c)) { allDigits = false; break; } }
            const int v = allDigits ? _wtoi(s.c_str()) : 0;
            if (!allDigits || v < 1 || v > 65535) {
                SetWindowTextW(st->hStatus, L"Enter a valid port (1\u201365535).");
                SetFocus(st->hPort);
                return 0;
            }
            const bool udp = (SendMessageW(st->hProto, CB_GETCURSEL, 0, 0) == 1);
            const int evSel = static_cast<int>(SendMessageW(st->hEvent, CB_GETCURSEL, 0, 0));
            const auto ev = static_cast<PortPeekCore::WatchEventKind>(std::max(0, std::min(2, evSel)));
            if (st->mgr && st->mgr->HasWatch(static_cast<uint16_t>(v), udp, ev)) {
                SetWindowTextW(st->hStatus, L"A watch with this port, protocol, and event already exists.");
                return 0;
            }
            st->port = static_cast<uint16_t>(v);
            st->isUdp = udp;
            st->event = ev;
            st->oneTime = (SendMessageW(st->hOneTime, BM_GETCHECK, 0, 0) == BST_CHECKED);
            st->accepted = true;
            st->done = true;
            DestroyWindow(hWnd);
            return 0;
        }
    } else if (uMsg == WM_CLOSE) {
        st->done = true;
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

// --- Add Exclusion Dialog ---
struct ExclusionDlgState {
    bool done = false;
    bool accepted = false;
    PortPeekCore::ExclusionKind kind = PortPeekCore::ExclusionKind::Application;
    std::vector<PortPeekCore::ExclusionRule>* existing = nullptr;
    PortPeekCore::ExclusionRule rule;
    HWND hInput = nullptr;
    HWND hStatus = nullptr;
};
constexpr int IDC_EX_INPUT  = 3401;
constexpr int IDC_EX_ADD    = 3402;
constexpr int IDC_EX_CANCEL = 3403;
constexpr int IDC_EX_STATUS = 3404;

LRESULT CALLBACK ExclusionDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ExclusionDlgState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (uMsg == WM_NCCREATE) {
        st = reinterpret_cast<ExclusionDlgState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    if (uMsg == WM_COMMAND) {
        const int id = LOWORD(wParam);
        if (id == IDC_EX_CANCEL || id == IDCANCEL) { st->done = true; DestroyWindow(hWnd); return 0; }
        if (id == IDC_EX_ADD || id == IDOK) {
            const std::wstring s = GetDlgCtrlText(st->hInput);
            PortPeekCore::ExclusionRule candidate;
            candidate.kind = st->kind;
            if (st->kind == PortPeekCore::ExclusionKind::Port) {
                bool allDigits = !s.empty() && s.size() <= 5;
                for (wchar_t c : s) { if (!iswdigit(c)) { allDigits = false; break; } }
                const int v = allDigits ? _wtoi(s.c_str()) : 0;
                if (!allDigits || v < 1 || v > 65535) {
                    SetWindowTextW(st->hStatus, L"Enter a valid port number (1\u201365535).");
                    SetFocus(st->hInput);
                    return 0;
                }
                candidate.port = static_cast<uint16_t>(v);
            } else {
                candidate.appName = s;
            }
            if (st->existing) {
                std::vector<PortPeekCore::ExclusionRule> testCopy = *st->existing;
                std::wstring err;
                if (!PortPeekCore::AddExclusionRule(testCopy, candidate, err)) {
                    SetWindowTextW(st->hStatus, err.c_str());
                    SetFocus(st->hInput);
                    return 0;
                }
            }
            st->rule = candidate;
            st->accepted = true;
            st->done = true;
            DestroyWindow(hWnd);
            return 0;
        }
    } else if (uMsg == WM_CLOSE) {
        st->done = true;
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

// --- Shortcut Capture Dialog (no invasive keyboard hooks!) ---
struct ShortcutDlgState {
    bool done = false;
    bool accepted = false;
    bool isCanvas = false;
    PortPeekCore::ShortcutBinding captured;
    PortPeekCore::ShortcutBinding other;
    HWND hCapture = nullptr;
    HWND hStatus = nullptr;
};
constexpr int IDC_SC_CAPTURE = 3501;
constexpr int IDC_SC_CLEAR   = 3502;
constexpr int IDC_SC_SAVE    = 3503;
constexpr int IDC_SC_CANCEL  = 3504;
constexpr int IDC_SC_STATUS  = 3505;

LRESULT CALLBACK ShortcutCaptureSubclass(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
                                         UINT_PTR, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<ShortcutDlgState*>(dwRefData);
    if ((uMsg == WM_KEYDOWN || uMsg == WM_SYSKEYDOWN) && st) {
        const UINT vk = static_cast<UINT>(wParam);
        if (vk == VK_ESCAPE) {
            PostMessageW(GetParent(hWnd), WM_COMMAND, IDC_SC_CANCEL, 0);
            return 0;
        }
        // Ignore pure modifier presses while holding down chords.
        if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU ||
            vk == VK_LWIN || vk == VK_RWIN || vk == VK_LCONTROL || vk == VK_RCONTROL ||
            vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LMENU || vk == VK_RMENU) {
            return 0;
        }
        uint32_t mods = 0;
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= PortPeekCore::kModCtrl;
        if (GetKeyState(VK_MENU) & 0x8000)    mods |= PortPeekCore::kModAlt;
        if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= PortPeekCore::kModShift;
        if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) mods |= PortPeekCore::kModWin;

        PortPeekCore::ShortcutBinding cand;
        cand.modifiers = mods;
        cand.vk = vk;
        cand.enabled = true;
        std::wstring reason;
        if (!PortPeekCore::ValidateShortcutBinding(cand, reason)) {
            SetWindowTextW(st->hStatus, reason.c_str());
        } else {
            st->captured = cand;
            SetWindowTextW(hWnd, PortPeekCore::FormatShortcutBinding(cand).c_str());
            SetWindowTextW(st->hStatus, L"Press Save to apply this shortcut.");
        }
        return 0;
    }
    if (uMsg == WM_CHAR || uMsg == WM_SYSCHAR) return 0;
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK ShortcutDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ShortcutDlgState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (uMsg == WM_NCCREATE) {
        st = reinterpret_cast<ShortcutDlgState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    if (uMsg == WM_COMMAND) {
        const int id = LOWORD(wParam);
        if (id == IDC_SC_CANCEL || id == IDCANCEL) { st->done = true; DestroyWindow(hWnd); return 0; }
        if (id == IDC_SC_CLEAR) {
            st->captured.enabled = false;
            SetWindowTextW(st->hCapture, L"Disabled");
            SetWindowTextW(st->hStatus, L"Shortcut will be disabled when saved.");
            return 0;
        }
        if (id == IDC_SC_SAVE || id == IDOK) {
            std::wstring err;
            const auto fly = st->isCanvas ? st->other : st->captured;
            const auto can = st->isCanvas ? st->captured : st->other;
            if (!PortPeekCore::ValidateShortcutPair(fly, can, err)) {
                SetWindowTextW(st->hStatus, err.c_str());
                return 0;
            }
            st->accepted = true;
            st->done = true;
            DestroyWindow(hWnd);
            return 0;
        }
    } else if (uMsg == WM_CLOSE) {
        st->done = true;
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

} // namespace

bool TrayManager::OpenFreePortInputDialog(uint16_t initialPort) {
    const wchar_t* cls = L"PortPeek_FreePort_Dialog";
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = FreePortDlgProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = cls;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        reg = (RegisterClassExW(&wc) != 0);
    }

    FreePortDlgState st;
    const int w = 340, h = 185;
    const int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    const bool prevIgnore = m_ignoreNextDeactivate;
    m_ignoreNextDeactivate = true;

    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls, L"Check Local Port",
                                WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                (sx - w) / 2, (sy - h) / 2, w, h,
                                m_hFlyoutWnd, nullptr, m_hInstance, &st);
    if (!hDlg) { m_ignoreNextDeactivate = prevIgnore; return false; }
    ApplyDialogTheme(hDlg, CurrentPalette().isDark);
    HFONT hf = CreateDialogFont();
    auto mk = [&](const wchar_t* c, const wchar_t* t, DWORD sty, int x, int y, int cw, int ch, int id) {
        HWND hc = CreateWindowExW(0, c, t, WS_CHILD | WS_VISIBLE | sty, x, y, cw, ch,
                                  hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInstance, nullptr);
        if (hc && hf) SendMessageW(hc, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
        return hc;
    };
    mk(L"STATIC", L"TCP port to check (1\u201365535):", 0, 16, 16, 290, 20, 0);
    const std::wstring initStr = initialPort > 0 ? std::to_wstring(initialPort) : L"";
    st.hPort = mk(L"EDIT", initStr.c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 16, 38, 290, 24, IDC_FP_PORT);
    st.hStatus = mk(L"STATIC", L"", 0, 16, 68, 290, 24, IDC_FP_STATUS);
    mk(L"BUTTON", L"Check", WS_TABSTOP | BS_DEFPUSHBUTTON, 134, 102, 82, 28, IDC_FP_CHECK);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 224, 102, 82, 28, IDC_FP_CANCEL);
    SetFocus(st.hPort);
    SendMessageW(st.hPort, EM_SETSEL, 0, -1);

    RunModalDialogLoop(hDlg, st.done);
    if (hf) DeleteObject(hf);
    m_ignoreNextDeactivate = prevIgnore;

    if (st.accepted) {
        PortPeekPlatform::Win32LocalPortBindChecker checker;
        std::wstring owner;
        for (const auto& r : m_activeMenuPorts) {
            if (r.port == st.port) {
                owner = !r.customAlias.empty() ? r.customAlias : (!r.projectName.empty() ? r.projectName : r.processName);
                break;
            }
        }
        m_freePortResult = PortPeekCore::QueryFreePort(st.port, L"127.0.0.1", checker, owner, 3, 32);
        UpdateFlyoutLayout(true);
        RequestPaint();
    }
    return st.accepted;
}

bool TrayManager::OpenCreateWatchDialog(uint16_t initialPort, bool initialUdp) {
    const wchar_t* cls = L"PortPeek_CreateWatch_Dialog";
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = WatchDlgProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = cls;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        reg = (RegisterClassExW(&wc) != 0);
    }

    WatchDlgState st;
    st.mgr = &m_watches;
    const int w = 380, h = 290;
    const int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    const bool prevIgnore = m_ignoreNextDeactivate;
    m_ignoreNextDeactivate = true;

    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls, L"Create Port Watch",
                                WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                (sx - w) / 2, (sy - h) / 2, w, h,
                                m_hFlyoutWnd, nullptr, m_hInstance, &st);
    if (!hDlg) { m_ignoreNextDeactivate = prevIgnore; return false; }
    ApplyDialogTheme(hDlg, CurrentPalette().isDark);
    HFONT hf = CreateDialogFont();
    auto mk = [&](const wchar_t* c, const wchar_t* t, DWORD sty, int x, int y, int cw, int ch, int id) {
        HWND hc = CreateWindowExW(0, c, t, WS_CHILD | WS_VISIBLE | sty, x, y, cw, ch,
                                  hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInstance, nullptr);
        if (hc && hf) SendMessageW(hc, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
        return hc;
    };

    mk(L"STATIC", L"Port (1\u201365535):", 0, 16, 14, 160, 20, 0);
    const std::wstring initStr = initialPort > 0 ? std::to_wstring(initialPort) : L"";
    st.hPort = mk(L"EDIT", initStr.c_str(), WS_BORDER | WS_TABSTOP | ES_NUMBER, 16, 34, 160, 24, IDC_W_PORT);

    mk(L"STATIC", L"Protocol:", 0, 192, 14, 150, 20, 0);
    st.hProto = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 192, 34, 154, 80, IDC_W_PROTO);
    SendMessageW(st.hProto, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"TCP"));
    SendMessageW(st.hProto, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"UDP"));
    SendMessageW(st.hProto, CB_SETCURSEL, initialUdp ? 1 : 0, 0);

    mk(L"STATIC", L"Notify when:", 0, 16, 70, 200, 20, 0);
    st.hEvent = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 16, 90, 330, 110, IDC_W_EVENT);
    SendMessageW(st.hEvent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Becomes occupied"));
    SendMessageW(st.hEvent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No listener observed (exits)"));
    SendMessageW(st.hEvent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Owner changes (PID / restart)"));
    SendMessageW(st.hEvent, CB_SETCURSEL, 1, 0);

    st.hOneTime = mk(L"BUTTON", L"One-time watch (expires after alert)", BS_AUTOCHECKBOX | WS_TABSTOP, 16, 128, 320, 22, IDC_W_ONETIME);
    st.hStatus = mk(L"STATIC", L"", 0, 16, 158, 330, 32, IDC_W_STATUS);
    mk(L"BUTTON", L"Create", WS_TABSTOP | BS_DEFPUSHBUTTON, 176, 202, 82, 28, IDC_W_CREATE);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 264, 202, 82, 28, IDC_W_CANCEL);
    SetFocus(st.hPort);

    RunModalDialogLoop(hDlg, st.done);
    if (hf) DeleteObject(hf);
    m_ignoreNextDeactivate = prevIgnore;

    if (st.accepted) {
        const auto id = m_watches.AddWatch(st.port, st.isUdp, st.event, st.oneTime);
        if (id > 0) {
            ConfigManager::SavePortWatchesRaw(m_watches.Serialize());
            ShowFeedback(FeedbackTone::Success,
                         std::wstring(st.isUdp ? L"Watching UDP :" : L"Watching TCP :") + std::to_wstring(st.port));
            if (m_nav.CurrentPanel() != PanelId::PortWatches) NavigateTo(PanelId::PortWatches);
            else { UpdateFlyoutLayout(true); RequestPaint(); }
        } else {
            ShowFeedback(FeedbackTone::Warning, L"Could not create watch (duplicate or limit reached)");
        }
    }
    return st.accepted;
}

bool TrayManager::OpenAddExclusionDialog(PortPeekCore::ExclusionKind kind) {
    const wchar_t* cls = L"PortPeek_Exclusion_Dialog";
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = ExclusionDlgProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = cls;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        reg = (RegisterClassExW(&wc) != 0);
    }

    ExclusionDlgState st;
    st.kind = kind;
    st.existing = &m_prefs.exclusions;
    const int w = 360, h = 205;
    const int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    const bool prevIgnore = m_ignoreNextDeactivate;
    m_ignoreNextDeactivate = true;

    const bool isPort = (kind == PortPeekCore::ExclusionKind::Port);
    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls,
                                isPort ? L"Add Port Exclusion" : L"Add Application Exclusion",
                                WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                (sx - w) / 2, (sy - h) / 2, w, h,
                                m_hFlyoutWnd, nullptr, m_hInstance, &st);
    if (!hDlg) { m_ignoreNextDeactivate = prevIgnore; return false; }
    ApplyDialogTheme(hDlg, CurrentPalette().isDark);
    HFONT hf = CreateDialogFont();
    auto mk = [&](const wchar_t* c, const wchar_t* t, DWORD sty, int x, int y, int cw, int ch, int id) {
        HWND hc = CreateWindowExW(0, c, t, WS_CHILD | WS_VISIBLE | sty, x, y, cw, ch,
                                  hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInstance, nullptr);
        if (hc && hf) SendMessageW(hc, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
        return hc;
    };

    mk(L"STATIC",
       isPort ? L"Port number to hide (1\u201365535):" : L"Executable name to hide (e.g. steam.exe):",
       0, 16, 16, 310, 20, 0);
    st.hInput = mk(L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | (isPort ? ES_NUMBER : 0),
                   16, 38, 310, 24, IDC_EX_INPUT);
    mk(L"STATIC", L"Presentation only \u2014 safety & port checks unaffected.", 0, 16, 68, 310, 18, 0);
    st.hStatus = mk(L"STATIC", L"", 0, 16, 88, 310, 22, IDC_EX_STATUS);
    mk(L"BUTTON", L"Add", WS_TABSTOP | BS_DEFPUSHBUTTON, 156, 118, 82, 28, IDC_EX_ADD);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 244, 118, 82, 28, IDC_EX_CANCEL);
    SetFocus(st.hInput);

    RunModalDialogLoop(hDlg, st.done);
    if (hf) DeleteObject(hf);
    m_ignoreNextDeactivate = prevIgnore;

    if (st.accepted) {
        std::wstring err;
        if (PortPeekCore::AddExclusionRule(m_prefs.exclusions, st.rule, err)) {
            ConfigManager::SaveUserPreferences(m_prefs);
            ShowFeedback(FeedbackTone::Success, isPort ? (L"Excluded :" + std::to_wstring(st.rule.port)) : (L"Excluded " + st.rule.appName));
            UpdateFlyoutLayout(true);
            RequestPaint();
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
    }
    return st.accepted;
}

bool TrayManager::OpenShortcutEditorDialog(bool isCanvas) {
    const wchar_t* cls = L"PortPeek_Shortcut_Dialog";
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = ShortcutDlgProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = cls;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        reg = (RegisterClassExW(&wc) != 0);
    }

    ShortcutDlgState st;
    st.isCanvas = isCanvas;
    st.captured = isCanvas ? m_prefs.canvasShortcut : m_prefs.flyoutShortcut;
    st.other = isCanvas ? m_prefs.flyoutShortcut : m_prefs.canvasShortcut;

    const int w = 380, h = 220;
    const int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    const bool prevIgnore = m_ignoreNextDeactivate;
    m_ignoreNextDeactivate = true;

    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls,
                                isCanvas ? L"Set Mobile Canvas Shortcut" : L"Set PortPeek Flyout Shortcut",
                                WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                (sx - w) / 2, (sy - h) / 2, w, h,
                                m_hFlyoutWnd, nullptr, m_hInstance, &st);
    if (!hDlg) { m_ignoreNextDeactivate = prevIgnore; return false; }
    ApplyDialogTheme(hDlg, CurrentPalette().isDark);
    HFONT hf = CreateDialogFont();
    auto mk = [&](const wchar_t* c, const wchar_t* t, DWORD sty, int x, int y, int cw, int ch, int id) {
        HWND hc = CreateWindowExW(0, c, t, WS_CHILD | WS_VISIBLE | sty, x, y, cw, ch,
                                  hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInstance, nullptr);
        if (hc && hf) SendMessageW(hc, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
        return hc;
    };

    mk(L"STATIC", L"Click the box and press your key combination (e.g. Win+Alt+P):", 0, 16, 16, 340, 20, 0);
    st.hCapture = mk(L"EDIT", PortPeekCore::FormatShortcutBinding(st.captured).c_str(),
                     WS_BORDER | WS_TABSTOP | ES_READONLY | ES_CENTER, 16, 40, 330, 28, IDC_SC_CAPTURE);
    SetWindowSubclass(st.hCapture, ShortcutCaptureSubclass, 1, reinterpret_cast<DWORD_PTR>(&st));
    st.hStatus = mk(L"STATIC", L"Press Escape to cancel.", 0, 16, 78, 330, 32, IDC_SC_STATUS);
    mk(L"BUTTON", L"Disable", WS_TABSTOP | BS_PUSHBUTTON, 16, 126, 82, 28, IDC_SC_CLEAR);
    mk(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, 176, 126, 82, 28, IDC_SC_SAVE);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 264, 126, 82, 28, IDC_SC_CANCEL);
    SetFocus(st.hCapture);

    RunModalDialogLoop(hDlg, st.done);
    if (st.hCapture) RemoveWindowSubclass(st.hCapture, ShortcutCaptureSubclass, 1);
    if (hf) DeleteObject(hf);
    m_ignoreNextDeactivate = prevIgnore;

    if (st.accepted) {
        std::wstring err;
        const auto nextFlyout = isCanvas ? m_prefs.flyoutShortcut : st.captured;
        const auto nextCanvas = isCanvas ? st.captured : m_prefs.canvasShortcut;
        if (ApplyShortcutBindings(nextFlyout, nextCanvas, true, err)) {
            ShowFeedback(FeedbackTone::Success,
                         std::wstring(isCanvas ? L"Canvas shortcut: " : L"Flyout shortcut: ") +
                         PortPeekCore::FormatShortcutBinding(st.captured));
        } else {
            ShowFeedback(FeedbackTone::Warning, err);
        }
        UpdateFlyoutLayout(true);
        RequestPaint();
    }
    return st.accepted;
}
