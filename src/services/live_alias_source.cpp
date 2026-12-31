#include "services/live_alias_source.h"
#include "alias.h"

namespace PortPeekCore {

void AliasManagerSource::BeginObservation() {
    AliasManager::Initialize();
    for (auto it = m_workspaces.begin(); it != m_workspaces.end();) {
        if (!it->second.used) it = m_workspaces.erase(it);
        else { it->second.used = false; ++it; }
    }
}

bool AliasManagerSource::Resolve(std::uint16_t port,
                                 const std::wstring& projectFolder,
                                 AliasEntry& outEntry) {
    std::wstring folder = projectFolder;
    for (int depth = 0; depth < 4 && folder.size() > 3; ++depth) {
        const auto key = ToLowerCopy(folder);
        auto found = m_workspaces.find(key);
        if (found == m_workspaces.end()) {
            if (m_workspaces.size() >= 512) break;
            found = m_workspaces.try_emplace(key).first;
        }
        auto& workspace = found->second;
        const auto now = std::chrono::steady_clock::now();
        if (now - workspace.loadedAt >= std::chrono::seconds(30)) {
            workspace.entries.clear();
            workspace.diagnostics.clear();
            AliasManager::ReadWorkspaceAliases(folder, workspace.entries, workspace.diagnostics);
            workspace.loadedAt = now;
        }
        workspace.used = true;
        for (auto it = workspace.entries.rbegin(); it != workspace.entries.rend(); ++it) {
            if (it->port == port) { outEntry = *it; return true; }
        }
        const auto slash = folder.find_last_of(L"\\/");
        if (slash == std::wstring::npos || slash <= 2) break;
        folder.resize(slash);
    }
    return AliasManager::ResolveAliasForPort(port, {}, outEntry);
}

std::vector<AliasDiagnostic> AliasManagerSource::Diagnostics() const {
    auto diagnostics = AliasManager::GetAliasDiagnostics();
    for (const auto& [path, workspace] : m_workspaces) {
        if (!workspace.used) continue;
        for (const auto& entry : workspace.diagnostics) {
            if (diagnostics.size() >= 128) return diagnostics;
            diagnostics.push_back(entry);
        }
    }
    return diagnostics;
}

} // namespace PortPeekCore
