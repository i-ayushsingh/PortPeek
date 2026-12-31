#pragma once

// Pure domain models for Batch 3 (Phases 4–6):
// - Theme preference
// - Animation primitives (interruptible, elapsed-time, reduced-motion aware)
// - Stable service pinning (never PID-based authority)
// - Search parsing, structured filters, command mode, ranking (1000+ rows)
// - Centralized contextual action registry
// - Navigation history stack & Escape priority
// - Inline feedback state
//
// Zero Win32 or UI headers.

#include "core/discovery_model.h"
#include "core/endpoint_model.h"
#include "core/service_classifier.h"

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

// ----------------------------------------------------------------------------
// Theme Preference
// ----------------------------------------------------------------------------

enum class ThemePreference {
    FollowWindows = 0,
    Dark          = 1,
    Light         = 2
};

inline const wchar_t* ThemePreferenceLabel(ThemePreference pref) {
    switch (pref) {
    case ThemePreference::Dark:  return L"Dark";
    case ThemePreference::Light: return L"Light";
    default:                     return L"System";
    }
}

// ----------------------------------------------------------------------------
// Animation Primitives (elapsed-time, interruptible, reduced-motion aware)
// ----------------------------------------------------------------------------

double EaseOutCubic(double t);
double EaseInCubic(double t);
double EaseOutQuart(double t);

enum class EasingCurve {
    Linear,
    EaseOutCubic,
    EaseInCubic,
    EaseOutQuart
};

struct AnimatedScalar {
    double current = 0.0;
    double from = 0.0;
    double target = 0.0;
    double startMs = 0.0;
    double durationMs = 0.0;
    EasingCurve curve = EasingCurve::EaseOutCubic;
    bool active = false;

    void Snap(double value);
    void AnimateTo(double newTarget, double nowMs, double duration, EasingCurve c, bool reducedMotion);
    // Returns true if still animating after stepping to nowMs.
    bool Step(double nowMs);
};

// ----------------------------------------------------------------------------
// Stable Service Pinning (never authorizes actions against stored PIDs)
// ----------------------------------------------------------------------------

struct PinRecord {
    std::wstring pinId;            // Stable association key (never contains PID)
    std::wstring displayName;      // Friendly saved label
    std::wstring projectFolder;    // Normalized folder if available
    std::wstring processName;      // Hint only (e.g. "node.exe")
    std::wstring runtimeLabel;     // Hint only (e.g. "Vite")
    std::uint16_t port = 0;        // Port hint (must also match stable traits when possible)
    TransportProtocol transport = TransportProtocol::Tcp;
};

struct PinMatchInput {
    std::wstring serviceKey;
    std::wstring displayName;
    std::wstring customAlias;
    std::wstring projectFolder;
    std::wstring processName;
    std::wstring framework;
    std::uint16_t port = 0;
    TransportProtocol transport = TransportProtocol::Tcp;
};

// Builds a stable pin record that explicitly omits PID and creation time.
PinRecord CreatePinRecord(const PinMatchInput& input);

// True only if the live service plausibly corresponds to the pinned service
// association (matching folder/name/process/port — prevents silently treating a
// completely different app reusing the same port as the original pin).
bool DoesServiceMatchPin(const PinRecord& pin, const PinMatchInput& live);

class PinStore {
public:
    void Clear();
    bool IsPinned(const PinMatchInput& live) const;
    int FindMatchIndex(const PinMatchInput& live) const;
    // Returns true if newly pinned, false if unpinned.
    bool TogglePin(const PinMatchInput& live);
    bool RemovePinById(const std::wstring& pinId);
    const std::vector<PinRecord>& Records() const { return m_pins; }

    // Safe, bounded text serialization (tab/newline escaped, no JSON eval risk).
    std::wstring Serialize() const;
    // Returns number of valid pins loaded; ignores malformed/corrupt entries safely.
    size_t Deserialize(const std::wstring& data);

private:
    std::vector<PinRecord> m_pins;
    static constexpr size_t kMaxPins = 64;
};

// ----------------------------------------------------------------------------
// Search Parsing, Structured Filters, Command Mode & Ranking
// ----------------------------------------------------------------------------

struct SearchToken {
    std::wstring key;   // Empty for free-text token; otherwise port/pid/process/framework/type/protocol/status/transport
    std::wstring value; // Lowercased value
};

struct ParsedSearchQuery {
    std::wstring raw;
    bool isCommandMode = false; // Leading '>'
    std::vector<SearchToken> tokens;
    std::wstring commandText;   // Text after '>' trimmed & lowercased
    bool IsEmpty() const {
        return !isCommandMode && tokens.empty();
    }
};

