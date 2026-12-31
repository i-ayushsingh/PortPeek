#pragma once

#include "services/discovery_coordinator.h"
#include "services/live_alias_source.h"
#include "app_discovery.h"
#include "radar.h"
#include "ports.h"

namespace PortPeekPlatform {

class TrayDiscovery {
public:
    explicit TrayDiscovery(HWND destination, UINT message);
    ~TrayDiscovery();

    void ScanEphe();
    void ScanRadar();
    void ReadTools(std::optional<std::vector<DiscoveredSession>>& ephe,
                   std::optional<ToolchainRadar::RadarScanResult>& radar,
                   std::optional<EpheDiscoveryReport>* epheReport = nullptr);
    struct Update {
        PortPeekCore::DiscoveryBuildResult result;
        std::shared_ptr<const std::vector<ListeningPort>> rows;
    };
    Update Latest();
    PortPeekCore::DiscoveryCoordinator& Coordinator() { return m_coordinator; }

private:
    void Deliver();
    void OnSnapshot(const PortPeekCore::DiscoveryBuildResult& result);
    void RunTools();

    const HWND m_destination;
    const UINT m_message;
    std::atomic<bool> m_posted{false};
    std::mutex m_updateMutex;
    Update m_update;
    std::unique_ptr<PortPeekCore::IDiscoverySource> m_source;
    std::unique_ptr<PortPeekCore::IHttpProbe> m_probe;
    std::unique_ptr<PortPeekCore::IResourceSampler> m_sampler;
    PortPeekCore::AliasManagerSource m_aliases;
    std::mutex m_toolsMutex;
    std::condition_variable m_toolsWake;
    bool m_stop = false;
    bool m_scanEphe = false;
    bool m_scanRadar = false;
    std::optional<std::vector<DiscoveredSession>> m_ephe;
    std::optional<EpheDiscoveryReport> m_epheReport;
    std::optional<ToolchainRadar::RadarScanResult> m_radar;
    PortPeekCore::DiscoveryCoordinator m_coordinator;
    std::thread m_tools;
};

} // namespace PortPeekPlatform
