#include "core/user_preferences.h"
#include "core/json_object.h"

#include <algorithm>
#include <cwctype>
#include <sstream>

namespace PortPeekCore {

namespace {

std::wstring LowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring Utf8ToW(const std::string& s) {
    std::wstring w;
    w.reserve(s.size());
    for (unsigned char c : s) {
        if (c < 0x80) w.push_back(static_cast<wchar_t>(c));
        else w.push_back(L'?');
    }
    return w;
}

std::string WToAsciiJson(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'"') { out.push_back('\\'); out.push_back(static_cast<char>(c)); }
        else if (c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
    }
    return out;
}

bool ParseBoolVal(std::wstring_view v, bool& out) {
    if (v == L"true") { out = true; return true; }
    if (v == L"false") { out = false; return true; }
    return false;
}

bool ParseUintVal(std::wstring_view v, std::uint32_t& out) {
    if (v.empty() || v.size() > 10) return false;
    std::uint64_t acc = 0;
    for (wchar_t c : v) {
        if (c < L'0' || c > L'9') return false;
        acc = acc * 10 + static_cast<std::uint64_t>(c - L'0');
        if (acc > 0xFFFFFFFFULL) return false;
    }
    out = static_cast<std::uint32_t>(acc);
    return true;
}

} // namespace

std::uint32_t AccentPresetRgb(AccentPreset preset, std::uint32_t customRgb) {
    switch (preset) {
    case AccentPreset::Blue:   return 0x3B82F6;
    case AccentPreset::Green:  return 0x22C55E;
    case AccentPreset::Purple: return 0xA855F7;
    case AccentPreset::Orange: return 0xF97316;
    case AccentPreset::Custom: return customRgb & 0xFFFFFF;
    case AccentPreset::WindowsAccent:
    case AccentPreset::Default:
    default:                   return 0x65C98B;
    }
}

void GetRefreshIntervalsMs(RefreshPreset preset, std::uint32_t& outVisibleMs, std::uint32_t& outHiddenMs) {
    switch (preset) {
    case RefreshPreset::Efficient:
        outVisibleMs = 15000;
        outHiddenMs = 60000;
        break;
    case RefreshPreset::Responsive:
        outVisibleMs = 3000;
        outHiddenMs = 15000;
        break;
    case RefreshPreset::Balanced:
    default:
        outVisibleMs = 5000;
        outHiddenMs = 30000;
        break;
    }
}

ShortcutBinding DefaultFlyoutShortcut() {
    return { kModWin | kModAlt, 'P', true };
}

ShortcutBinding DefaultCanvasShortcut() {
    return { kModWin | kModAlt, 'M', true };
}

bool ValidateShortcutBinding(const ShortcutBinding& b, std::wstring& outReason) {
    if (!b.enabled) return true;
    const bool hasCtrl = (b.modifiers & kModCtrl) != 0;
    const bool hasAlt  = (b.modifiers & kModAlt) != 0;
    const bool hasWin  = (b.modifiers & kModWin) != 0;
    const bool hasShift = (b.modifiers & kModShift) != 0;
    const int modCount = (hasCtrl ? 1 : 0) + (hasAlt ? 1 : 0) + (hasWin ? 1 : 0) + (hasShift ? 1 : 0);

    // Reject bare keys or Shift-only letters so ordinary typing is never intercepted.
    if (!hasCtrl && !hasAlt && !hasWin) {
        outReason = L"Shortcut must include Ctrl, Alt, or Win.";
        return false;
    }
    if (modCount < 2 && !(hasWin && b.vk >= 0x30)) {
        // Require at least two modifiers (or Win+key) to avoid hijacking standard app shortcuts like Ctrl+C.
        outReason = L"Use at least two modifiers (e.g. Win+Alt or Ctrl+Shift).";
        return false;
    }
    const bool isAlphaNum = (b.vk >= 'A' && b.vk <= 'Z') || (b.vk >= '0' && b.vk <= '9');
    const bool isFnKey = (b.vk >= 0x70 && b.vk <= 0x7B); // F1..F12
    if (!isAlphaNum && !isFnKey) {
        outReason = L"Choose a letter (A–Z), digit (0–9), or function key (F1–F12).";
        return false;
    }
    return true;
}

