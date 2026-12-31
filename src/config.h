#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>
#include "core/user_preferences.h"

namespace ConfigManager {

// Test seam: redirects configuration and Run-key storage to scoped registry
// paths so automated tests never modify real user preferences. Pass empty
// strings to restore the production defaults.
void SetRegistryKeysForTesting(const std::wstring& configKey, const std::wstring& runKey);

enum class BrowserMode {
    SystemDefault = 0,
    AlwaysAsk     = 1,
    CustomBrowser = 2
};

struct InstalledBrowser {
    std::wstring name;    // e.g. "Google Chrome", "Microsoft Edge", "Brave", "Firefox"
    std::wstring exePath; // Full path to browser binary
};

// Checks whether PortPeek is registered to start with Windows
bool IsAutoStartEnabled();

// Enables or disables startup with Windows in HKCU\Software\Microsoft\Windows\CurrentVersion\Run
bool SetAutoStartEnabled(bool enable);

// Checks whether the global hotkey (Win+Alt+P) is enabled
bool IsGlobalHotkeyEnabled();

// Enables or disables the global hotkey setting in HKCU\Software\PortPeek
bool SetGlobalHotkeyEnabled(bool enable);

// Gets the current executable path
std::wstring GetCurrentExecutablePath();

// Browser configuration
BrowserMode GetBrowserMode();
bool SetBrowserMode(BrowserMode mode);
std::wstring GetCustomBrowserPath();
bool SetCustomBrowserPath(const std::wstring& path);
std::wstring GetCustomBrowserName();
bool SetCustomBrowserName(const std::wstring& name);

// Sound effect preferences
bool IsSoundEnabled();
bool SetSoundEnabled(bool enable);

// Theme preference (0 = Follow Windows, 1 = Dark, 2 = Light)
int GetThemePreference();
bool SetThemePreference(int mode);

// Tray anchor positioning mode (0 = Automatic, 1 = Follow icon, 2 = Remember position)
int GetAnchorMode();
bool SetAnchorMode(int mode);
bool GetRememberedPosition(double& outNormX, double& outNormY);
bool SetRememberedPosition(double normX, double normY);

// Persistent stable service pins (serialized v1 PinStore format; never PID-based authority)
std::wstring LoadPinnedServicesRaw();
bool SavePinnedServicesRaw(const std::wstring& data);

// Floating Mobile Canvas preferences (persisted in HKCU\Software\PortPeek)
int GetCanvasDevice();
bool SetCanvasDevice(int deviceId);
bool GetCanvasLandscape();
bool SetCanvasLandscape(bool landscape);
int GetCanvasScaleMode();
bool SetCanvasScaleMode(int scaleMode);
bool GetCanvasTopmost();
bool SetCanvasTopmost(bool topmost);

// Batch 6 versioned preferences persistence (migrates cleanly from legacy keys).
PortPeekCore::UserPreferences LoadUserPreferences();
bool SaveUserPreferences(const PortPeekCore::UserPreferences& prefs);
bool ResetUserPreferencesToDefaults(bool clearHistory = false, bool clearWatches = false);

// Port Watch & History serialized stores (separate from user preferences).
std::wstring LoadPortWatchesRaw();
bool SavePortWatchesRaw(const std::wstring& data);
std::wstring LoadDevHistoryRaw();
bool SaveDevHistoryRaw(const std::wstring& data);

// Discovers installed web browsers on the current Windows installation
std::vector<InstalledBrowser> GetInstalledBrowsers();

} // namespace ConfigManager
