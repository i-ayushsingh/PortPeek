#pragma once

#include <string>
#include <vector>
#include <cstdint>

#include "app_discovery.h"
#include "config.h"
#include "core/alias_store.h"
#include "core/background_grouping.h"
#include "core/dev_history.h"
#include "core/discovery_model.h"
#include "core/editor_integration.h"
#include "core/free_port.h"
#include "core/lan_policy.h"
#include "core/placement.h"
#include "core/port_watch.h"
#include "core/search_and_actions.h"
#include "core/stop_executor.h"
#include "core/tunnel_policy.h"
#include "core/user_preferences.h"
#include <map>
#include <set>
#include "ports.h"
#include "qrcode.h"
#include "radar.h"
#include "tunnel.h"
#include "ui/components.h"

namespace PortPeekUi {

// Immutable read-only input state snapshot passed to FlyoutPresenter::BuildScene.
// Separates layout/view-model construction completely from Win32 window ownership
// and OS process/network actions.
struct FlyoutViewState {
    PortPeekCore::PanelId panel = PortPeekCore::PanelId::Main;
    std::wstring searchQuery;
    bool searchFocused = false;
    std::wstring selectedServiceKey;
    std::wstring contextServiceKey;
    std::wstring detailsServiceKey;

    uint64_t discoveryGeneration = 0;
    bool isRefreshing = false;
    bool discoveryPartial = false;
    std::wstring discoveryError;
    std::wstring selectionNotice;

    std::vector<ListeningPort> ports;
    const PortPeekCore::DiscoverySnapshot* snapshot = nullptr;
    std::vector<DiscoveredSession> epheSessions;
    EpheDiscoveryReport epheReport;
    ToolchainRadar::RadarScanResult radarScan;
    std::vector<PortPeekCore::AliasEntry> aliases;
    std::vector<PortPeekCore::AliasDiagnostic> aliasDiagnostics;
    std::wstring userAliasConfigPath;
    // Native Alias Editor state
    bool aliasEditorIsEdit = false;
    std::wstring aliasEditorPortText;
    std::wstring aliasEditorNameText;
    bool aliasEditorScopeWorkspace = false;
    std::wstring aliasEditorWorkspaceFolder;
    std::wstring aliasEditorError;
    bool toolsLoading = false;

    PortPeekCore::PinStore pins;
    bool backgroundExpanded = false;
    bool hasBackgroundCategoryFilter = false;
    PortPeekCore::BackgroundCategory activeBackgroundCategory = PortPeekCore::BackgroundCategory::WindowsServices;
    std::set<std::wstring> expandedGroupKeys;
    std::map<std::wstring, std::wstring> serviceDescriptions; // On-demand SCM descriptions
    std::wstring backgroundSearchQuery;

    // Tray anchoring mode
    PortPeekCore::AnchorMode anchorMode = PortPeekCore::AnchorMode::Automatic;

    // Phone / QR
    uint16_t phoneTargetPort = 0;
    std::wstring phoneTargetName;
    std::wstring phoneTargetLanUrl;
    std::wstring phonePreferredAddress;
    PortPeekCore::LanShareEvaluation lanEvaluation;
    QrCode::QrMatrix qrMatrix;

    // Browser picker
    uint16_t browserPickerPort = 0;
    std::vector<ConfigManager::InstalledBrowser> installedBrowsers;
    ConfigManager::BrowserMode browserMode = ConfigManager::BrowserMode::SystemDefault;
    std::wstring customBrowserPath;
    std::wstring customBrowserName;

    // Preferences
    bool autoStartEnabled = false;
    bool hotkeyEnabled = true;
    bool soundEnabled = true;
    PortPeekCore::ThemePreference themePref = PortPeekCore::ThemePreference::FollowWindows;
    PortPeekCore::UserPreferences prefs;
    float toggleAutoStartPos = 0.0f;
    float toggleHotkeyPos = 1.0f;
    float toggleSoundPos = 1.0f;

    // Batch 6 feature states
    PortPeekCore::FreePortQueryResult freePortResult;
    std::wstring freePortInputText;
    std::vector<PortPeekCore::PortWatchRule> watches;
    std::vector<PortPeekCore::DevHistoryEntry> historyEntries;
    std::vector<PortPeekCore::EditorCandidate> installedEditors;
    std::wstring editorTargetFolder;
    std::wstring shortcutConflictMessage;
    std::wstring importPreviewError;
    std::vector<std::wstring> importPreviewSummary;
    std::wstring appVersionText = L"0.3.0";

    // Tunnel
    TunnelManager::TunnelState tunnelStatus;

    // Stop workflow (Phase 2 authoritative)
    PortPeekCore::StopPlan pendingStopPlan;
    PortPeekCore::StopMode pendingStopMode = PortPeekCore::StopMode::Graceful;
    bool stopCancelRequested = false;
    std::wstring stopResultText;
    bool stopResultAllSucceeded = false;
    PortPeekCore::StopBatchResult lastStopResult;

    // Notification review (Phase 2 authoritative)
    std::wstring notificationReviewText;
    size_t notificationReviewPortIndex = static_cast<size_t>(-1);

    // Inline feedback
    bool hasFeedback = false;
    PortPeekCore::FeedbackTone feedbackTone = PortPeekCore::FeedbackTone::Neutral;
    std::wstring feedbackText;
    float feedbackOpacity = 1.0f;

    // Theme-aware tooltip overlay
    bool hasTooltip = false;
    std::wstring tooltipText;
    SceneRect tooltipAnchorRect;

    // Scroll & sizing constraints (DIPs)
    float maxHeightDip = 620.0f;
    float scrollYDip = 0.0f;
    int focusedIndex = -1;
    bool showFocusRing = false;
    PortPeekCore::PointerSide pointerSide = PortPeekCore::PointerSide::None;
    float pointerOffsetDip = 0.0f;
};

// Pure scene builder: converts FlyoutViewState into a complete SceneModel with
// exact DIP geometry, hit-test rectangles, tooltips, and UIA semantics.
SceneModel BuildFlyoutScene(const FlyoutViewState& state, D2DRenderer* measureRenderer = nullptr);

// Helper to build searchable projections from live ListeningPort rows.
std::vector<PortPeekCore::SearchableService> BuildSearchableServices(
    const std::vector<ListeningPort>& ports,
    const PortPeekCore::DiscoverySnapshot* snapshot,
    const PortPeekCore::PinStore& pins);

// Helper to build PinMatchInput for a ListeningPort row.
PortPeekCore::PinMatchInput MakePinInput(const ListeningPort& p, const PortPeekCore::ObservedService* obs);

// Helper to compute ServiceActionCapabilities for a ListeningPort row.
PortPeekCore::ServiceActionCapabilities BuildActionCaps(
    const ListeningPort& p,
    const PortPeekCore::ObservedService* obs,
    bool isPinned,
    bool discoveryError);

// Helper to determine status indicator tone and explanation without overstating confidence.
void ClassifyStatusDisplay(
    const ListeningPort& p,
    const PortPeekCore::ObservedService* obs,
    StatusTone& outTone,
    std::wstring& outExplanation);

} // namespace PortPeekUi
