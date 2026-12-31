#pragma once

// Safe stop executor. Uses only the abstract IProcessPlatform seam so the
// complete operation matrix can be exercised deterministically with fakes.

#include "core/process_model.h"
#include "core/process_platform.h"
#include "core/stop_policy.h"
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

struct StopTargetResult {
    ProcessIdentity process;
    std::vector<std::uint16_t> ports;
    StopMode mode = StopMode::Graceful;
    StopStatus status = StopStatus::Failed;
    bool forced = false;
    bool portReleased = false;
    std::wstring detail;
};

enum class StopBatchOutcome {
    Completed,
    PartiallyCompleted,
    Cancelled,
    Failed,
    NoTargets
};

struct StopBatchResult {
    StopBatchOutcome outcome = StopBatchOutcome::NoTargets;
    std::vector<StopTargetResult> results;

    bool AllSucceeded() const {
        if (outcome != StopBatchOutcome::Completed || results.empty()) return false;
        for (const auto& result : results) {
            if (!IsStopSuccess(result.status)) return false;
        }
        return true;
    }
};

const wchar_t* StopBatchOutcomeText(StopBatchOutcome outcome);
std::wstring FormatStopBatchResult(const StopBatchResult& result);

StopBatchResult ExecuteStopBatch(
    IProcessPlatform& platform,
    const std::vector<StopTarget>& requested,
    StopMode mode,
    Pid selfPid,
    const std::atomic<bool>* cancel = nullptr,
    std::uint32_t gracefulTimeoutMs = 1500,
    std::uint32_t forcedTimeoutMs = 1500);

} // namespace PortPeekCore