bool ValidateShortcutPair(const ShortcutBinding& flyout, const ShortcutBinding& canvas, std::wstring& outReason) {
    if (!ValidateShortcutBinding(flyout, outReason)) return false;
    if (!ValidateShortcutBinding(canvas, outReason)) return false;
    if (flyout.enabled && canvas.enabled &&
        flyout.modifiers == canvas.modifiers && flyout.vk == canvas.vk) {
        outReason = L"PortPeek and Mobile Canvas cannot share the same shortcut.";
        return false;
    }
    return true;
}

std::wstring NormalizeExclusionAppName(const std::wstring& raw) {
    std::wstring s = raw;
    // Strip surrounding quotes and whitespace.
    while (!s.empty() && (std::iswspace(s.front()) || s.front() == L'"')) s.erase(s.begin());
    while (!s.empty() && (std::iswspace(s.back()) || s.back() == L'"')) s.pop_back();
    // If a full path was pasted, keep only the executable basename (no private path persisted).
    const size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash + 1 < s.size()) {
        s = s.substr(slash + 1);
    }
    return LowerW(s);
}

bool AddExclusionRule(std::vector<ExclusionRule>& rules,
                      const ExclusionRule& rawRule,
                      std::wstring& outError) {
    if (rules.size() >= 64) {
        outError = L"Maximum of 64 exclusion rules reached.";
        return false;
    }
    ExclusionRule rule = rawRule;
    if (rule.kind == ExclusionKind::Port) {
        if (rule.port < 1) {
            outError = L"Enter a valid port number from 1 to 65535.";
            return false;
        }
        rule.appName.clear();
        for (const auto& ex : rules) {
            if (ex.kind == ExclusionKind::Port && ex.port == rule.port) {
                outError = L"Port :" + std::to_wstring(rule.port) + L" is already excluded.";
                return false;
            }
        }
    } else {
        rule.appName = NormalizeExclusionAppName(rule.appName);
        rule.port = 0;
        if (rule.appName.empty() || rule.appName.size() > 80) {
            outError = L"Enter a valid application name (e.g. steam.exe).";
            return false;
        }
        for (wchar_t c : rule.appName) {
            if (c < 0x20 || c == L'\t' || c == L'*' || c == L'?') {
                outError = L"Application name contains unsupported characters.";
                return false;
            }
        }
        for (const auto& ex : rules) {
            if (ex.kind == ExclusionKind::Application && LowerW(ex.appName) == rule.appName) {
                outError = rule.appName + L" is already excluded.";
                return false;
            }
        }
    }
    rules.push_back(std::move(rule));
    return true;
}

std::wstring FormatShortcutBinding(const ShortcutBinding& b) {
    if (!b.enabled || b.vk == 0) return L"Disabled";
    std::wstring out;
    if (b.modifiers & kModWin)   out += L"Win+";
    if (b.modifiers & kModCtrl)  out += L"Ctrl+";
    if (b.modifiers & kModAlt)   out += L"Alt+";
    if (b.modifiers & kModShift) out += L"Shift+";
    if ((b.vk >= 'A' && b.vk <= 'Z') || (b.vk >= '0' && b.vk <= '9')) {
        out.push_back(static_cast<wchar_t>(b.vk));
    } else if (b.vk >= 0x70 && b.vk <= 0x7B) {
        out += L"F" + std::to_wstring(b.vk - 0x70 + 1);
    } else {
        out += L"?";
    }
    return out;
}

