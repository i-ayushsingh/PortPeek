#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include <string>
#include <memory>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>

#include "ports.h"
#include "core/background_grouping.h"
#include "core/notification_policy.h"
#include "core/placement.h"
#include "core/search_and_actions.h"
#include "core/stop_executor.h"
#include "qrcode.h"
#include "app_discovery.h"
#include "canvas.h"
#include "radar.h"
#include "services/tray_discovery.h"
#include "shell/tray_placement.h"
#include "ui/components.h"
#include "ui/d2d_renderer.h"
#include "ui/flyout_presenter.h"
#include "core/dev_history.h"
#include "core/free_port.h"
#include "core/port_watch.h"
#include "core/user_preferences.h"
#include "ui/uia_provider.h"

// Worker-owned state shared with the UI thread by shared_ptr so a bounded
// shutdown join can never leave a thread dereferencing a destroyed TrayManager.
struct StopWorkerState {
    std::atomic<bool> cancel{ false };
    std::mutex mutex;
    std::vector<PortPeekCore::StopTarget> targets;
    PortPeekCore::StopMode mode = PortPeekCore::StopMode::Graceful;
    PortPeekCore::StopBatchResult result;
    bool hasResult = false;
    HWND notifyHwnd = nullptr;
};

class TrayManager {
public:
    static TrayManager& Instance();

    bool Initialize(HINSTANCE hInstance);
    void Shutdown();
    void EnableQaIsolatedMode(const std::wstring& windowClassSuffix);
    bool IsQaIsolatedMode() const { return m_qaIsolated; }

    HWND GetHwnd() const { return m_hWnd; }
    HWND GetFlyoutHwnd() const { return m_hFlyoutWnd; }

private:
    TrayManager() = default;
    ~TrayManager();

    TrayManager(const TrayManager&) = delete;
    TrayManager& operator=(const TrayManager&) = delete;

    static LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK FlyoutWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK SearchEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
                                                     UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    bool AddTrayIcon();
    void RemoveTrayIcon();
    void UpdateTooltip(const wchar_t* tip);
    void OnDiscoveryUpdate();
    void UpdateDiscoveryTooltip();

    // Flyout lifecycle & authoritative placement
    void ShowFlyout(int x, int y, PortPeekShell::InvocationKind kind, bool forceShow = false);
    void BeginCloseFlyout();
    void DestroyFlyoutNow();
    void ApplyFlyoutDwmAndTheme();
    void SyncSearchEditControl();
    void SyncSearchEditColors();
    void UpdateFlyoutLayout(bool keepAnchor = true);
    void ApplyWindowOpacity(BYTE alpha);
    void RequestPaint();

    // Animation tick (starts ONLY when an animation is active, stops when idle)
    void EnsureAnimationTimer();
    void StopAnimationTimerIfIdle();
    void StepAnimations();

    // Palette resolution (Follow Windows / Dark / Light + High Contrast)
    PortPeekUi::ColorPalette CurrentPalette() const;
    bool EffectiveDarkMode() const;

    // Navigation & selection
    void NavigateTo(PortPeekCore::PanelId nextPanel, const std::wstring& serviceKey = {});
    void NavigateBack();
    void HandleEscape();
    void MoveKeyboardFocus(int delta, bool jumpEnd = false, bool jumpHome = false);
    void EnsureFocusedVisible();
    void SelectServiceByKey(const std::wstring& key);
    void ShowFeedback(PortPeekCore::FeedbackTone tone, const std::wstring& msg, double durationMs = 2600.0);

    // Command dispatch (single path for mouse, keyboard, footer, context menu, UIA)
    void DispatchSceneCommand(const PortPeekUi::SceneNode& node, float clickXDip = -1.0f);
    void DispatchActionId(PortPeekCore::ActionId id, size_t portIndex, const std::wstring& serviceKey);
    void ExecuteFooterSide(int side);
    void UpdateHoverTooltip(int nodeIdx, int headerBtnIdx);
    void FetchServiceDescriptionsFor(const std::wstring& serviceKey);
    std::wstring& ActiveSearchQuery();
    const std::wstring& ActiveSearchQuery() const;
    void SaveCurrentRememberedPosition();

