#include "config.h"
#include <vector>

namespace ConfigManager {

namespace {

const wchar_t DEFAULT_RUN_KEY_PATH[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t APP_NAME[]     = L"PortPeek";
const wchar_t DEFAULT_CONFIG_KEY[]   = L"Software\\PortPeek";
const wchar_t HOTKEY_VALUE[] = L"EnableGlobalHotkey";

std::wstring g_configKey = DEFAULT_CONFIG_KEY;
std::wstring g_runKey = DEFAULT_RUN_KEY_PATH;

} // namespace

void SetRegistryKeysForTesting(const std::wstring& configKey, const std::wstring& runKey) {
    g_configKey = configKey.empty() ? DEFAULT_CONFIG_KEY : configKey;
    g_runKey = runKey.empty() ? DEFAULT_RUN_KEY_PATH : runKey;
}

std::wstring GetCurrentExecutablePath() {
    wchar_t buffer[MAX_PATH * 2] = { 0 };
    DWORD len = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
    if (len > 0) {
        return std::wstring(buffer, len);
    }
    return L"";
}

bool IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        g_runKey.c_str(),
        0,
        KEY_READ,
        &hKey
    );

    if (status != ERROR_SUCCESS) return false;

    wchar_t buffer[MAX_PATH * 2] = { 0 };
    DWORD dataSize = sizeof(buffer);
    DWORD type = 0;

    status = RegQueryValueExW(
        hKey,
        APP_NAME,
        nullptr,
        &type,
        reinterpret_cast<LPBYTE>(buffer),
        &dataSize
    );

    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ));
}

bool SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    LSTATUS status = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        g_runKey.c_str(),
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_WRITE,
        nullptr,
        &hKey,
        nullptr
    );

    if (status != ERROR_SUCCESS) return false;

    if (enable) {
        std::wstring exePath = GetCurrentExecutablePath();
        if (exePath.empty()) {
            RegCloseKey(hKey);
            return false;
        }

        std::wstring quotedPath = L"\"" + exePath + L"\"";
        DWORD byteSize = static_cast<DWORD>((quotedPath.length() + 1) * sizeof(wchar_t));

        status = RegSetValueExW(
            hKey,
            APP_NAME,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(quotedPath.c_str()),
            byteSize
        );
    } else {
        status = RegDeleteValueW(hKey, APP_NAME);
        if (status == ERROR_FILE_NOT_FOUND) {
            status = ERROR_SUCCESS;
        }
    }

    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

bool IsGlobalHotkeyEnabled() {
    HKEY hKey = nullptr;
    LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        g_configKey.c_str(),
        0,
        KEY_READ,
        &hKey
    );

    if (status != ERROR_SUCCESS) {
        // Default to enabled
        return true;
    }

    DWORD val = 1;
    DWORD dataSize = sizeof(val);
    DWORD type = 0;

    status = RegQueryValueExW(
        hKey,
        HOTKEY_VALUE,
        nullptr,
        &type,
        reinterpret_cast<LPBYTE>(&val),
        &dataSize
    );

    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_DWORD) {
        return (val != 0);
    }
    return true; // Default
}

bool SetGlobalHotkeyEnabled(bool enable) {
    HKEY hKey = nullptr;
    LSTATUS status = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        g_configKey.c_str(),
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_WRITE,
        nullptr,
        &hKey,
        nullptr
    );

    if (status != ERROR_SUCCESS) return false;

    DWORD val = enable ? 1 : 0;
    status = RegSetValueExW(
        hKey,
        HOTKEY_VALUE,
        0,
        REG_DWORD,
        reinterpret_cast<const BYTE*>(&val),
        sizeof(val)
    );

    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

BrowserMode GetBrowserMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return BrowserMode::SystemDefault;
    }
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"BrowserMode", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_DWORD) {
        if (val <= 2) return static_cast<BrowserMode>(val);
    }
    return BrowserMode::SystemDefault;
}

bool SetBrowserMode(BrowserMode mode) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = static_cast<DWORD>(mode);
    LSTATUS status = RegSetValueExW(hKey, L"BrowserMode", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

std::wstring GetCustomBrowserPath() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return L"";
    }
    wchar_t buf[MAX_PATH * 2] = { 0 };
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"CustomBrowserPath", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        return std::wstring(buf);
    }
    return L"";
}

bool SetCustomBrowserPath(const std::wstring& path) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD byteSize = static_cast<DWORD>((path.length() + 1) * sizeof(wchar_t));
    LSTATUS status = RegSetValueExW(hKey, L"CustomBrowserPath", 0, REG_SZ, reinterpret_cast<const BYTE*>(path.c_str()), byteSize);
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

