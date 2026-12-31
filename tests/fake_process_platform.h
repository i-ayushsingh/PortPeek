#pragma once

// Deterministic in-memory process platform used by Phase 2 policy/executor
// tests. It never touches the real OS process table.

#include "core/process_platform.h"
#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace FakePlatform {

using namespace PortPeekCore;

struct FakeProcessState {
    ProcessIdentity identity;
    bool exists = true;
    bool exited = false;
    bool accessDenied = false;
    bool openAccessDenied = false;
    bool openIdentityMismatch = false;
    bool gracefulSupported = true;
    bool gracefulExits = true;
    bool gracefulAccessDenied = false;
    bool forceAccessDenied = false;
    bool forceExits = true;
    bool cancelDuringGracefulWait = false;
    int gracefulRequests = 0;
    int forceRequests = 0;
};

struct FakeState {
    Pid selfPid = 90000;
    std::map<Pid, FakeProcessState> processes;
    std::vector<ObservedListener> listeners;
    bool listenersUnavailable = false;
    bool keepListenersOnExit = false;
    std::atomic<bool>* cancelFlag = nullptr;
    bool cancelAfterGracefulExit = false;
};

class FakeProcessHandle final : public IProcessHandle {
public:
    FakeProcessHandle(std::shared_ptr<FakeState> state, Pid pid, ProcessIdentity identity)
        : m_state(std::move(state)), m_pid(pid), m_identity(std::move(identity)) {}

    const ProcessIdentity& Identity() const override { return m_identity; }

    bool HasExited() override {
        auto it = m_state->processes.find(m_pid);
        if (it == m_state->processes.end()) return true;
        return !it->second.exists || it->second.exited;
    }

    bool WaitForExit(std::uint32_t, const std::atomic<bool>& cancel) override {
        auto it = m_state->processes.find(m_pid);
        if (it == m_state->processes.end() || !it->second.exists || it->second.exited) return true;
        if (it->second.cancelDuringGracefulWait) {
            if (m_state->cancelFlag) m_state->cancelFlag->store(true);
            return false;
        }
        if (cancel.load()) return false;
        return false;
    }

    GracefulRequestResult RequestGracefulClose() override {
        auto it = m_state->processes.find(m_pid);
        if (it == m_state->processes.end() || !it->second.exists || it->second.exited) {
            return GracefulRequestResult::Failed;
        }
        FakeProcessState& process = it->second;
        ++process.gracefulRequests;
        if (process.gracefulAccessDenied) return GracefulRequestResult::AccessDenied;
        if (!process.gracefulSupported) return GracefulRequestResult::Unsupported;
        if (process.gracefulExits && !process.cancelDuringGracefulWait) {
            MarkExited();
            if (m_state->cancelAfterGracefulExit && m_state->cancelFlag) {
                m_state->cancelFlag->store(true);
            }
        }
        return GracefulRequestResult::Requested;
    }

    TerminateResult ForceTerminate() override {
        auto it = m_state->processes.find(m_pid);
        if (it == m_state->processes.end() || !it->second.exists || it->second.exited) {
            return TerminateResult::Succeeded;
        }
        FakeProcessState& process = it->second;
        ++process.forceRequests;
        if (process.forceAccessDenied) return TerminateResult::AccessDenied;
        if (process.forceExits) {
            MarkExited();
        }
        return TerminateResult::Succeeded;
    }

private:
    void MarkExited() {
        auto it = m_state->processes.find(m_pid);
        if (it == m_state->processes.end()) return;
        it->second.exited = true;
        it->second.exists = false;
        if (!m_state->keepListenersOnExit) {
            auto& listeners = m_state->listeners;
            listeners.erase(
                std::remove_if(listeners.begin(), listeners.end(),
                               [&](const ObservedListener& listener) {
                                   return SameProcessIdentity(listener.owner, m_identity);
                               }),
                listeners.end());
        }
    }

    std::shared_ptr<FakeState> m_state;
    Pid m_pid;
    ProcessIdentity m_identity;
};

class FakeProcessPlatform final : public IProcessPlatform {
public:
    FakeProcessPlatform() : m_state(std::make_shared<FakeState>()) {}

