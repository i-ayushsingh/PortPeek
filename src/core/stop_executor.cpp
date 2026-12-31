#include "core/stop_executor.h"

#include <algorithm>
#include <set>
#include <sstream>

namespace PortPeekCore {

namespace {

struct ListenerCheck {
    bool available = true;
    bool anyCapturedOwned = false;
    bool ownershipChanged = false;
    std::wstring detail;
};

struct ReleaseCheck {
    bool available = true;
    bool released = true;
    std::wstring detail;
};

std::vector<std::uint16_t> UniquePorts(const StopTarget& target) {
    std::vector<std::uint16_t> ports;
    for (const auto& endpoint : target.listeners) {
        if (endpoint.port == 0) continue;
        if (std::find(ports.begin(), ports.end(), endpoint.port) == ports.end()) {
            ports.push_back(endpoint.port);
        }
    }
    return ports;
}

ListenerCheck CheckCapturedListeners(IProcessPlatform& platform, const StopTarget& target) {
    ListenerCheck result;
    if (target.listeners.empty()) return result;

    struct PortProbe {
        std::uint16_t port = 0;
        ListenerProbeResult probe;
    };
    std::vector<PortProbe> probes;

    for (const auto& endpoint : target.listeners) {
        ListenerProbeResult* probe = nullptr;
        for (auto& cached : probes) {
            if (cached.port == endpoint.port) {
                probe = &cached.probe;
                break;
            }
        }
        if (!probe) {
            PortProbe entry;
            entry.port = endpoint.port;
            entry.probe = platform.InspectListeners(endpoint.port);
            probes.push_back(std::move(entry));
            probe = &probes.back().probe;
        }
        if (!probe->available) {
            result.available = false;
            result.detail = L"Listener table is unavailable; refusing to act.";
            return result;
        }

        bool found = false;
        for (const auto& observed : probe->listeners) {
            if (!SameListenerEndpoint(observed.endpoint, endpoint)) continue;
            found = true;
            if (SameProcessIdentity(observed.owner, target.process)) {
                result.anyCapturedOwned = true;
            } else {
                result.ownershipChanged = true;
                result.detail = L"Listener ownership changed before action (port " +
                                std::to_wstring(endpoint.port) + L" is now owned by " +
                                (observed.owner.name.empty() ? L"another process" : observed.owner.name) +
                                L", PID " + std::to_wstring(observed.owner.pid) + L").";
                return result;
            }
        }
        (void)found;
    }
    return result;
}

ReleaseCheck CheckListenersReleasedAfterExit(IProcessPlatform& platform, const StopTarget& target) {
    ReleaseCheck result;
    const auto ports = UniquePorts(target);
    for (std::uint16_t port : ports) {
        ListenerProbeResult probe = platform.InspectListeners(port);
        if (!probe.available) {
            result.available = false;
            result.released = false;
            result.detail = L"Process exited but listener state could not be verified for port " +
                            std::to_wstring(port) + L".";
            return result;
        }
        for (const auto& observed : probe.listeners) {
            result.released = false;
            result.detail = L"Process exited but port " + std::to_wstring(port) +
                            L" is still occupied by " +
                            (observed.owner.name.empty() ? L"a listener" : observed.owner.name) +
                            L" (PID " + std::to_wstring(observed.owner.pid) + L").";
            return result;
        }
    }
    return result;
}

StopTargetResult MakeResult(
    const StopTarget& target,
    StopMode mode,
    StopStatus status,
    bool forced,
    bool portReleased,
    const std::wstring& detail) {
    StopTargetResult result;
    result.process = target.process;
    result.ports = UniquePorts(target);
    result.mode = mode;
    result.status = status;
    result.forced = forced;
    result.portReleased = portReleased;
    result.detail = detail;
    return result;
}

StopStatus MapOpenErrorForFreshFailure(IProcessPlatform& platform, const StopTarget& target,
                                       OpenError error, std::wstring& detail, bool& portReleased) {
    if (error == OpenError::NotFound) {
        ReleaseCheck release = CheckListenersReleasedAfterExit(platform, target);
        if (!release.released) {
            detail = release.detail;
            portReleased = false;
            return StopStatus::PortStillOccupied;
        }
        detail = L"Process exited before it could be opened.";
        portReleased = target.listeners.empty() ? false : true;
        return StopStatus::AlreadyExited;
    }
    if (error == OpenError::AccessDenied) {
        detail = L"Access denied opening the target process.";
        return StopStatus::AccessDenied;
    }
    if (error == OpenError::IdentityMismatch) {
        detail = L"Process identity changed before action (PID reuse or executable changed).";
        return StopStatus::IdentityMismatch;
    }
    detail = L"Could not open the target process.";
    return StopStatus::Failed;
}

} // namespace

const wchar_t* StopBatchOutcomeText(StopBatchOutcome outcome) {
    switch (outcome) {
    case StopBatchOutcome::Completed: return L"Completed";
    case StopBatchOutcome::PartiallyCompleted: return L"Partially completed";
    case StopBatchOutcome::Cancelled: return L"Cancelled";
    case StopBatchOutcome::Failed: return L"Failed";
    case StopBatchOutcome::NoTargets: return L"No targets";
    }
    return L"Failed";
}

std::wstring FormatStopBatchResult(const StopBatchResult& result) {
    std::wstringstream ss;
    ss << L"Outcome: " << StopBatchOutcomeText(result.outcome) << L"\n";
    for (const auto& entry : result.results) {
        const std::wstring name = entry.process.name.empty() ? L"Unknown process" : entry.process.name;
        ss << L"\n" << name << L" (PID " << entry.process.pid << L"): "
           << StopStatusText(entry.status);
        if (entry.forced) ss << L" [forced]";
        if (!entry.ports.empty()) {
            ss << L" — port(s)";
            for (std::uint16_t port : entry.ports) ss << L" " << port;
            ss << (entry.portReleased ? L" released" : L" not verified released");
        }
        if (!entry.detail.empty()) {
            ss << L"\n  " << entry.detail;
        }
        ss << L"\n";
    }
    if (result.results.empty()) {
        ss << L"No targets were processed.\n";
    }
    return ss.str();
}

StopBatchResult ExecuteStopBatch(
    IProcessPlatform& platform,
    const std::vector<StopTarget>& requested,
    StopMode mode,
    Pid selfPid,
    const std::atomic<bool>* cancel,
    std::uint32_t gracefulTimeoutMs,
    std::uint32_t forcedTimeoutMs) {
    StopBatchResult batch;
    const StopPlan plan = BuildStopPlan(requested, selfPid);
    const std::atomic<bool> neverCancel{ false };
    const std::atomic<bool>& cancelRef = cancel ? *cancel : neverCancel;
    const bool hasListeners = [&]() {
        for (const auto& target : requested) {
            if (!target.listeners.empty()) return true;
        }
        return false;
    }();
    (void)hasListeners;

    auto finish = [&]() -> StopBatchResult {
        if (batch.results.empty()) {
            batch.outcome = StopBatchOutcome::NoTargets;
            return batch;
        }
        bool allSuccess = true;
        bool anySuccess = false;
        bool anyCancelled = false;
        for (const auto& result : batch.results) {
            if (result.status == StopStatus::Cancelled) anyCancelled = true;
            if (IsStopSuccess(result.status)) {
                anySuccess = true;
            } else {
                allSuccess = false;
            }
        }
        if (allSuccess) {
            batch.outcome = StopBatchOutcome::Completed;
        } else if (anyCancelled && !anySuccess) {
            batch.outcome = StopBatchOutcome::Cancelled;
        } else if (anyCancelled || anySuccess) {
            batch.outcome = StopBatchOutcome::PartiallyCompleted;
        } else {
            batch.outcome = StopBatchOutcome::Failed;
        }
        return batch;
    };

    for (const auto& target : plan.targets) {
        if (cancelRef.load()) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::Cancelled, false, false,
                L"Cancelled before action was started."));
            continue;
        }

        const bool targetHasListeners = !target.listeners.empty();

        // 1. Fresh process observation. Never trust the captured row alone.
        ProcessObservation observation = platform.Inspect(target.process.pid);
        if (!observation.exists) {
            ReleaseCheck release = CheckListenersReleasedAfterExit(platform, target);
            if (!release.released) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::PortStillOccupied, false, false, release.detail));
            } else {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::AlreadyExited, false, targetHasListeners,
                    L"Process already exited before stop."));
            }
            continue;
        }

        if (observation.accessDenied) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::AccessDenied, false, false,
                L"Access denied while revalidating the target process."));
            continue;
        }
        if (!SameProcessIdentity(observation.identity, target.process)) {
            std::wstring detail = L"Process identity no longer matches the captured target";
            if (observation.identity.name.empty()) {
                detail += L" (PID may have been reused).";
            } else {
                detail += L": PID " + std::to_wstring(target.process.pid) +
                          L" now belongs to " + observation.identity.name + L".";
            }
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::IdentityMismatch, false, false, detail));
            continue;
        }
        if (!target.process.HasStableIdentity()) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::MissingIdentity, false, false,
                L"Stable process identity is unavailable; refusing to act."));
            continue;
        }

        // 2. Fresh listener ownership validation before opening/acting.
        if (targetHasListeners) {
            ListenerCheck check = CheckCapturedListeners(platform, target);
            if (!check.available) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::Failed, false, false, check.detail));
                continue;
            }
            if (check.ownershipChanged) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::OwnershipChanged, false, false, check.detail));
                continue;
            }
            if (!check.anyCapturedOwned) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::PortReleased, false, true,
                    L"Selected listener is no longer owned by the target; no action taken."));
                continue;
            }
        }

        // 3. Open and retain a handle that is verified against the captured
        //    identity. The same handle is used for the action, avoiding a
        //    reopen race after validation.
        OpenError openError = OpenError::None;
        std::unique_ptr<IProcessHandle> handle =
            platform.OpenVerified(target.process.pid, target.process.creationTime, openError);
        if (!handle) {
            bool portReleased = false;
            std::wstring detail;
            StopStatus status = MapOpenErrorForFreshFailure(
                platform, target, openError, detail, portReleased);
            batch.results.push_back(MakeResult(
                target, mode, status, false, portReleased, detail));
            continue;
        }

        // 4. Revalidate listener ownership immediately before acting.
        if (targetHasListeners) {
            ListenerCheck recheck = CheckCapturedListeners(platform, target);
            if (!recheck.available) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::Failed, false, false, recheck.detail));
                continue;
            }
            if (recheck.ownershipChanged) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::OwnershipChanged, false, false, recheck.detail));
                continue;
            }
            if (!recheck.anyCapturedOwned) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::PortReleased, false, true,
                    L"Selected listener was released before action; no action taken."));
                continue;
            }
        }

        if (cancelRef.load()) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::Cancelled, false, false,
                L"Cancelled before action was started."));
            continue;
        }

        if (mode == StopMode::Graceful) {
            GracefulRequestResult graceful = handle->RequestGracefulClose();
            if (graceful == GracefulRequestResult::Unsupported) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::GracefulShutdownUnsupported, false, false,
                    L"No graceful shutdown mechanism is available for this process; "
                    L"explicit force confirmation is required."));
                continue;
            }
            if (graceful == GracefulRequestResult::AccessDenied) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::AccessDenied, false, false,
                    L"Access denied requesting a graceful close."));
                continue;
            }
            if (graceful != GracefulRequestResult::Requested) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::Failed, false, false,
                    L"Failed to request graceful close."));
                continue;
            }

            bool exited = handle->WaitForExit(gracefulTimeoutMs, cancelRef);
            if (!exited) {
                if (cancelRef.load()) {
                    batch.results.push_back(MakeResult(
                        target, mode, StopStatus::Cancelled, false, false,
                        L"Cancelled while waiting for graceful shutdown."));
                } else {
                    batch.results.push_back(MakeResult(
                        target, mode, StopStatus::TimedOut, false, false,
                        L"Timed out waiting for graceful shutdown; no forced action was taken."));
                }
                continue;
            }

            if (handle->HasExited()) {
                ReleaseCheck release = CheckListenersReleasedAfterExit(platform, target);
                if (!release.released) {
                    batch.results.push_back(MakeResult(
                        target, mode, StopStatus::PortStillOccupied, false, false, release.detail));
                } else {
                    batch.results.push_back(MakeResult(
                        target, mode, StopStatus::Stopped, false, targetHasListeners,
                        L"Graceful stop completed and process exit was verified."));
                }
            } else {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::TimedOut, false, false,
                    L"Process did not exit after graceful shutdown."));
            }
            continue;
        }

        // Forced mode requires an explicit caller-side confirmation. This
        // executor never upgrades a graceful failure to forced by itself.
        if (handle->HasExited()) {
            ReleaseCheck release = CheckListenersReleasedAfterExit(platform, target);
            if (!release.released) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::PortStillOccupied, false, false, release.detail));
            } else {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::AlreadyExited, false, targetHasListeners,
                    L"Process exited before forced termination was issued."));
            }
            continue;
        }

        TerminateResult terminated = handle->ForceTerminate();
        if (terminated == TerminateResult::AccessDenied) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::AccessDenied, false, false,
                L"Access denied forcing the process to stop."));
            continue;
        }
        if (terminated == TerminateResult::Failed) {
            if (!handle->HasExited()) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::Failed, false, false,
                    L"Forced termination request failed."));
                continue;
            }
        }

        bool exited = handle->WaitForExit(forcedTimeoutMs, cancelRef);
        if (!exited || !handle->HasExited()) {
            if (cancelRef.load()) {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::Cancelled, true, false,
                    L"Force termination was requested; cancellation interrupted outcome verification."));
            } else {
                batch.results.push_back(MakeResult(
                    target, mode, StopStatus::TimedOut, true, false,
                    L"Force termination was requested but process exit was not verified before timeout."));
            }
            continue;
        }

        ReleaseCheck release = CheckListenersReleasedAfterExit(platform, target);
        if (!release.released) {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::PortStillOccupied, true, false, release.detail));
        } else {
            batch.results.push_back(MakeResult(
                target, mode, StopStatus::Stopped, true, targetHasListeners,
                L"Force stop completed and process exit was verified."));
        }
    }

    for (const auto& refusal : plan.refusals) {
        batch.results.push_back(MakeResult(
            refusal.target, mode, refusal.status, false, false, refusal.detail));
    }

    return finish();
}

} // namespace PortPeekCore