std::wstring GetCustomBrowserName() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return L"";
    }
    wchar_t buf[256] = { 0 };
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"CustomBrowserName", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_SZ) {
        return std::wstring(buf);
    }
    return L"";
}

bool SetCustomBrowserName(const std::wstring& name) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD byteSize = static_cast<DWORD>((name.length() + 1) * sizeof(wchar_t));
    LSTATUS status = RegSetValueExW(hKey, L"CustomBrowserName", 0, REG_SZ, reinterpret_cast<const BYTE*>(name.c_str()), byteSize);
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

bool IsSoundEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return true; // Default enabled
    }
    DWORD val = 1;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"SoundEnabled", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_DWORD) {
        return (val != 0);
    }
    return true;
}

bool SetSoundEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = enable ? 1 : 0;
    LSTATUS status = RegSetValueExW(hKey, L"SoundEnabled", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

int GetThemePreference() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return 0; // Follow Windows
    }
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"ThemePreference", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_DWORD && val <= 2) {
        return static_cast<int>(val);
    }
    return 0;
}

bool SetThemePreference(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = static_cast<DWORD>(mode);
    LSTATUS status = RegSetValueExW(hKey, L"ThemePreference", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

int GetAnchorMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return 0; // Automatic
    }
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"AnchorMode", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS && type == REG_DWORD && val <= 2) {
        return static_cast<int>(val);
    }
    return 0;
}

bool SetAnchorMode(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = static_cast<DWORD>(mode);
    LSTATUS status = RegSetValueExW(hKey, L"AnchorMode", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

bool GetRememberedPosition(double& outNormX, double& outNormY) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD xMilli = 0, yMilli = 0;
    DWORD sx = sizeof(xMilli), sy = sizeof(yMilli), tx = 0, ty = 0;
    LSTATUS sxSt = RegQueryValueExW(hKey, L"RememberedPosX", nullptr, &tx, reinterpret_cast<LPBYTE>(&xMilli), &sx);
    LSTATUS sySt = RegQueryValueExW(hKey, L"RememberedPosY", nullptr, &ty, reinterpret_cast<LPBYTE>(&yMilli), &sy);
    RegCloseKey(hKey);
    if (sxSt == ERROR_SUCCESS && sySt == ERROR_SUCCESS && tx == REG_DWORD && ty == REG_DWORD &&
        xMilli <= 1000 && yMilli <= 1000) {
        outNormX = static_cast<double>(xMilli) / 1000.0;
        outNormY = static_cast<double>(yMilli) / 1000.0;
        return true;
    }
    return false;
}

bool SetRememberedPosition(double normX, double normY) {
    if (normX < 0.0) normX = 0.0;
    if (normX > 1.0) normX = 1.0;
    if (normY < 0.0) normY = 0.0;
    if (normY > 1.0) normY = 1.0;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD xm = static_cast<DWORD>(normX * 1000.0 + 0.5);
    DWORD ym = static_cast<DWORD>(normY * 1000.0 + 0.5);
    LSTATUS s1 = RegSetValueExW(hKey, L"RememberedPosX", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&xm), sizeof(xm));
    LSTATUS s2 = RegSetValueExW(hKey, L"RememberedPosY", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&ym), sizeof(ym));
    RegCloseKey(hKey);
    return s1 == ERROR_SUCCESS && s2 == ERROR_SUCCESS;
}

std::wstring LoadPinnedServicesRaw() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return L"";
    }
    DWORD type = 0;
    DWORD size = 0;
    LSTATUS status = RegQueryValueExW(hKey, L"PinnedServices", nullptr, &type, nullptr, &size);
    if (status != ERROR_SUCCESS || type != REG_SZ || size == 0 || size > 65536) {
        RegCloseKey(hKey);
        return L"";
    }
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    status = RegQueryValueExW(hKey, L"PinnedServices", nullptr, &type, reinterpret_cast<LPBYTE>(&buf[0]), &size);
    RegCloseKey(hKey);
    if (status != ERROR_SUCCESS) return L"";
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return buf;
}

bool SavePinnedServicesRaw(const std::wstring& data) {
    if (data.size() > 32000) return false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD byteSize = static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t));
    LSTATUS status = RegSetValueExW(hKey, L"PinnedServices", 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()), byteSize);
    RegCloseKey(hKey);
    return (status == ERROR_SUCCESS);
}

