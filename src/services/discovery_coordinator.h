#pragma once

#include "core/discovery_engine.h"

#include <condition_variable>
#include <functional>
#include <optional>
#include <thread>

namespace PortPeekCore {

class DiscoveryCoordinator {
public:
    using Notify = std::function<void(const DiscoveryBuildResult&)>;
    DiscoveryCoordinator(IDiscoverySource& source, IAliasSource& aliases,
                         IHttpProbe* probe, IResourceSampler* sampler, Notify notify);
    ~DiscoveryCoordinator();

    void SetVisible(bool visible);
    void SetIntervals(uint32_t visibleMs, uint32_t hiddenMs);
    uint64_t Refresh(std::wstring verifyKey = {}, bool verify = false);
    DiscoveryBuildResult Latest() const;

private:
    void Run();

    DiscoveryEngine m_engine;
    Notify m_notify;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_visible = false;
    bool m_stopping = false;
    uint32_t m_visibleIntervalMs = 5000;
    uint32_t m_hiddenIntervalMs = 30000;
    bool m_activeVerification = false;
    std::wstring m_activeVerifyKey;
    uint64_t m_generation = 1;
    std::optional<DiscoveryRequest> m_pending;
    DiscoveryBuildResult m_latest;
    std::atomic<bool> m_cancel{false};
    std::thread m_worker;
};

} // namespace PortPeekCore