UserPreferences SanitizePreferences(const UserPreferences& in) {
    UserPreferences p = in;
    p.schemaVersion = kSettingsSchemaVersion;
    if (static_cast<int>(p.theme) < 0 || static_cast<int>(p.theme) > 3) p.theme = ThemeModeEx::FollowWindows;
    if (static_cast<int>(p.density) < 0 || static_cast<int>(p.density) > 1) p.density = DensityMode::Comfortable;
    if (static_cast<int>(p.accent) < 0 || static_cast<int>(p.accent) > 6) p.accent = AccentPreset::Default;
    p.customAccentRgb &= 0xFFFFFF;
    if (static_cast<int>(p.refreshPreset) < 0 || static_cast<int>(p.refreshPreset) > 2) p.refreshPreset = RefreshPreset::Balanced;
    if (static_cast<int>(p.sortOrder) < 0 || static_cast<int>(p.sortOrder) > 3) p.sortOrder = ServiceSortOrder::DefaultGrouping;
    if (p.notificationCooldownSec < 10) p.notificationCooldownSec = 10;
    if (p.notificationCooldownSec > 3600) p.notificationCooldownSec = 3600;
    if (p.historyMaxEntries < 5) p.historyMaxEntries = 5;
    if (p.historyMaxEntries > 100) p.historyMaxEntries = 100;
    if (p.historyMaxAgeDays < 1) p.historyMaxAgeDays = 1;
    if (p.historyMaxAgeDays > 90) p.historyMaxAgeDays = 90;
    if (p.anchorMode < 0 || p.anchorMode > 2) p.anchorMode = 0;

    std::wstring dummy;
    if (!ValidateShortcutBinding(p.flyoutShortcut, dummy)) p.flyoutShortcut = DefaultFlyoutShortcut();
    if (!ValidateShortcutBinding(p.canvasShortcut, dummy)) p.canvasShortcut = DefaultCanvasShortcut();
    if (p.exclusions.size() > 64) p.exclusions.resize(64);
    return p;
}

bool IsExcludedFromPresentation(const std::vector<ExclusionRule>& rules,
                                const std::wstring& processName,
                                std::uint16_t port) {
    const std::wstring lowProc = LowerW(processName);
    for (const auto& r : rules) {
        if (r.kind == ExclusionKind::Port && r.port > 0 && r.port == port) {
            return true;
        }
        if (r.kind == ExclusionKind::Application && !r.appName.empty() && !lowProc.empty()) {
            if (lowProc == LowerW(r.appName)) return true;
        }
    }
    return false;
}

std::string ExportPreferencesJson(const UserPreferences& prefsIn) {
    const auto p = SanitizePreferences(prefsIn);
    std::ostringstream ss;
    ss << "{\n";
    ss << "  \"schemaVersion\": " << kSettingsSchemaVersion << ",\n";
    ss << "  \"theme\": " << static_cast<int>(p.theme) << ",\n";
    ss << "  \"density\": " << static_cast<int>(p.density) << ",\n";
    ss << "  \"animationsEnabled\": " << (p.animationsEnabled ? "true" : "false") << ",\n";
    ss << "  \"accent\": " << static_cast<int>(p.accent) << ",\n";
    ss << "  \"customAccentRgb\": " << p.customAccentRgb << ",\n";
    ss << "  \"refreshPreset\": " << static_cast<int>(p.refreshPreset) << ",\n";
    ss << "  \"showBackgroundServices\": " << (p.showBackgroundServices ? "true" : "false") << ",\n";
    ss << "  \"showUdpBindings\": " << (p.showUdpBindings ? "true" : "false") << ",\n";
    ss << "  \"sortOrder\": " << static_cast<int>(p.sortOrder) << ",\n";
    ss << "  \"watchNotifications\": " << (p.watchNotifications ? "true" : "false") << ",\n";
    ss << "  \"serverNotifications\": " << (p.serverNotifications ? "true" : "false") << ",\n";
    ss << "  \"soundEnabled\": " << (p.soundEnabled ? "true" : "false") << ",\n";
    ss << "  \"notificationCooldownSec\": " << p.notificationCooldownSec << ",\n";
    ss << "  \"quietMode\": " << (p.quietMode ? "true" : "false") << ",\n";
    ss << "  \"historyEnabled\": " << (p.historyEnabled ? "true" : "false") << ",\n";
    ss << "  \"historyMaxEntries\": " << p.historyMaxEntries << ",\n";
    ss << "  \"historyMaxAgeDays\": " << p.historyMaxAgeDays << ",\n";
    ss << "  \"flyoutMod\": " << p.flyoutShortcut.modifiers << ",\n";
    ss << "  \"flyoutVk\": " << p.flyoutShortcut.vk << ",\n";
    ss << "  \"flyoutEnabled\": " << (p.flyoutShortcut.enabled ? "true" : "false") << ",\n";
    ss << "  \"canvasMod\": " << p.canvasShortcut.modifiers << ",\n";
    ss << "  \"canvasVk\": " << p.canvasShortcut.vk << ",\n";
    ss << "  \"canvasEnabled\": " << (p.canvasShortcut.enabled ? "true" : "false") << ",\n";
    ss << "  \"anchorMode\": " << p.anchorMode << "\n";
    ss << "}\n";
    return ss.str();
}

