#pragma once

// Pure stop-target validation, protection and de-duplication policy.
// No Win32 calls and no action entry points live here.

#include "core/process_model.h"
#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class StopStatus {
    Stopped,
    AlreadyExited,
    PortReleased,
    PortStillOccupied,
    OwnershipChanged,
    AccessDenied,
    IdentityMismatch,
    GracefulShutdownUnsupported,
    TimedOut,
    PartiallyCompleted,
    Cancelled,
    Failed,
    ProtectedTarget,
    MissingIdentity
};

const wchar_t* StopStatusText(StopStatus status);
bool IsStopSuccess(StopStatus status);

enum class StopMode {
    Graceful,
    Forced
};

enum class ProtectionKind {
    None,
    SystemCritical,
    PortPeekSelf,
    ProtectedSystemName,
    OutOfScope
};

struct StopTarget {
    ProcessIdentity process;
    std::vector<ListenerEndpoint> listeners;
    std::uint64_t snapshotGeneration = 0;
    std::wstring projectName;
    std::wstring projectFolder;
    std::vector<Pid> otherListenerPids;
};

struct StopRefusal {
    StopTarget target;
    StopStatus status = StopStatus::Failed;
    std::wstring detail;
};

struct StopPlan {
    std::vector<StopTarget> targets;
    std::vector<StopRefusal> refusals;
};

ProtectionKind ClassifyProcessProtection(const ProcessIdentity& process, Pid selfPid);
StopStatus ValidateTargetForStop(const ProcessIdentity& process, Pid selfPid, std::wstring& detail);

// De-duplicates identical (PID + creation time) targets, merges their listener
// endpoints, refuses invalid/protected targets and never expands to parent,
// child or unrelated processes. Generation changes alone do not refuse a target:
// the executor always performs fresh identity validation.
StopPlan BuildStopPlan(const std::vector<StopTarget>& requested, Pid selfPid);

// Human-readable impact preview helpers (pure string formatting for UI/tests).
std::wstring FormatStopTargetImpact(const StopTarget& target);
std::wstring FormatStopPlanImpact(const StopPlan& plan, StopMode mode);

} // namespace PortPeekCore
