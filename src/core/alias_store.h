#pragma once

// Deterministic, scoped port-alias model (Phase 3 ALIAS-001 slice).
// User-defined aliases are separate from example defaults and never mutate
// verified technical service identity.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class AliasSourceKind {
    ExampleDefault,
    User,
    Workspace
};

inline const wchar_t* AliasSourceLabel(AliasSourceKind kind) {
    switch (kind) {
    case AliasSourceKind::User: return L"User-defined";
    case AliasSourceKind::Workspace: return L"Workspace";
    default: return L"Example default";
    }
}

struct AliasEntry {
    std::uint16_t port = 0;
    std::wstring alias;
    AliasSourceKind source = AliasSourceKind::ExampleDefault;
    std::wstring workspacePath;  // non-empty for Workspace aliases
    std::wstring originPath;
};

struct AliasDiagnostic {
    std::wstring originPath;
    size_t line = 0;
    std::wstring message;
};

struct AliasParseResult {
    std::vector<AliasEntry> entries;
    std::vector<AliasDiagnostic> diagnostics;
    bool valid = true;
    bool formatJson = false;
};

// Parses bounded JSON (object keyed by numeric port) or INI (port=name)
// content. Invalid entries produce diagnostics and are skipped; malformed
// containers (e.g. unterminated JSON object) mark the result invalid so
// callers can report a useful configuration problem.
AliasParseResult ParseAliasConfig(const std::wstring& content,
                                  const std::wstring& originPath,
                                  AliasSourceKind source,
                                  const std::wstring& workspacePath);

class AliasCatalog {
public:
    void Clear();
    void AddExamples();
    void ReplaceSource(AliasSourceKind source, const std::wstring& workspacePath,
                       const std::vector<AliasEntry>& entries);

    // Resolves by precedence: matching workspace > user > example default.
    // Workspace aliases never apply to unrelated projects.
    bool Resolve(std::uint16_t port,
                 const std::wstring& projectFolder,
                 AliasEntry& outEntry) const;

    // Legacy/unscoped lookup (used only for compatibility surfaces such as a
    // preferences list). Precedence remains workspace > user > example; if
    // several workspaces define the same port, the most recently loaded wins.
    bool ResolveUnscoped(std::uint16_t port, AliasEntry& outEntry) const;

    std::vector<AliasEntry> All() const;

private:
    std::vector<AliasEntry> m_examples;
    std::vector<AliasEntry> m_user;
    std::vector<AliasEntry> m_workspace;
};

bool WorkspaceScopeMatches(const std::wstring& workspacePath, const std::wstring& projectFolder);

} // namespace PortPeekCore
