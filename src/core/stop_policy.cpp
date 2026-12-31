#include "core/stop_policy.h"

#include <algorithm>
#include <sstream>

namespace PortPeekCore {

namespace {

std::wstring ToLowerCopy(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return value;
}

bool IsProtectedSystemName(const std::wstring& lowerName) {
    static const wchar_t* const kProtectedNames[] = {
        L"system", L"system idle process", L"registry", L"smss.exe", L"csrss.exe",
        L"wininit.exe", L"winlogon.exe", L"services.exe", L"lsass.exe", L"lsaiso.exe",
        L"svchost.exe", L"dwm.exe", L"explorer.exe", L"fontdrvhost.exe",
        L"spoolsv.exe", L"taskhostw.exe", L"sihost.exe", L"runtimebroker.exe"
    };
    for (const wchar_t* name : kProtectedNames) {
        if (lowerName == name) return true;
    }
    return false;
}

bool IsPortPeekName(const std::wstring& lowerName) {
    return lowerName == L"portpeek.exe" ||
           lowerName == L"portpeek-latest.exe" ||
           lowerName.rfind(L"portpeek-", 0) == 0 && lowerName.size() > 4 &&
               lowerName.compare(lowerName.size() - 4, 4, L".exe") == 0;
}

bool HasEndpoint(const StopTarget& target, const ListenerEndpoint& endpoint) {
    for (const auto& existing : target.listeners) {
        if (SameListenerEndpoint(existing, endpoint)) return true;
    }
    return false;
}

void MergeTarget(StopTarget& destination, const StopTarget& source) {
    for (const auto& endpoint : source.listeners) {
        if (!HasEndpoint(destination, endpoint)) {
            destination.listeners.push_back(endpoint);
        }
    }
    for (Pid other : source.otherListenerPids) {
        if (other != destination.process.pid &&
            std::find(destination.otherListenerPids.begin(), destination.otherListenerPids.end(), other) ==
                destination.otherListenerPids.end()) {
            destination.otherListenerPids.push_back(other);
        }
    }
    if (destination.projectName.empty()) destination.projectName = source.projectName;
    if (destination.projectFolder.empty()) destination.projectFolder = source.projectFolder;
    if (source.snapshotGeneration > destination.snapshotGeneration) {
        destination.snapshotGeneration = source.snapshotGeneration;
    }
}

} // namespace

const wchar_t* StopStatusText(StopStatus status) {
    switch (status) {
    case StopStatus::Stopped: return L"Stopped";
    case StopStatus::AlreadyExited: return L"Already exited";
    case StopStatus::PortReleased: return L"Port released";
    case StopStatus::PortStillOccupied: return L"Port still occupied";
    case StopStatus::OwnershipChanged: return L"Ownership changed";
    case StopStatus::AccessDenied: return L"Access denied";
    case StopStatus::IdentityMismatch: return L"Identity mismatch";
    case StopStatus::GracefulShutdownUnsupported: return L"Graceful shutdown unsupported";
    case StopStatus::TimedOut: return L"Timed out";
    case StopStatus::PartiallyCompleted: return L"Partially completed";
    case StopStatus::Cancelled: return L"Cancelled";
    case StopStatus::Failed: return L"Failed";
    case StopStatus::ProtectedTarget: return L"Protected target";
    case StopStatus::MissingIdentity: return L"Missing stable identity";
    }
    return L"Failed";
}

bool IsStopSuccess(StopStatus status) {
    return status == StopStatus::Stopped ||
           status == StopStatus::AlreadyExited ||
           status == StopStatus::PortReleased;
}

ProtectionKind ClassifyProcessProtection(const ProcessIdentity& process, Pid selfPid) {
    if (process.pid <= 4) {
        return ProtectionKind::SystemCritical;
    }
    const std::wstring lowerName = ToLowerCopy(process.name);
    if (process.pid == selfPid || IsPortPeekName(lowerName)) {
        return ProtectionKind::PortPeekSelf;
    }
    if (IsProtectedSystemName(lowerName)) {
        return ProtectionKind::ProtectedSystemName;
    }
    return ProtectionKind::None;
}

StopStatus ValidateTargetForStop(const ProcessIdentity& process, Pid selfPid, std::wstring& detail) {
    const ProtectionKind protection = ClassifyProcessProtection(process, selfPid);
    if (protection == ProtectionKind::SystemCritical) {
        detail = L"Refused: system process cannot be stopped.";
        return StopStatus::ProtectedTarget;
    }
    if (protection == ProtectionKind::PortPeekSelf) {
        detail = L"Refused: PortPeek does not stop itself or another PortPeek instance.";
        return StopStatus::ProtectedTarget;
    }
    if (protection == ProtectionKind::ProtectedSystemName) {
        detail = L"Refused: protected Windows shell/service process cannot be stopped.";
        return StopStatus::ProtectedTarget;
    }
    if (!process.HasStableIdentity()) {
        detail = L"Refused: stable process identity (PID + creation time) is unavailable.";
        return StopStatus::MissingIdentity;
    }
    return StopStatus::Stopped; // Sentinel meaning validation passed.
}

StopPlan BuildStopPlan(const std::vector<StopTarget>& requested, Pid selfPid) {
    StopPlan plan;
    for (const auto& target : requested) {
        std::wstring detail;
        StopStatus validation = ValidateTargetForStop(target.process, selfPid, detail);
        if (validation != StopStatus::Stopped) {
            plan.refusals.push_back({ target, validation, detail });
            continue;
        }

        bool merged = false;
        for (auto& existing : plan.targets) {
            if (existing.process.pid == target.process.pid) {
                if (SameProcessIdentity(existing.process, target.process)) {
                    MergeTarget(existing, target);
                    merged = true;
                } else {
                    // Same PID with a different creation time inside one selection is
                    // internally inconsistent/stale; fail closed instead of guessing.
                    plan.refusals.push_back({
                        target,
                        StopStatus::IdentityMismatch,
                        L"Refused: selection contains conflicting identities for the same PID."
                    });
                    merged = true;
                }
                break;
            }
        }
        if (!merged) {
            StopTarget normalized = target;
            normalized.otherListenerPids.erase(
                std::remove(normalized.otherListenerPids.begin(),
                            normalized.otherListenerPids.end(),
                            normalized.process.pid),
                normalized.otherListenerPids.end());
            plan.targets.push_back(std::move(normalized));
        }
    }
    return plan;
}

std::wstring FormatStopTargetImpact(const StopTarget& target) {
    std::wstringstream ss;
    const std::wstring name = !target.process.name.empty() ? target.process.name : L"Unknown process";
    ss << L"  - " << name << L" (PID " << target.process.pid;
    if (!target.process.creationTime) {
        ss << L", identity unavailable";
    }
    ss << L")";
    if (!target.projectName.empty()) {
        ss << L" — " << target.projectName;
    }
    ss << L"\n";
    if (!target.process.imagePath.empty()) {
        ss << L"    Executable: " << target.process.imagePath << L"\n";
    }
    if (!target.projectFolder.empty()) {
        ss << L"    Project: " << target.projectFolder << L"\n";
    }
    if (!target.listeners.empty()) {
        ss << L"    Listener(s):";
        for (const auto& endpoint : target.listeners) {
            ss << L" " << endpoint.protocol << L"/"
               << (endpoint.address.empty() ? L"*" : endpoint.address)
               << (endpoint.scopeId ? L"%" + std::to_wstring(endpoint.scopeId) : L"")
               << L":" << endpoint.port;
        }
        ss << L"\n";
    }
    if (!target.otherListenerPids.empty()) {
        ss << L"    Other listener owner(s) on this port (not included, not stopped):";
        for (Pid pid : target.otherListenerPids) {
            ss << L" PID " << pid;
        }
        ss << L"\n";
    }
    return ss.str();
}

std::wstring FormatStopPlanImpact(const StopPlan& plan, StopMode mode) {
    std::wstringstream ss;
    if (mode == StopMode::Graceful) {
        ss << L"Request a graceful stop for the following process(es):\n\n";
    } else {
        ss << L"FORCE STOP the following process(es). Unsaved work may be lost:\n\n";
    }
    size_t count = 0;
    for (const auto& target : plan.targets) {
        ss << FormatStopTargetImpact(target);
        ++count;
    }
    if (plan.targets.empty()) {
        ss << L"  (no valid targets)\n";
    }
    if (!plan.refusals.empty()) {
        ss << L"\nRefused targets (no action will be taken):\n";
        for (const auto& refusal : plan.refusals) {
            ss << L"  - " << refusal.target.process.name
               << L" (PID " << refusal.target.process.pid << L"): "
               << refusal.detail << L"\n";
        }
    }
    ss << L"\nRelated parent/child processes are not stopped automatically.\n";
    ss << L"Targets are revalidated immediately before any action.\n";
    if (count == 0) {
        ss << L"There are no valid stop targets.\n";
    }
    return ss.str();
}

} // namespace PortPeekCore