    std::shared_ptr<FakeState> State() const { return m_state; }

    void SetSelfPid(Pid pid) { m_state->selfPid = pid; }
    void SetListenersUnavailable(bool unavailable) { m_state->listenersUnavailable = unavailable; }
    void SetKeepListenersOnExit(bool keep) { m_state->keepListenersOnExit = keep; }
    void SetCancelFlag(std::atomic<bool>* flag) { m_state->cancelFlag = flag; }
    void SetCancelAfterGracefulExit(bool value) { m_state->cancelAfterGracefulExit = value; }

    FakeProcessState& AddProcess(const ProcessIdentity& identity) {
        FakeProcessState state;
        state.identity = identity;
        m_state->processes[identity.pid] = state;
        return m_state->processes[identity.pid];
    }

    FakeProcessState* GetProcess(Pid pid) {
        auto it = m_state->processes.find(pid);
        return it == m_state->processes.end() ? nullptr : &it->second;
    }

    void AddListener(const ListenerEndpoint& endpoint, const ProcessIdentity& owner) {
        m_state->listeners.push_back({ endpoint, owner });
    }

    void ClearListeners() { m_state->listeners.clear(); }

    Pid SelfPid() const override { return m_state->selfPid; }

    ProcessObservation Inspect(Pid pid) override {
        ProcessObservation observation;
        auto it = m_state->processes.find(pid);
        if (it == m_state->processes.end() || !it->second.exists || it->second.exited) {
            return observation;
        }
        observation.exists = true;
        observation.accessDenied = it->second.accessDenied;
        observation.identity = it->second.identity;
        observation.identity.pid = pid;
        return observation;
    }

    ListenerProbeResult InspectListeners(std::uint16_t port) override {
        ListenerProbeResult result;
        if (m_state->listenersUnavailable) {
            result.available = false;
            return result;
        }
        result.available = true;
        for (const auto& listener : m_state->listeners) {
            if (listener.endpoint.port == port) result.listeners.push_back(listener);
        }
        return result;
    }

    std::unique_ptr<IProcessHandle> OpenVerified(
        Pid pid,
        CreationTime expectedCreationTime,
        OpenError& error) override {
        error = OpenError::None;
        auto it = m_state->processes.find(pid);
        if (it == m_state->processes.end() || !it->second.exists || it->second.exited) {
            error = OpenError::NotFound;
            return nullptr;
        }
        FakeProcessState& process = it->second;
        if (process.openAccessDenied || process.accessDenied) {
            error = OpenError::AccessDenied;
            return nullptr;
        }
        if (process.openIdentityMismatch || process.identity.creationTime != expectedCreationTime) {
            error = OpenError::IdentityMismatch;
            return nullptr;
        }
        return std::make_unique<FakeProcessHandle>(m_state, pid, process.identity);
    }

private:
    std::shared_ptr<FakeState> m_state;
};

inline ProcessIdentity MakeIdentity(Pid pid, CreationTime creationTime,
                                    const std::wstring& name,
                                    const std::wstring& path = L"") {
    ProcessIdentity identity;
    identity.pid = pid;
    identity.creationTime = creationTime;
    identity.name = name;
    identity.imagePath = path.empty() ? (L"C:\\owned\\" + name) : path;
    return identity;
}

inline ListenerEndpoint MakeEndpoint(std::uint16_t port, const std::wstring& address = L"127.0.0.1",
                                     const std::wstring& family = L"IPv4") {
    ListenerEndpoint endpoint;
    endpoint.protocol = L"tcp";
    endpoint.addressFamily = family;
    endpoint.address = address;
    endpoint.port = port;
    return endpoint;
}

inline StopTarget MakeStopTarget(const ProcessIdentity& identity,
                                 std::initializer_list<ListenerEndpoint> endpoints,
                                 const std::wstring& project = L"",
                                 std::uint64_t generation = 1) {
    StopTarget target;
    target.process = identity;
    for (const auto& endpoint : endpoints) target.listeners.push_back(endpoint);
    target.projectName = project;
    target.snapshotGeneration = generation;
    return target;
}

} // namespace FakePlatform
