#pragma once

// Versioned Batch 6 user preferences, exclusions, shortcuts, and safe JSON
// import/export schema. Zero Win32 or UI headers.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

constexpr std::uint32_t kSettingsSchemaVersion = 2;
constexpr size_t kMaxSettingsImportBytes = 64 * 1024;

enum class ThemeModeEx {
    FollowWindows = 0,
    Dark          = 1,
    Light         = 2,
    OledBlack     = 3
};

inline const wchar_t* ThemeModeExLabel(ThemeModeEx m) {
    switch (m) {
    case ThemeModeEx::Dark:      return L"Dark";
    case ThemeModeEx::Light:     return L"Light";
    case ThemeModeEx::OledBlack: return L"OLED Black";
    default:                     return L"System";
    }
}

enum class DensityMode {
    Comfortable = 0,
    Compact     = 1
};

inline const wchar_t* DensityModeLabel(DensityMode d) {
    return d == DensityMode::Compact ? L"Compact" : L"Comfortable";
}

enum class AccentPreset {
    Default       = 0,
    WindowsAccent = 1,
    Blue          = 2,
    Green         = 3,
    Purple        = 4,
    Orange        = 5,
    Custom        = 6
};

inline const wchar_t* AccentPresetLabel(AccentPreset a) {
    switch (a) {
    case AccentPreset::WindowsAccent: return L"Windows accent";
    case AccentPreset::Blue:          return L"Blue";
    case AccentPreset::Green:         return L"Green";
    case AccentPreset::Purple:        return L"Purple";
    case AccentPreset::Orange:        return L"Orange";
    case AccentPreset::Custom:        return L"Custom";
    default:                          return L"Default";
    }
}

std::uint32_t AccentPresetRgb(AccentPreset preset, std::uint32_t customRgb = 0x3B82F6);

enum class RefreshPreset {
    Efficient  = 0, // Visible 15 s / Hidden 60 s
    Balanced   = 1, // Visible 5 s / Hidden 30 s
    Responsive = 2  // Visible 3 s / Hidden 15 s
};

inline const wchar_t* RefreshPresetLabel(RefreshPreset p) {
    switch (p) {
    case RefreshPreset::Efficient:  return L"Efficient";
    case RefreshPreset::Responsive: return L"Responsive";
    default:                        return L"Balanced";
    }
}

void GetRefreshIntervalsMs(RefreshPreset preset, std::uint32_t& outVisibleMs, std::uint32_t& outHiddenMs);

enum class ServiceSortOrder {
    DefaultGrouping  = 0,
    PortNumber       = 1,
    ProjectName      = 2,
    RecentlyObserved = 3
};

inline const wchar_t* SortOrderLabel(ServiceSortOrder s) {
    switch (s) {
    case ServiceSortOrder::PortNumber:       return L"Port number";
    case ServiceSortOrder::ProjectName:      return L"Project name";
    case ServiceSortOrder::RecentlyObserved: return L"Recently observed";
    default:                                 return L"Default grouping";
    }
}

// Portable hotkey modifier bits matching Win32 MOD_ALT/CONTROL/SHIFT/WIN.
constexpr std::uint32_t kModAlt   = 0x0001;
constexpr std::uint32_t kModCtrl  = 0x0002;
constexpr std::uint32_t kModShift = 0x0004;
constexpr std::uint32_t kModWin   = 0x0008;

struct ShortcutBinding {
    std::uint32_t modifiers = kModWin | kModAlt;
    std::uint32_t vk = 'P';
    bool enabled = true;
};

ShortcutBinding DefaultFlyoutShortcut();
ShortcutBinding DefaultCanvasShortcut();
bool ValidateShortcutBinding(const ShortcutBinding& b, std::wstring& outReason);
bool ValidateShortcutPair(const ShortcutBinding& flyout, const ShortcutBinding& canvas, std::wstring& outReason);
std::wstring FormatShortcutBinding(const ShortcutBinding& b);

enum class ExclusionKind {
    Application,
    Port
};

struct ExclusionRule {
    ExclusionKind kind = ExclusionKind::Application;
    std::wstring appName; // Lowercased executable/app name when kind == Application
    std::uint16_t port = 0; // 1..65535 when kind == Port
};

bool AddExclusionRule(std::vector<ExclusionRule>& rules,
                      const ExclusionRule& rule,
                      std::wstring& outError);
std::wstring NormalizeExclusionAppName(const std::wstring& raw);

struct UserPreferences {
    std::uint32_t schemaVersion = kSettingsSchemaVersion;

    // Appearance
    ThemeModeEx theme = ThemeModeEx::FollowWindows;
    DensityMode density = DensityMode::Comfortable;
    bool animationsEnabled = true;
    AccentPreset accent = AccentPreset::Default;
    std::uint32_t customAccentRgb = 0x3B82F6;

    // Discovery (presentation only — exclusions never suppress safety/tunnels/free-port checks!)
    RefreshPreset refreshPreset = RefreshPreset::Balanced;
    bool showBackgroundServices = true;
    bool showUdpBindings = true;
    ServiceSortOrder sortOrder = ServiceSortOrder::DefaultGrouping;
    std::vector<ExclusionRule> exclusions;

    // Notifications
    bool watchNotifications = true;
    bool serverNotifications = false;
    bool soundEnabled = true;
    std::uint32_t notificationCooldownSec = 120;
    bool quietMode = false;

    // History (disabled by default!)
    bool historyEnabled = false;
    std::uint32_t historyMaxEntries = 20;
    std::uint32_t historyMaxAgeDays = 7;

    // Shortcuts
    ShortcutBinding flyoutShortcut = DefaultFlyoutShortcut();
    ShortcutBinding canvasShortcut = DefaultCanvasShortcut();

    // Non-exported / review-gated local choices
    int anchorMode = 0; // 0=Auto, 1=Follow, 2=Remember
    std::wstring preferredEditorId; // Empty = auto-detect
};

// Migrates/sanitizes preferences from older versions or out-of-range values.
UserPreferences SanitizePreferences(const UserPreferences& in);

// Returns true if the given app/port matches a presentation exclusion rule.
bool IsExcludedFromPresentation(const std::vector<ExclusionRule>& rules,
                                const std::wstring& processName,
                                std::uint16_t port);

// Exports ONLY safe portable preferences (never credentials, paths, command lines,
// history, tunnels, browser profiles, or executable launch commands).
std::string ExportPreferencesJson(const UserPreferences& prefs);

struct PreferencesImportResult {
    bool valid = false;
    UserPreferences prefs;
    std::wstring errorMessage;
    std::vector<std::wstring> previewSummary;
};

// Strictly validates schema version, size bound (64 KiB), types, enum ranges,
// and malformed JSON. Rejects unsupported newer schema versions safely.
PreferencesImportResult ImportPreferencesJson(const std::string& jsonUtf8,
                                              const UserPreferences& basePrefs);

// Safe shortcut swap helper: never loses the previously working binding if
// registering the replacement fails.
struct ShortcutUpdateResult {
    bool succeeded = false;
    ShortcutBinding effective;
    std::wstring message;
};

} // namespace PortPeekCore
