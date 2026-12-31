#pragma once

#include "core/discovery_engine.h"
#include <map>

namespace PortPeekCore {

class AliasManagerSource final : public IAliasSource {
public:
    void BeginObservation() override;
    bool Resolve(uint16_t port, const std::wstring& projectFolder, AliasEntry& outEntry) override;
    std::vector<AliasDiagnostic> Diagnostics() const override;

private:
    struct Workspace {
        std::vector<AliasEntry> entries;
        std::vector<AliasDiagnostic> diagnostics;
        std::chrono::steady_clock::time_point loadedAt;
        bool used = false;
    };
    std::map<std::wstring, Workspace> m_workspaces;
};

} // namespace PortPeekCore
