#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <string>
#include <vector>

namespace ToolchainRadar {

enum class ToolResolutionStatus {
    NotFound,
    Active,
    MultipleInstalls,
    StoreAlias,
    Shadowed
};

inline const wchar_t* ToolStatusLabel(ToolResolutionStatus st) {
    switch (st) {
    case ToolResolutionStatus::Active:           return L"Active";
    case ToolResolutionStatus::MultipleInstalls: return L"Multiple installs";
    case ToolResolutionStatus::StoreAlias:       return L"Windows Store alias";
    case ToolResolutionStatus::Shadowed:         return L"Shadowed";
    default:                                     return L"Not found";
    }
}

struct ToolchainEntry {
    std::wstring name;                   // e.g. "Node.js", "Python", "Git"
    std::wstring primaryBinary;          // e.g. "node.exe", "python.exe", "git.exe"
    std::wstring activeVersion;          // e.g. "22.4.1" or empty if unverified
    std::wstring versionSource;          // "PE metadata", "CLI probe", or "Unverified"
    std::wstring activePath;             // Resolved binary executed by default
    std::wstring pathScope;              // "Machine PATH", "User PATH", or "Process PATH"
    std::vector<std::wstring> allPaths;  // Distinct installations found in PATH order
    std::vector<std::wstring> additionalPaths; // Non-active installations
    bool isInstalled = false;            // Whether binary exists in PATH
    bool hasCollision = false;           // True only when a Store alias or untrusted shim shadows a real install
    bool hasMultipleInstalls = false;    // Informational: >1 distinct install found (not automatically a conflict!)
    bool hasWindowsStoreShim = false;    // WindowsApps execution alias detected
    bool isPackageManagerShim = false;   // e.g. scoop/winget/nvm/fnm/volta shim
    ToolResolutionStatus status = ToolResolutionStatus::NotFound;
    std::wstring warningMessage;         // Specific plain-text explanation (no emoji)
};

struct PathDiagnostics {
    size_t machineEntries = 0;
    size_t userEntries = 0;
    size_t duplicateEntries = 0;
    size_t missingDirs = 0;
    std::vector<std::wstring> duplicateDirs;
};

struct RadarScanResult {
    std::vector<ToolchainEntry> tools;
    size_t totalCollisions = 0;
    size_t totalToolsFound = 0;
    size_t totalMissing = 0;
    size_t totalMultipleInstalls = 0;
    PathDiagnostics pathDiagnostics;
    std::wstring summaryText;
    uint64_t scanDurationMs = 0;
};

// Pure PATH normalization and analysis helper (testable without scanning the real machine).
struct PathEntryInfo {
    std::wstring rawDir;
    std::wstring normalizedDir;
    std::wstring scope; // "Machine PATH", "User PATH", "Process PATH"
    bool isDuplicate = false;
    bool exists = true;
};

std::vector<PathEntryInfo> AnalyzePathEntries(
    const std::vector<std::pair<std::wstring, std::wstring>>& rawEntriesWithScope,
    bool checkFilesystem = true);

bool IsWindowsStoreAliasPath(const std::wstring& path);
bool IsPackageOrVersionManagerShim(const std::wstring& path);
bool IsSafeForVersionProbe(const std::wstring& exePath, const std::wstring& workspaceFolder = L"");

// Scans Machine/User/Process PATH and examines all recognized developer toolchains.
RadarScanResult ScanToolchains(bool forceRefresh = false, bool allowCliProbe = false,
                               const std::atomic<bool>* cancelFlag = nullptr);

// Formats a clean diagnostic Markdown report without emojis or sensitive environment variables.
std::wstring GenerateAuditMarkdown(const RadarScanResult& scan);

// Directly launches the Windows Environment Variables editor (sysdm.cpl)
void OpenEnvironmentVariablesEditor();

// Opens File Explorer highlighting a specific binary file
void RevealInExplorer(const std::wstring& filePath);

} // namespace ToolchainRadar
