#pragma once

// Bounded local HTTP/HTTPS verification seam. Implementations must only
// connect to the supplied local endpoint, never follow redirects to another
// host, never send cookies/credentials, and respect cancellation/timeouts.

#include "core/discovery_model.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace PortPeekCore {

struct HttpProbeRequest {
    EndpointIdentity endpoint;
    EndpointIdentity observedBinding;
    ProcessIdentity owner;
    std::wstring scheme = L"http";   // http or https
    std::wstring path = L"/";
    uint32_t connectTimeoutMs = 350;
    uint32_t responseTimeoutMs = 900;
    size_t maxResponseBytes = 32768;
};

struct HttpProbeResponse {
    bool attemptMade = false;
    ProtocolVerification status = ProtocolVerification::ProbeSkipped;
    std::wstring scheme;
    int statusCode = 0;
    bool tlsHandshakeObserved = false;
    bool certificateVerificationFailed = false;
    bool hasConnectLatency = false;
    double connectMs = -1.0;
    bool hasResponseLatency = false;
    double responseMs = -1.0;
    uint64_t completedAtUnixMs = 0;
    bool fromCache = false;     // set when served from the bounded probe cache
    std::wstring rawResponse;   // bounded headers + body, never credentials
    std::wstring body;          // bounded response body
    std::wstring failureReason;
};

class IHttpProbe {
public:
    virtual ~IHttpProbe() = default;
    virtual HttpProbeResponse ProbeLocal(const HttpProbeRequest& request,
                                         const std::atomic<bool>& cancel) = 0;
};

} // namespace PortPeekCore