PreferencesImportResult ImportPreferencesJson(const std::string& jsonUtf8,
                                              const UserPreferences& basePrefs) {
    PreferencesImportResult res;
    res.prefs = basePrefs;

    if (jsonUtf8.empty()) {
        res.errorMessage = L"Settings file is empty.";
        return res;
    }
    if (jsonUtf8.size() > kMaxSettingsImportBytes) {
        res.errorMessage = L"Settings file exceeds the 64 KiB maximum size.";
        return res;
    }

    const std::wstring wjson = Utf8ToW(jsonUtf8);
    bool hasSchema = false;
    std::uint32_t schemaVer = 0;
    bool typeError = false;
    std::wstring badField;
    UserPreferences next = basePrefs;

    const bool parsed = JsonObjectReader(wjson).Read([&](std::wstring_view key, std::wstring_view raw) {
        if (typeError) return;
        std::uint32_t u = 0;
        bool b = false;

        if (key == L"schemaVersion") {
            hasSchema = true;
            if (!ParseUintVal(raw, schemaVer)) { typeError = true; badField = L"schemaVersion"; }
        } else if (key == L"theme") {
            if (!ParseUintVal(raw, u) || u > 3) { typeError = true; badField = L"theme"; }
            else { next.theme = static_cast<ThemeModeEx>(u); res.previewSummary.push_back(L"Theme: " + std::wstring(ThemeModeExLabel(next.theme))); }
        } else if (key == L"density") {
            if (!ParseUintVal(raw, u) || u > 1) { typeError = true; badField = L"density"; }
            else { next.density = static_cast<DensityMode>(u); res.previewSummary.push_back(L"Density: " + std::wstring(DensityModeLabel(next.density))); }
        } else if (key == L"animationsEnabled") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"animationsEnabled"; }
            else next.animationsEnabled = b;
        } else if (key == L"accent") {
            if (!ParseUintVal(raw, u) || u > 6) { typeError = true; badField = L"accent"; }
            else { next.accent = static_cast<AccentPreset>(u); res.previewSummary.push_back(L"Accent: " + std::wstring(AccentPresetLabel(next.accent))); }
        } else if (key == L"customAccentRgb") {
            if (!ParseUintVal(raw, u) || u > 0xFFFFFF) { typeError = true; badField = L"customAccentRgb"; }
            else next.customAccentRgb = u;
        } else if (key == L"refreshPreset") {
            if (!ParseUintVal(raw, u) || u > 2) { typeError = true; badField = L"refreshPreset"; }
            else { next.refreshPreset = static_cast<RefreshPreset>(u); res.previewSummary.push_back(L"Refresh: " + std::wstring(RefreshPresetLabel(next.refreshPreset))); }
        } else if (key == L"showBackgroundServices") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"showBackgroundServices"; }
            else next.showBackgroundServices = b;
        } else if (key == L"showUdpBindings") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"showUdpBindings"; }
            else next.showUdpBindings = b;
        } else if (key == L"sortOrder") {
            if (!ParseUintVal(raw, u) || u > 3) { typeError = true; badField = L"sortOrder"; }
            else next.sortOrder = static_cast<ServiceSortOrder>(u);
        } else if (key == L"watchNotifications") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"watchNotifications"; }
            else next.watchNotifications = b;
        } else if (key == L"serverNotifications") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"serverNotifications"; }
            else next.serverNotifications = b;
        } else if (key == L"soundEnabled") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"soundEnabled"; }
            else next.soundEnabled = b;
        } else if (key == L"notificationCooldownSec") {
            if (!ParseUintVal(raw, u) || u < 10 || u > 3600) { typeError = true; badField = L"notificationCooldownSec"; }
            else next.notificationCooldownSec = u;
        } else if (key == L"quietMode") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"quietMode"; }
            else next.quietMode = b;
        } else if (key == L"historyEnabled") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"historyEnabled"; }
            else next.historyEnabled = b;
        } else if (key == L"historyMaxEntries") {
            if (!ParseUintVal(raw, u) || u < 5 || u > 100) { typeError = true; badField = L"historyMaxEntries"; }
            else next.historyMaxEntries = u;
        } else if (key == L"historyMaxAgeDays") {
            if (!ParseUintVal(raw, u) || u < 1 || u > 90) { typeError = true; badField = L"historyMaxAgeDays"; }
            else next.historyMaxAgeDays = u;
        } else if (key == L"flyoutMod") {
            if (!ParseUintVal(raw, u) || u > 15) { typeError = true; badField = L"flyoutMod"; }
            else next.flyoutShortcut.modifiers = u;
        } else if (key == L"flyoutVk") {
            if (!ParseUintVal(raw, u) || u > 0xFF) { typeError = true; badField = L"flyoutVk"; }
            else next.flyoutShortcut.vk = u;
        } else if (key == L"flyoutEnabled") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"flyoutEnabled"; }
            else next.flyoutShortcut.enabled = b;
        } else if (key == L"canvasMod") {
            if (!ParseUintVal(raw, u) || u > 15) { typeError = true; badField = L"canvasMod"; }
            else next.canvasShortcut.modifiers = u;
        } else if (key == L"canvasVk") {
            if (!ParseUintVal(raw, u) || u > 0xFF) { typeError = true; badField = L"canvasVk"; }
            else next.canvasShortcut.vk = u;
        } else if (key == L"canvasEnabled") {
            if (!ParseBoolVal(raw, b)) { typeError = true; badField = L"canvasEnabled"; }
            else next.canvasShortcut.enabled = b;
        } else if (key == L"anchorMode") {
            if (!ParseUintVal(raw, u) || u > 2) { typeError = true; badField = L"anchorMode"; }
            else next.anchorMode = static_cast<int>(u);
        }
        // Unknown / sensitive fields (e.g. executable paths, credentials) are intentionally ignored!
    });

    if (!parsed) {
        res.errorMessage = L"Malformed settings JSON.";
        return res;
    }
    if (!hasSchema) {
        res.errorMessage = L"Missing required schemaVersion field.";
        return res;
    }
    if (schemaVer == 0 || schemaVer > kSettingsSchemaVersion) {
        res.errorMessage = L"Unsupported settings schema version (" + std::to_wstring(schemaVer) + L").";
        return res;
    }
    if (typeError) {
        res.errorMessage = L"Invalid value for field '" + badField + L"'.";
        return res;
    }

    std::wstring scErr;
    if (!ValidateShortcutBinding(next.flyoutShortcut, scErr)) {
        res.errorMessage = L"Invalid flyout shortcut: " + scErr;
        return res;
    }
    if (!ValidateShortcutBinding(next.canvasShortcut, scErr)) {
        res.errorMessage = L"Invalid Canvas shortcut: " + scErr;
        return res;
    }

    res.valid = true;
    res.prefs = SanitizePreferences(next);
    if (res.previewSummary.empty()) {
        res.previewSummary.push_back(L"Valid PortPeek preferences (schema v" + std::to_wstring(schemaVer) + L")");
    }
    return res;
}

} // namespace PortPeekCore