static int ReadConfigDword(const wchar_t* name, int defaultVal) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return defaultVal;
    }
    DWORD val = 0, size = sizeof(val), type = 0;
    LSTATUS st = RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    return (st == ERROR_SUCCESS && type == REG_DWORD) ? static_cast<int>(val) : defaultVal;
}

static bool WriteConfigDword(const wchar_t* name, int value) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD v = static_cast<DWORD>(value);
    LSTATUS st = RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
    RegCloseKey(hKey);
    return st == ERROR_SUCCESS;
}

int GetCanvasDevice() {
    const int v = ReadConfigDword(L"CanvasDevice", 0);
    return (v >= 0 && v <= 2) ? v : 0;
}
bool SetCanvasDevice(int deviceId) { return WriteConfigDword(L"CanvasDevice", (deviceId >= 0 && deviceId <= 2) ? deviceId : 0); }
bool GetCanvasLandscape() { return ReadConfigDword(L"CanvasLandscape", 0) != 0; }
bool SetCanvasLandscape(bool landscape) { return WriteConfigDword(L"CanvasLandscape", landscape ? 1 : 0); }
int GetCanvasScaleMode() {
    const int v = ReadConfigDword(L"CanvasScaleMode", 0); // Default: Fit to screen (0)
    return (v >= 0 && v <= 3) ? v : 0;
}
bool SetCanvasScaleMode(int scaleMode) { return WriteConfigDword(L"CanvasScaleMode", (scaleMode >= 0 && scaleMode <= 3) ? scaleMode : 0); }
bool GetCanvasTopmost() { return ReadConfigDword(L"CanvasTopmost", 1) != 0; }
bool SetCanvasTopmost(bool topmost) { return WriteConfigDword(L"CanvasTopmost", topmost ? 1 : 0); }

namespace {

std::wstring ReadConfigString(const wchar_t* name) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return L"";
    }
    DWORD type = 0, bytes = 0;
    LSTATUS st = RegQueryValueExW(hKey, name, nullptr, &type, nullptr, &bytes);
    if (st != ERROR_SUCCESS || type != REG_SZ || bytes == 0 || bytes > 131072) {
        RegCloseKey(hKey);
        return L"";
    }
    std::wstring buf(bytes / sizeof(wchar_t), L'\0');
    st = RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(&buf[0]), &bytes);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS) return L"";
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return buf;
}

bool WriteConfigString(const wchar_t* name, const std::wstring& value) {
    if (value.size() > 65536) return false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, g_configKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    const LSTATUS st = RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), bytes);
    RegCloseKey(hKey);
    return st == ERROR_SUCCESS;
}