ParsedSearchQuery ParseSearchQuery(const std::wstring& raw);

// Lightweight search record projected from a live ObservedService or ListeningPort.
struct SearchableService {
    std::wstring serviceKey;
    std::wstring displayName;
    std::wstring projectName;
    std::wstring customAlias;
    std::wstring processName;
    std::wstring runtime;
    std::wstring framework;
    std::wstring pageTitle;
    std::wstring protocol;       // "http", "https", or empty
    std::wstring transport;      // "tcp" or "udp"
    std::wstring category;       // Human category label + keywords
    std::wstring bindingAddress;
    std::wstring verificationStatus; // e.g. "verified", "observed", "expired", "failed"
    std::uint16_t port = 0;
    std::uint32_t pid = 0;
    bool isDevServer = false;
    bool isPinned = false;
    bool isVerifiedHttp = false;
};

struct ScoredServiceMatch {
    size_t index = 0;
    int score = 0;
};

// Filters and ranks services locally with zero network requests.
// Handles exact, prefix, substring, multi-token, lightweight fuzzy matching,
// and structured filters (port:, pid:, process:, framework:, type:, protocol:, status:, transport:).
std::vector<ScoredServiceMatch> SearchServices(
    const std::vector<SearchableService>& services,
    const ParsedSearchQuery& query);

// Lightweight command scoring for '>' mode.
struct SearchableCommand {
    std::wstring id;
    std::wstring title;
    std::wstring subtitle;
    std::wstring keywords;
};

std::vector<ScoredServiceMatch> SearchCommands(
    const std::vector<SearchableCommand>& commands,
    const std::wstring& commandText);

// ----------------------------------------------------------------------------
// Centralized Contextual Action Registry
// ----------------------------------------------------------------------------

enum class ActionCategory {
    Open,
    Copy,
    Inspect,
    Manage,
    Share,
    Process
};

inline const wchar_t* ActionCategoryLabel(ActionCategory cat) {
    switch (cat) {
    case ActionCategory::Open:    return L"Open";
    case ActionCategory::Copy:    return L"Copy";
    case ActionCategory::Inspect: return L"Inspect";
    case ActionCategory::Manage:  return L"Manage";
    case ActionCategory::Share:   return L"Share";
    case ActionCategory::Process: return L"Process";
    default:                      return L"Actions";
    }
}

enum class ActionId {
    // Open
    OpenInBrowser,
    OpenWithBrowser,
    OpenApiDocs,
    OpenMobileCanvas,
    // Copy
    CopyUrl,
    CopyPort,
    CopyPid,
    CopyExecutablePath,
    CopyLanUrl,
    CopyServiceDetails,
    CopyWorkspacePath,
    // Inspect
    ServiceDetails,
    VerifyHttp,
    CheckApiDocs,
    CheckFreePort,
    WatchPort,
    RevealExecutable,
    OpenWorkspace,
    OpenInVsCode,
    OpenWithEditor,
    OpenInTerminal,
    // Manage
    TogglePin,
    AssignAlias,
    ViewAliases,
    HideApp,
    HidePort,
    // Share
    TestOnPhone,
    PublicTunnel,
    // Process (destructive — always separated & goes through stop_executor)
    ReviewStop,
    // Global commands (used in '>' command search & footer/menus)
    CmdRefresh,
    CmdDeveloperTools,
    CmdFreePortFinder,
    CmdPortWatches,
    CmdRecentHistory,
    CmdToolchainRadar,
    CmdPortAliases,
    CmdEpheSessions,
    CmdPreferences,
    CmdShortcuts,
    CmdExclusions,
    CmdExportSettings,
    CmdImportSettings,
    CmdResetSettings,
    CmdBackgroundServices,
    CmdStopAllReview,
    CmdCopyAllMarkdown,
    CmdThemeSystem,
    CmdThemeDark,
    CmdThemeLight,
    CmdThemeOled,
    CmdExit
};

enum class UiIconId {
    None,
    BrandLogo,
    Search,
    Refresh,
    Settings,
    Back,
    Close,
    More,
    Copy,
    OpenExternal,
    Browser,
    Terminal,
    Folder,
    Pin,
    PinFilled,
    Device,
    QrCode,
    Network,
    Tunnel,
    Process,
    Memory,
    Cpu,
    Info,
    Warning,
    Error,
    DevTools,
    Keyboard,
    Stop,
    Restart,
    RotateDevice,
    ChevronRight,
    ChevronDown,
    Check,
    Book,
    Layers,
    Code
};

