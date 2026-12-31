#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1.h>

#include <string>
#include <vector>
#include <cstdint>

#include "core/placement.h"
#include "core/search_and_actions.h"
#include "qrcode.h"
#include "ui/d2d_renderer.h"
#include "ui/design_tokens.h"

namespace PortPeekUi {

enum class NodeKind {
    SectionHeader,
    ServiceRow,
    ActionRow,
    MetadataRow,
    Divider,
    ToggleRow,
    SegmentedControl,
    TextBlock,
    StateBanner,
    QrBlock,
    HeaderIconButton,
    FooterButton,
    SubRowAction   // Nested pill button inside a row (e.g. Verified API docs chip)
};

enum class StatusTone {
    None,
    Observed,     // Neutral hollow/solid ring — listening socket only (never green "verified"!)
    VerifiedHttp, // Green dot — explicit HTTP(S) verification succeeded
    Warning,      // Amber triangle/dot — inferred orphan, stale, cert issue, partial
    Error,        // Red — failed / denied / destructive
    Inactive      // Dimmed — unavailable / disabled
};

enum class SceneCommand {
    None,
    Back,
    Close,
    Refresh,
    OpenSettings,
    FocusSearch,
    ClearSearch,
    OpenService,
    OpenServiceContextMenu,
    OpenServiceDetails,
    OpenServiceDocs,
    VerifyService,
    ExecuteActionId,
    ExecuteGlobalCommand,
    ToggleBackgroundExpand,
    ToggleGroupExpand,
    NavBackground,
    NavBackgroundCategory,
    NavSysIde,
    NavSysWin,
    NavSysInternal,
    NavDeveloperTools,
    NavStopProcess,
    NavPreferences,
    NavBrowserSettings,
    NavTestOnPhone,
    NavPublicTunnel,
    NavPortAliases,
    NavEpheSessions,
    NavToolchainRadar,
    OpenMobileCanvas,
    OpenWithBrowser,
    SetBrowserModeDefault,
    SetBrowserModeAlwaysAsk,
    SetBrowserModeCustom,
    ToggleAutoStart,
    ToggleHotkey,
    ToggleSound,
    SetThemeSystem,
    SetThemeDark,
    SetThemeLight,
    SetThemeOled,
    SetDensityComfortable,
    SetDensityCompact,
    ToggleAnimations,
    SetAccentPreset,
    SetRefreshPreset,
    ToggleShowBackground,
    ToggleShowUdp,
    SetSortOrder,
    ToggleWatchNotifications,
    ToggleServerNotifications,
    ToggleQuietMode,
    ToggleHistoryEnabled,
    ClearDevHistory,
    RemoveHistoryEntry,
    NavFreePortFinder,
    NavPortWatches,
    NavRecentHistory,
    NavEditorPicker,
    NavPreferencesAppearance,
    NavPreferencesDiscovery,
    NavPreferencesNotifications,
    NavPreferencesAdvanced,
    NavShortcutsSettings,
    NavExclusionsSettings,
    NavSettingsResetConfirm,
    CheckFreePortAction,
    OpenFreePortInput,
    InspectFreePortOwner,
    CopyPortNumber,
    AddPortWatch,
    OpenCreateWatchDialog,
    TogglePortWatchPause,
    RemovePortWatch,
    LaunchWithEditor,
    SetPreferredEditor,
    CopyServiceDetailsAction,
    CopyWorkspacePathAction,
    PickCustomAccent,
    CycleNotificationCooldown,
    CycleHistoryRetention,
    OpenAddExclusionAppDialog,
    OpenAddExclusionPortDialog,
    ClearAllExclusions,
    RemoveExclusionRule,
    EditShortcutFlyout,
    EditShortcutCanvas,
    ToggleShortcutFlyout,
    ToggleShortcutCanvas,
    RestoreShortcutFlyoutDefault,
    RestoreShortcutCanvasDefault,
    RestoreShortcutDefaults,
    ExportSettingsJson,
    ImportSettingsJson,
    ApplySettingsImport,
    CancelSettingsImport,
    ConfirmResetSettings,
    CopyDiagnostics,
    SetAnchorAuto,
    SetAnchorFollow,
    SetAnchorRemember,
    CopyMetaValue,
    SelectPhonePort,
    SelectLanInterface,
    CopyLanUrl,
    CopyLanBindCommand,
    CopyRadarAudit,
    CopyRadarPath,
    OpenEnvVariables,
    RevealToolchainBinary,
    ReloadAliases,
    OpenAliasConfigLocation,
    AddAliasPrompt,
    EditAliasEntry,
    SaveAliasEditor,
    CancelAliasEditor,
    SetAliasScopeWorkspace,
    SetAliasScopeUser,
    RemoveAliasEntry,
    OpenEpheSession,
    OpenAllEpheSessions,
    LaunchNewEpheSession,
    StartCloudflareTunnel,
    CopyTunnelCliCommand,
    CopyTunnelPublicUrl,
    OpenTunnelPublicUrl,
    StopActiveTunnel,
    CopyAllMarkdown,
    OpenInVsCode,
    OpenInTerminal,
    RequestStopSingle,
    RequestStopAllDev,
    StopRequestGraceful,
    StopRequestForce,
    StopConfirmForce,
    StopCancelPending,
    StopBackToList,
    StopBackToPreview,
    NotificationReviewStop,
    TogglePinService,
    ExitApp
};

struct SceneRect {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    float CenterY() const { return (top + bottom) * 0.5f; }
    bool Contains(float x, float y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
    D2D1_RECT_F ToD2D() const { return D2D1::RectF(left, top, right, bottom); }
};

struct SceneNode {
    NodeKind kind = NodeKind::ActionRow;
    SceneCommand command = SceneCommand::None;
    PortPeekCore::ActionId actionId = PortPeekCore::ActionId::OpenInBrowser;
    SceneRect rect;             // Logical DIP coordinates in scrollable content space (or window space if fixed)
    SceneRect secondaryRect;    // E.g. three-dot button inside a ServiceRow
    bool isFixed = false;       // True for Header, Search bar, Footer (never scrolled)
    bool focusable = false;
    bool enabled = true;
    bool isDestructive = false;
    bool isSelected = false;
    bool isChecked = false;
    bool isExpanded = false;
    bool isPinned = false;
    bool hasChevron = false;
    bool middleEllipsis = false;
    bool wordWrap = false;
    bool useMonoValue = false;
    bool hasMoreButton = false;
    bool hasColorSwatch = false;
    std::uint32_t swatchRgb = 0;

