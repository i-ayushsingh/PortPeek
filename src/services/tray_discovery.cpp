#include "services/tray_discovery.h"
#include "platform/win32_discovery_source.h"
#include "platform/win32_http_probe.h"

namespace PortPeekPlatform {

TrayDiscovery::TrayDiscovery(HWND destination, UINT message)
    : m_destination(destination), m_message(message), m_source(CreateWin32DiscoverySource()),
      m_probe(CreateWin32HttpProbe()), m_sampler(CreateWin32ResourceSampler()),
      m_coordinator(*m_source, m_aliases, m_probe.get(), m_sampler.get(),
                    [this](const auto& result) { OnSnapshot(result); }) {}

TrayDiscovery::~TrayDiscovery() {
    {
        std::lock_guard<std::mutex> lock(m_toolsMutex);
        m_stop = true;
    }
    m_toolsWake.notify_one();
    if (m_tools.joinable()) m_tools.join();
}

void TrayDiscovery::Deliver() {
    if (!m_posted.exchange(true) && !PostMessageW(m_destination, m_message, 0, 0)) {
        m_posted.store(false);
    }
}

TrayDiscovery::Update TrayDiscovery::Latest() {
    m_posted.store(false);
    std::lock_guard<std::mutex> lock(m_updateMutex);
    return m_update;
}

void TrayDiscovery::OnSnapshot(const PortPeekCore::DiscoveryBuildResult& result) {
    Update update;
    update.result = result;
    if (!result.failed && result.snapshot) {
        try {
            update.rows = std::make_shared<const std::vector<ListeningPort>>(ProjectDiscoveryRows(*result.snapshot));
        } catch (const std::exception&) {
            update.result.failed = true;
            update.result.failureReason = L"Could not prepare the endpoint list. Refresh to try again.";
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_updateMutex);
        m_update = std::move(update);
    }
    Deliver();
}

void TrayDiscovery::ScanEphe() {
    {
        std::lock_guard<std::mutex> lock(m_toolsMutex);
        if (!m_tools.joinable()) m_tools = std::thread(&TrayDiscovery::RunTools, this);
        m_scanEphe = true;
    }
    m_toolsWake.notify_one();
}

void TrayDiscovery::ScanRadar() {
    {
        std::lock_guard<std::mutex> lock(m_toolsMutex);
        if (!m_tools.joinable()) m_tools = std::thread(&TrayDiscovery::RunTools, this);
        m_scanRadar = true;
    }
    m_toolsWake.notify_one();
}

void TrayDiscovery::ReadTools(std::optional<std::vector<DiscoveredSession>>& ephe,
                              std::optional<ToolchainRadar::RadarScanResult>& radar,
                              std::optional<EpheDiscoveryReport>* epheReport) {
    std::lock_guard<std::mutex> lock(m_toolsMutex);
    ephe = std::move(m_ephe);
    radar = std::move(m_radar);
    if (epheReport) *epheReport = std::move(m_epheReport);
    m_ephe.reset();
    m_epheReport.reset();
    m_radar.reset();
}

void TrayDiscovery::RunTools() {
    std::unique_lock<std::mutex> lock(m_toolsMutex);
    while (true) {
        m_toolsWake.wait(lock, [&] { return m_stop || m_scanEphe || m_scanRadar; });
        if (m_stop) return;
        const bool ephe = std::exchange(m_scanEphe, false);
        const bool radar = std::exchange(m_scanRadar, false);
        lock.unlock();
        if (ephe) {
            auto report = EpheDiscoveryProvider::DiscoverDetailed(L"", true, true);
            auto sessions = report.sessions;
            lock.lock();
            m_ephe = std::move(sessions);
            m_epheReport = std::move(report);
            lock.unlock();
            Deliver();
        }
        if (radar) {
            auto result = ToolchainRadar::ScanToolchains(true, false);
            lock.lock();
            m_radar = std::move(result);
            lock.unlock();
            Deliver();
        }
        lock.lock();
    }
}

} // namespace PortPeekPlatform