    // Existing authoritative Phase 2 & 3 workflows
    void PlayKillFeedbackSound();
    bool ShowToastNotification(const std::wstring& title, const std::wstring& msg,
                               const PortPeekCore::NotificationRecord& record);
    void MaybeShowNotification(const ListeningPort& port);
    void OpenNotificationReview();
    void ResolveNotificationReview(const PortPeekCore::DiscoverySnapshot& snapshot);
    void BeginStopPreview(bool bulk, size_t portIndex);
    void BeginStopExecution(PortPeekCore::StopMode mode);
    void StartStopWorker();
    void JoinStopThread();
    void OnStopWorkerComplete();
    void RefreshPortsAndState(bool verify, const std::wstring& serviceKey = {});
    std::wstring FirstWebUrl() const;
    std::wstring ActiveSelectedWebUrl() const;
    static DWORD WINAPI StopWorkerProc(LPVOID param);
    void RegisterGlobalHotkey();
    void UnregisterGlobalHotkey();

    HINSTANCE                   m_hInstance = nullptr;
    HWND                        m_hWnd = nullptr;
    HWND                        m_hFlyoutWnd = nullptr;
    HWND                        m_hSearchEdit = nullptr;
    HBRUSH                      m_hSearchBgBrush = nullptr;
    HFONT                       m_hSearchFont = nullptr;
    HICON                       m_hIcon = nullptr;
    UINT                        m_wmTaskbarCreated = 0;
    UINT                        m_wmShowPortPeek = 0;
    bool                        m_iconAdded = false;
    bool                        m_hotkeyRegistered = false;
    bool                        m_canvasHotkeyRegistered = false;
    bool                        m_updatingSearchText = false;
    bool                        m_isClosing = false;
    bool                        m_isMouseTracking = false;
    bool                        m_animTimerActive = false;
    UINT                        m_currentDpi = 96;

    // Rendering, placement & UIA
    PortPeekUi::D2DRenderer                 m_renderer;
    PortPeekShell::TrayPlacementController  m_placement;
    PortPeekCore::PlacementResult           m_lastPlacement;
    PortPeekUi::SceneModel                  m_scene;
    PortPeekUi::FlyoutUiaRootProvider*      m_uiaRoot = nullptr;
    std::wstring                            m_lastTooltipText;

    bool OpenAliasEditorDialog(uint16_t initialPort,
                               const std::wstring& initialName,
                               bool isEdit,
                               bool preferWorkspace,
                               const std::wstring& workspaceFolder);
    bool OpenFreePortInputDialog(uint16_t initialPort);
    bool OpenCreateWatchDialog(uint16_t initialPort, bool initialUdp);
    bool OpenAddExclusionDialog(PortPeekCore::ExclusionKind kind);
    bool OpenShortcutEditorDialog(bool isCanvas);
    bool ApplyShortcutBindings(const PortPeekCore::ShortcutBinding& nextFlyout,
                               const PortPeekCore::ShortcutBinding& nextCanvas,
                               bool persist,
                               std::wstring& outError);
    void ApplyRefreshIntervalsFromPrefs();
    bool EffectiveReducedMotion() const;
    void HandleAliasMutationRefresh();

    bool m_qaIsolated = false;
    std::wstring m_qaWindowSuffix;
    bool m_aliasEditorIsEdit = false;
    std::wstring m_aliasEditorPortText;
    std::wstring m_aliasEditorNameText;
    bool m_aliasEditorScopeWorkspace = false;
    std::wstring m_aliasEditorWorkspaceFolder;
    std::wstring m_aliasEditorError;

    PortPeekCore::UserPreferences           m_prefs;
    PortPeekCore::PortWatchManager          m_watches;
    PortPeekCore::DevHistoryStore           m_history;
    PortPeekCore::FreePortQueryResult       m_freePortResult;
    std::wstring                            m_editorTargetFolder;
    std::wstring                            m_shortcutConflictMessage;
    PortPeekCore::UserPreferences           m_pendingImportPrefs;
    std::wstring                            m_importPreviewError;
    std::vector<std::wstring>               m_importPreviewSummary;