struct ActionDefinition {
    ActionId id = ActionId::OpenInBrowser;
    std::wstring stableId;
    std::wstring label;
    std::wstring shortcut;
    ActionCategory category = ActionCategory::Open;
    UiIconId icon = UiIconId::None;
    bool enabled = true;
    std::wstring disabledReason;
    bool isDestructive = false;
    bool requiresConfirmation = false;
    std::wstring searchTerms;
};

struct ServiceActionCapabilities {
    std::wstring serviceKey;
    std::uint16_t port = 0;
    std::uint32_t pid = 0;
    bool isUdp = false;
    bool isDatabase = false;
    bool isWindowsSystem = false;
    bool hasWebUrl = false;
    bool canVerifyHttp = false;
    bool hasVerifiedDocs = false;
    bool hasLanUrl = false;
    bool hasExecutablePath = false;
    bool hasProjectFolder = false;
    bool hasStableIdentity = false;
    bool isPinned = false;
    bool discoveryError = false;
};

// Returns ONLY applicable actions for the given service context.
// Never exposes web actions for UDP or non-web database services.
// Never exposes LAN QR for loopback-only services.
// Never makes process termination a primary action.
std::vector<ActionDefinition> BuildServiceActions(const ServiceActionCapabilities& caps);

// Returns global commands for '>' command search mode.
std::vector<ActionDefinition> BuildGlobalCommands(bool hasAnyWebUrl,
                                                  bool hasDevServers,
                                                  const std::wstring& canvasShortcut = L"Win+Alt+M");

// ----------------------------------------------------------------------------
// Navigation History Stack & Contextual Escape Priority
// ----------------------------------------------------------------------------

enum class PanelId {
    Main,
    BackgroundServices,
    SysIdeTools,
    SysWinServices,
    SysInternal,
    ServiceDetails,
    ContextualActions,
    DeveloperTools,
    BrowserPicker,
    BrowserSettings,
    SelectPhonePort,
    TestOnPhone,
    PublicTunnel,
    ToolchainRadar,
    PortAliases,
    AliasEditor,
    FreePortFinder,
    PortWatches,
    RecentHistory,
    EditorPicker,
    EpheSessions,
    Preferences,
    PreferencesAppearance,
    PreferencesDiscovery,
    PreferencesNotifications,
    PreferencesAdvanced,
    ShortcutsSettings,
    ExclusionsSettings,
    SettingsImportPreview,
    SettingsResetConfirm,
    StopProcess,
    StopPreview,
    StopForceConfirm,
    StopProgress,
    StopResult,
    NotificationReview
};

struct NavSnapshot {
    PanelId panel = PanelId::Main;
    std::wstring searchQuery;
    std::wstring selectedServiceKey;
    int scrollY = 0;
    int focusIndex = -1;
};

enum class EscapeAction {
    ClosePopup,       // Step 1: close transient popup / contextual action panel
    ClearSearch,      // Step 2: clear active search on Main
    NavigateBack,     // Step 3: return to previous panel
    DismissFlyout     // Step 4: dismiss root flyout
};

class NavigationStack {
public:
    NavigationStack();

    PanelId CurrentPanel() const { return m_current.panel; }
    const NavSnapshot& Current() const { return m_current; }
    NavSnapshot& CurrentMutable() { return m_current; }
    bool CanGoBack() const { return !m_history.empty(); }
    size_t Depth() const { return m_history.size(); }

    void ResetToMain();
    void Push(PanelId nextPanel, const NavSnapshot& leavingState);
    // Returns true if popped to a previous panel, false if already at root.
    bool Pop(NavSnapshot& restored);
    void ReplaceCurrent(PanelId panel);

    EscapeAction ResolveEscape(bool hasActiveSearch) const;

private:
    std::vector<NavSnapshot> m_history;
    NavSnapshot m_current;
};

// ----------------------------------------------------------------------------
// Inline Feedback Message
// ----------------------------------------------------------------------------

enum class FeedbackTone {
    Neutral,
    Success,
    Warning,
    Error
};

struct InlineFeedback {
    bool visible = false;
    FeedbackTone tone = FeedbackTone::Neutral;
    std::wstring message;
    double shownAtMs = 0.0;
    double durationMs = 2600.0;

    void Show(FeedbackTone t, const std::wstring& msg, double nowMs, double duration = 2600.0);
    void Clear();
    double Opacity(double nowMs, bool reducedMotion) const;
    bool IsActive(double nowMs) const;
};

} // namespace PortPeekCore
