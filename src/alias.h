#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/alias_store.h"

namespace AliasManager {

enum class AliasWriteStatus {
    Saved,
    InvalidInput,
    MissingWorkspace,
    ExternalModificationConflict,
    ManualEditRequired,
    ReadOnlyOrDenied,
    IoError
};

struct AliasWriteResult {
    AliasWriteStatus status = AliasWriteStatus::IoError;
    std::wstring targetPath;
    std::wstring message;
    bool Ok() const { return status == AliasWriteStatus::Saved; }
};

struct FileStamp {
    bool exists = false;
    uint64_t sizeBytes = 0;
    uint64_t lastWriteTime = 0;
};

// Initializes aliases from workspace .portpeek or user global config
void Initialize();

// Reloads aliases from disk
void Reload();

// Loads aliases from a specific workspace/project directory (.portpeek / portpeek.json / .portpeek.ini)
void LoadAliasesFromFolder(const std::wstring& folderPath);

// Gets custom alias for a port (legacy unscoped lookup).
std::wstring GetAliasForPort(uint16_t port);

// Project-folder-scoped lookup honoring workspace > user > example precedence.
bool ResolveAliasForPort(uint16_t port,
                         const std::wstring& projectFolder,
                         PortPeekCore::AliasEntry& outEntry);

// Diagnostics accumulated from malformed alias configuration files.
std::vector<PortPeekCore::AliasDiagnostic> GetAliasDiagnostics();
std::vector<PortPeekCore::AliasEntry> GetAliasEntries();
void ReadWorkspaceAliases(const std::wstring& folder, std::vector<PortPeekCore::AliasEntry>& entries,
                          std::vector<PortPeekCore::AliasDiagnostic>& diagnostics);

// Config path and external-modification stamp helpers.
std::wstring GetUserConfigPath();
std::wstring GetWorkspaceConfigPath(const std::wstring& workspaceFolder);
FileStamp GetFileStamp(const std::wstring& path);

// Safe atomic persistence for adding/editing/removing aliases.
// Detects external modifications if expectedStamp is provided and refuses to
// destructively rewrite files containing unsupported structure/comments.
AliasWriteResult SaveAliasPersistent(uint16_t port,
                                     const std::wstring& name,
                                     PortPeekCore::AliasSourceKind scope,
                                     const std::wstring& workspaceFolder = L"",
                                     const FileStamp* expectedStamp = nullptr);

AliasWriteResult RemoveAliasPersistent(uint16_t port,
                                       PortPeekCore::AliasSourceKind scope,
                                       const std::wstring& workspaceFolder = L"",
                                       const FileStamp* expectedStamp = nullptr);

// Sets an alias in memory (compatibility helper)
void SetAlias(uint16_t port, const std::wstring& name);

// Returns all registered aliases
std::unordered_map<uint16_t, std::wstring> GetAllAliases();

// Test seam: override user config base directory (pass empty to restore %USERPROFILE%).
void SetUserBaseDirForTesting(const std::wstring& dir);

} // namespace AliasManager
