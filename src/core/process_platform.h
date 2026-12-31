#pragma once

// Narrow platform seam for process inspection, verified process handles and
// listener checks. The Win32 implementation lives in src/platform; tests use a
// deterministic fake implementation. No UI code is required.

#include "core/process_model.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class OpenError {
    None,
    NotFound,
    AccessDenied,
    IdentityMismatch,
    Failed
};

enum class GracefulRequestResult {
    Requested,
    Unsupported,
    AccessDenied,
    Failed
};

enum class TerminateResult {
    Succeeded,
    AccessDenied,
    Failed
};

struct ProcessObservation {
    bool exists = false;
    bool accessDenied = false;
    ProcessIdentity identity;
    Pid parentPid = 0;
};

struct ObservedListener {
    ListenerEndpoint endpoint;
    ProcessIdentity owner;
};

struct ListenerProbeResult {
    bool available = true;
    std::vector<ObservedListener> listeners;
};

class IProcessHandle {
public:
    virtual ~IProcessHandle() = default;

    virtual const ProcessIdentity& Identity() const = 0;
    virtual bool HasExited() = 0;
    virtual bool WaitForExit(std::uint32_t timeoutMs, const std::atomic<bool>& cancel) = 0;
    virtual GracefulRequestResult RequestGracefulClose() = 0;
    virtual TerminateResult ForceTerminate() = 0;
};

class IProcessPlatform {
public:
    virtual ~IProcessPlatform() = default;

    virtual Pid SelfPid() const = 0;
    virtual ProcessObservation Inspect(Pid pid) = 0;
    virtual ListenerProbeResult InspectListeners(std::uint16_t port) = 0;
    virtual std::unique_ptr<IProcessHandle> OpenVerified(
        Pid pid,
        CreationTime expectedCreationTime,
        OpenError& error) = 0;
};

} // namespace PortPeekCore
