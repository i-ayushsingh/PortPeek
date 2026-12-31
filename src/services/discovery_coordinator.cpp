#include "services/discovery_coordinator.h"

#include <algorithm>

namespace PortPeekCore {

DiscoveryCoordinator::DiscoveryCoordinator(IDiscoverySource& source, IAliasSource& aliases,
                                           IHttpProbe* probe, IResourceSampler* sampler,
                                           Notify notify)
    : m_engine(source, aliases, probe, sampler), m_notify(std::move(notify)),
      m_pending(DiscoveryRequest{}) {
    m_pending->requestGeneration = m_generation;
    m_pending->reason = RefreshReason::Initial;
    m_worker = std::thread(&DiscoveryCoordinator::Run, this);
}

DiscoveryCoordinator::~DiscoveryCoordinator() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = true;
        m_cancel.store(true);
    }
    m_wake.notify_one();
    m_worker.join();
}

void DiscoveryCoordinator::SetIntervals(uint32_t visibleMs, uint32_t hiddenMs) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_visibleIntervalMs = std::max<uint32_t>(1000, std::min<uint32_t>(60000, visibleMs));
        m_hiddenIntervalMs = std::max<uint32_t>(5000, std::min<uint32_t>(300000, hiddenMs));
    }
    m_wake.notify_one();
}

void DiscoveryCoordinator::SetVisible(bool visible) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_visible == visible) return;
        m_visible = visible;
        if (!visible) {
            if (m_activeVerification) {
                m_cancel.store(true);
                if (!m_pending) {
                    m_pending.emplace();
                    m_pending->requestGeneration = ++m_generation;
                }
            }
            if (m_pending) {
                m_pending->reason = RefreshReason::Background;
                m_pending->resourceSampleKeys.clear();
            }
        } else if (!m_pending && m_latest.snapshot) {
            m_pending.emplace();
            m_pending->requestGeneration = ++m_generation;
        }
    }
    m_wake.notify_one();
}

uint64_t DiscoveryCoordinator::Refresh(std::wstring verifyKey, bool verify) {
    uint64_t generation;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (verify && m_visible) {
            if (m_pending && m_pending->reason == RefreshReason::UserRequested &&
                m_pending->selectedServiceKey == verifyKey) return m_pending->requestGeneration;
            if (!m_pending && m_activeVerification && !m_cancel.load() && m_activeVerifyKey == verifyKey) return m_generation;
        }
        m_pending.emplace();
        generation = m_pending->requestGeneration = ++m_generation;
        if (verify && m_visible) {
            m_pending->reason = RefreshReason::UserRequested;
            m_pending->forceFreshProbe = true;
            m_pending->selectedServiceKey = std::move(verifyKey);
            if (!m_pending->selectedServiceKey.empty()) {
                m_pending->maxProbeTargets = 1;
                m_pending->resourceSampleKeys.push_back(m_pending->selectedServiceKey);
            }
        }
        m_cancel.store(true);
    }
    m_wake.notify_one();
    return generation;
}

DiscoveryBuildResult DiscoveryCoordinator::Latest() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_latest;
}

void DiscoveryCoordinator::Run() {
    using Clock = std::chrono::steady_clock;
    auto lastCompletion = Clock::now();
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_stopping) {
        if (!m_pending) {
            const auto deadline = lastCompletion + std::chrono::milliseconds(m_visible ? m_visibleIntervalMs : m_hiddenIntervalMs);
            if (m_wake.wait_until(lock, deadline) != std::cv_status::timeout) continue;
            m_pending.emplace();
            m_pending->requestGeneration = ++m_generation;
        }
        auto request = std::move(*m_pending);
        m_pending.reset();
        auto previous = m_latest.snapshot;
        request.previousSnapshot = previous.get();
        m_activeVerification = request.reason == RefreshReason::UserRequested;
        m_activeVerifyKey = request.selectedServiceKey;
        m_cancel.store(false);
        lock.unlock();

        DiscoveryBuildResult result;
        try {
            result = m_engine.BuildSnapshot(request, m_cancel);
        } catch (const std::exception&) {
            result.failed = true;
            result.failureReason = L"Endpoint discovery failed. Refresh to try again.";
        }

        lock.lock();
        lastCompletion = Clock::now();
        m_activeVerification = false;
        if (m_stopping || m_cancel.load() || result.cancelled || request.requestGeneration != m_generation) continue;
        result.generation = request.requestGeneration;
        if (!result.snapshot || result.failed) result.snapshot = std::move(previous);
        m_latest = result;
        lock.unlock();
        if (m_notify) m_notify(result);
        lock.lock();
    }
}

} // namespace PortPeekCore