    PortPeekCore::UiIconId icon = PortPeekCore::UiIconId::None;
    StatusTone statusTone = StatusTone::None;
    std::wstring title;
    std::wstring subtitle;
    std::wstring rightText;     // Port number (":4321"), count, or metadata value
    std::wstring badgeText;     // Optional restrained pill text (e.g. "HTTPS", "Inferred")
    std::wstring shortcut;      // Optional keycap (e.g. "Ctrl K")
    std::wstring tooltip;       // Full untruncated text / status explanation
    std::wstring accessibleName;
    std::wstring accessibleDescription;
    std::wstring disabledReason;

    // Segmented control options (3 items max)
    std::vector<std::wstring> segments;
    int activeSegment = 0;

    // Command payload
    size_t portIndex = static_cast<size_t>(-1);
    std::wstring serviceKey;
    std::wstring extraData;
    std::wstring targetFolder;

    // Optional animated toggle progress (0.0 = off, 1.0 = on)
    float togglePos = 0.0f;

    // Scroll region identifier for clipping (fixed nodes ignore scroll).
    bool inScrollRegion = true;
};

struct HeaderModel {
    bool isRoot = true;
    bool showRefresh = true;
    bool showSettings = true;
    bool isRefreshing = false;
    std::wstring title = L"PortPeek";
    std::wstring subtitle;
    std::vector<SceneNode> buttons; // Back, Refresh, Settings (in fixed window DIPs)
};

struct FooterModel {
    bool visible = true;
    SceneRect rect;
    std::wstring leftLabel;
    std::wstring leftShortcut;
    SceneCommand leftCommand = SceneCommand::None;
    bool leftEnabled = true;
    SceneRect leftRect;

    std::wstring rightLabel;
    std::wstring rightShortcut;
    SceneCommand rightCommand = SceneCommand::None;
    bool rightEnabled = true;
    SceneRect rightRect;
};

struct SceneModel {
    float widthDip = Metrics::FlyoutWidth;
    float heightDip = 400.0f;
    float contentHeightDip = 0.0f;
    float headerBottomDip = 0.0f;
    float searchBottomDip = 0.0f;
    float scrollTopDip = 0.0f;
    float scrollBottomDip = 0.0f;
    float scrollYDip = 0.0f;
    float maxScrollYDip = 0.0f;

    bool hasSearchBar = false;
    SceneRect searchRect;
    bool searchFocused = false;
    bool searchEmpty = true;
    bool searchCommandMode = false;
    bool renderSearchTextInD2D = false; // True only for offscreen PNG capture (live app uses child EDIT)
    std::wstring searchText;
    std::wstring searchPlaceholder = L"Search services or commands";

    HeaderModel header;
    FooterModel footer;
    std::vector<SceneNode> nodes;

    // QR data when rendering TestOnPhone panel
    QrCode::QrMatrix qrMatrix;
    SceneRect qrRect;

    // Inline feedback toast
    bool hasFeedback = false;
    PortPeekCore::FeedbackTone feedbackTone = PortPeekCore::FeedbackTone::Neutral;
    std::wstring feedbackText;
    float feedbackOpacity = 1.0f;

    // Theme-aware tooltip overlay (rendered clear of footer actions).
    bool hasTooltip = false;
    std::wstring tooltipText;
    SceneRect tooltipAnchorRect;

    // Subtle pointer alignment hint (omitted in Batch 3.5 to avoid resize-handle look).
    PortPeekCore::PointerSide pointerSide = PortPeekCore::PointerSide::None;
    float pointerOffsetDip = 0.0f;

    // Transient interaction state (window-local).
    int hoveredIndex = -1;
    bool hoveredMoreButton = false;
    int pressedIndex = -1;
    int focusedIndex = -1;
    bool showFocusRing = false;
    int hoveredHeaderBtn = -1;
    int hoveredFooterSide = -1; // 0 = left, 1 = right
};

// Reusable drawing helpers.
void DrawKeycap(
    D2DRenderer& renderer,
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    const std::wstring& label,
    float rightX,
    float centerY,
    float* outLeftX = nullptr);

void DrawStatusIndicator(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    const ColorPalette& pal,
    StatusTone tone,
    float cx,
    float cy,
    float sizeDip = Metrics::StatusDotSize);

void DrawToggleSwitch(
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    float rightX,
    float centerY,
    float progress,
    bool enabled);

void DrawScene(
    D2DRenderer& renderer,
    ID2D1RenderTarget* rt,
    const ColorPalette& pal,
    const SceneModel& scene,
    float panelOffsetX = 0.0f,
    float panelAlpha = 1.0f);

} // namespace PortPeekUi