    // Navigation, state & pinning
    PortPeekCore::NavigationStack           m_nav;
    PortPeekCore::PinStore                  m_pins;
    PortPeekCore::ThemePreference           m_themePref = PortPeekCore::ThemePreference::FollowWindows;
    PortPeekCore::AnchorMode                m_anchorMode = PortPeekCore::AnchorMode::Automatic;
    bool                                    m_hasRememberedPos = false;
    double                                  m_rememberedNormX = 0.0;
    double                                  m_rememberedNormY = 0.0;
    bool                                    m_backgroundExpanded = false;
    bool                                    m_hasBackgroundCategoryFilter = false;
    PortPeekCore::BackgroundCategory        m_activeBackgroundCategory = PortPeekCore::BackgroundCategory::WindowsServices;
    std::set<std::wstring>                  m_expandedGroupKeys;
    std::map<std::wstring, std::wstring>    m_serviceDescriptions;
    std::wstring                            m_backgroundSearchQuery;
    std::wstring                            m_searchQuery;
    std::wstring                            m_lastSearchPlaceholder;
    bool                                    m_draggingHeader = false;
    POINT                                   m_dragStartCursor{};
    RECT                                    m_dragStartWinRect{};
    std::wstring                            m_selectedServiceKey;
    std::wstring                            m_contextServiceKey;
    std::wstring                            m_detailsServiceKey;
    std::wstring                            m_verifyKey;
    std::wstring                            m_phoneServiceKey;
    std::wstring                            m_browserPickerKey;
    uint16_t                                m_browserPickerTargetPort = 0;
    uint16_t                                m_phoneTargetPort = 0;
    std::wstring                            m_phoneTargetName;
    std::wstring                            m_phoneTargetLanUrl;
    std::wstring                            m_phonePreferredAddress;
    PortPeekCore::LanShareEvaluation        m_lanEvaluation;
    QrCode::QrMatrix                        m_currentQr;
    bool                                    m_showFocusRing = false;
    bool                                    m_ignoreNextDeactivate = false;
    int                                     m_pressedNodeIndex = -1;
    bool                                    m_pressedMoreButton = false;
    std::wstring                            m_pressedServiceKey;
    PortPeekCore::InlineFeedback            m_feedback;

    // Interruptible elapsed-time animations
    PortPeekCore::AnimatedScalar            m_animOpacity;
    PortPeekCore::AnimatedScalar            m_animSlideY;
    PortPeekCore::AnimatedScalar            m_animPanelX;
    PortPeekCore::AnimatedScalar            m_animPanelAlpha;
    PortPeekCore::AnimatedScalar            m_animToggleAuto;
    PortPeekCore::AnimatedScalar            m_animToggleHotkey;
    PortPeekCore::AnimatedScalar            m_animToggleSound;
    double                                  m_openSlideStartDip = 0.0;

    // Phase 3 discovery
    std::unique_ptr<PortPeekPlatform::TrayDiscovery> m_discovery;
    std::shared_ptr<const PortPeekCore::DiscoverySnapshot> m_currentSnapshot;
    uint64_t m_discoveryGeneration = 0;
    uint64_t m_refreshGeneration = 0;
    uint64_t m_notificationGeneration = 0;
    bool m_discoveryPartial = false;
    bool m_toolsLoading = false;
    bool m_justRefreshed = false;
    std::wstring m_discoveryError;
    std::wstring m_selectionNotice;
    std::vector<ListeningPort>    m_activeMenuPorts;
    std::vector<DiscoveredSession> m_activeEpheSessions;
    EpheDiscoveryReport m_epheReport;
    ToolchainRadar::RadarScanResult m_radarScan;

    // Phase 2 safety state
    std::unique_ptr<PortPeekCore::IProcessPlatform> m_processPlatform;
    std::vector<PortPeekCore::NotificationRecord> m_notificationHistory;
    PortPeekCore::NotificationRecord m_lastNotification;
    PortPeekCore::NotificationRecord m_reviewNotification;
    bool                          m_hasLastNotification = false;
    std::wstring                  m_notificationReviewText;
    size_t                        m_notificationReviewPortIndex = static_cast<size_t>(-1);
    PortPeekCore::StopPlan        m_pendingStopPlan;
    PortPeekCore::StopMode        m_pendingStopMode = PortPeekCore::StopMode::Graceful;
    std::wstring                  m_stopResultText;
    bool                          m_stopResultAllSucceeded = false;
    bool                          m_stopInFlight = false;
    HANDLE                        m_stopThread = nullptr;
    std::shared_ptr<StopWorkerState> m_stopWorker;
    PortPeekCore::StopBatchResult m_lastStopResult;
    ULONGLONG                     m_lastDismissTime = 0;
    ULONGLONG                     m_lastOpenTime = 0;
};