std::string WideToUtf8Cfg(const std::wstring& ws) {
    if (ws.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWideCfg(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

} // namespace

PortPeekCore::UserPreferences LoadUserPreferences() {
    PortPeekCore::UserPreferences base;
    // Backward-compatible migration defaults from legacy individual keys.
    const int legacyTheme = GetThemePreference();
    if (legacyTheme >= 0 && legacyTheme <= 3) base.theme = static_cast<PortPeekCore::ThemeModeEx>(legacyTheme);
    base.soundEnabled = IsSoundEnabled();
    base.flyoutShortcut.enabled = IsGlobalHotkeyEnabled();
    base.anchorMode = GetAnchorMode();

    const std::wstring raw = ReadConfigString(L"PreferencesV2");
    if (!raw.empty()) {
        const auto parsed = PortPeekCore::ImportPreferencesJson(WideToUtf8Cfg(raw), base);
        if (parsed.valid) {
            auto p = parsed.prefs;
            p.preferredEditorId = ReadConfigString(L"PreferredEditorId");
            return p;
        }
    }
    base.preferredEditorId = ReadConfigString(L"PreferredEditorId");
    return PortPeekCore::SanitizePreferences(base);
}

bool SaveUserPreferences(const PortPeekCore::UserPreferences& prefsIn) {
    const auto p = PortPeekCore::SanitizePreferences(prefsIn);
    const std::string json = PortPeekCore::ExportPreferencesJson(p);
    bool ok = WriteConfigString(L"PreferencesV2", Utf8ToWideCfg(json));
    // Mirror legacy keys cleanly so older readers stay consistent.
    const int legacyTheme = (p.theme == PortPeekCore::ThemeModeEx::OledBlack) ? 1 : static_cast<int>(p.theme);
    ok = SetThemePreference(legacyTheme) && ok;
    ok = SetSoundEnabled(p.soundEnabled) && ok;
    ok = SetGlobalHotkeyEnabled(p.flyoutShortcut.enabled) && ok;
    ok = SetAnchorMode(p.anchorMode) && ok;
    if (!p.preferredEditorId.empty()) {
        WriteConfigString(L"PreferredEditorId", p.preferredEditorId);
    }
    return ok;
}

bool ResetUserPreferencesToDefaults(bool clearHistory, bool clearWatches) {
    PortPeekCore::UserPreferences defaults;
    // Preserve explicit startup preference (do not silently toggle AutoStart).
    const bool ok = SaveUserPreferences(defaults);
    if (clearHistory) WriteConfigString(L"DevHistoryV1", L"");
    if (clearWatches) WriteConfigString(L"PortWatchesV1", L"");
    return ok;
}

std::wstring LoadPortWatchesRaw() { return ReadConfigString(L"PortWatchesV1"); }
bool SavePortWatchesRaw(const std::wstring& data) { return WriteConfigString(L"PortWatchesV1", data); }
std::wstring LoadDevHistoryRaw() { return ReadConfigString(L"DevHistoryV1"); }
bool SaveDevHistoryRaw(const std::wstring& data) { return WriteConfigString(L"DevHistoryV1", data); }

std::vector<InstalledBrowser> GetInstalledBrowsers() {
    std::vector<InstalledBrowser> browsers;
    std::vector<HKEY> rootKeys = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };

    auto CleanQuotes = [](std::wstring s) -> std::wstring {
        if (!s.empty() && s.front() == L'"') s.erase(0, 1);
        if (!s.empty() && s.back() == L'"') s.pop_back();
        // Also remove flags like " -osint" or " %1"
        size_t exeEnd = s.find(L".exe");
        if (exeEnd != std::wstring::npos) {
            s = s.substr(0, exeEnd + 4);
        }
        return s;
    };

    auto AddUnique = [&](const std::wstring& name, const std::wstring& path) {
        std::wstring cleanPath = CleanQuotes(path);
        if (cleanPath.empty()) return;
        DWORD attr = GetFileAttributesW(cleanPath.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) return;

        for (const auto& b : browsers) {
            if (_wcsicmp(b.exePath.c_str(), cleanPath.c_str()) == 0) return;
        }
        browsers.push_back({ name, cleanPath });
    };

    for (HKEY root : rootKeys) {
        HKEY hStartMenu = nullptr;
        if (RegOpenKeyExW(root, L"SOFTWARE\\Clients\\StartMenuInternet", 0, KEY_READ, &hStartMenu) == ERROR_SUCCESS) {
            DWORD subKeyIndex = 0;
            wchar_t subKeyName[256] = { 0 };
            DWORD nameLen = 256;

            while (RegEnumKeyExW(hStartMenu, subKeyIndex++, subKeyName, &nameLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                nameLen = 256;
                HKEY hBrowserKey = nullptr;
                if (RegOpenKeyExW(hStartMenu, subKeyName, 0, KEY_READ, &hBrowserKey) == ERROR_SUCCESS) {
                    wchar_t browserDispName[256] = { 0 };
                    DWORD dispLen = sizeof(browserDispName);
                    DWORD type = 0;
                    if (RegQueryValueExW(hBrowserKey, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(browserDispName), &dispLen) != ERROR_SUCCESS || browserDispName[0] == L'\0') {
                        wcsncpy_s(browserDispName, subKeyName, _TRUNCATE);
                    }

                    HKEY hCmdKey = nullptr;
                    if (RegOpenKeyExW(hBrowserKey, L"shell\\open\\command", 0, KEY_READ, &hCmdKey) == ERROR_SUCCESS) {
                        wchar_t cmdBuf[MAX_PATH * 2] = { 0 };
                        DWORD cmdLen = sizeof(cmdBuf);
                        if (RegQueryValueExW(hCmdKey, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(cmdBuf), &cmdLen) == ERROR_SUCCESS) {
                            AddUnique(browserDispName, cmdBuf);
                        }
                        RegCloseKey(hCmdKey);
                    }
                    RegCloseKey(hBrowserKey);
                }
            }
            RegCloseKey(hStartMenu);
        }
    }

    // Direct check for Microsoft Edge if not registered in StartMenuInternet
    wchar_t sysProgFiles[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", sysProgFiles, MAX_PATH) > 0) {
        std::wstring edgePath = std::wstring(sysProgFiles) + L"\\Microsoft\\Edge\\Application\\msedge.exe";
        AddUnique(L"Microsoft Edge", edgePath);
    }

    return browsers;
}

} // namespace ConfigManager
