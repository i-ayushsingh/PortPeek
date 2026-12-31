#pragma once

// Pure discovery snapshot builder. Platform code supplies raw endpoint/process
// observations and an optional bounded HTTP probe implementation; this engine
// normalizes, classifies, resolves aliases, probes only when explicitly
// requested, and builds immutable deterministic snapshots.

#include "core/alias_store.h"
#include "core/discovery_model.h"
#include "core/http_probe.h"
#include "core/probe_cache.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace PortPeekCore {

struct RawEndpointObservation {
    EndpointIdentity endpoint;
    ProcessIdentity owner;
    bool ownerAccessDenied = false;
    bool ownerExited = false;
    uint64_t observedAtUnixMs = 0;
};

struct RawDiscoveryBatch {
    std::vector<RawEndpointObservation> endpoints;
    std::vector<ProcessObservationInfo> processes;
    DiscoveryDiagnostics diagnostics;
    std::wstring lanIpv4; // best non-loopback physical IPv4 candidate, empty if unavailable

    const ProcessObservationInfo* FindProcess(const ProcessIdentity& identity) const;
};

class IDiscoverySource {
public:
    virtual ~IDiscoverySource() = default;
    // Lightweight raw collection: endpoint tables + process identity/project
    // metadata. Must not perform application-level HTTP requests.
    virtual bool CollectRaw(const std::atomic<bool>& cancel, RawDiscoveryBatch& out) = 0;
};

class IAliasSource {
public:
    virtual ~IAliasSource() = default;
    virtual void BeginObservation() {}
    virtual bool Resolve(std::uint16_t port,
                         const std::wstring& projectFolder,
                         AliasEntry& outEntry) = 0;
    virtual std::vector<AliasDiagnostic> Diagnostics() const = 0;
};

class StaticAliasSource : public IAliasSource {
public:
    explicit StaticAliasSource(const AliasCatalog& catalog,
                               std::vector<AliasDiagnostic> diagnostics = {})
        : m_catalog(catalog), m_diagnostics(std::move(diagnostics)) {}
    bool Resolve(std::uint16_t port,
                 const std::wstring& projectFolder,
                 AliasEntry& outEntry) override {
        return m_catalog.Resolve(port, projectFolder, outEntry);
    }
    std::vector<AliasDiagnostic> Diagnostics() const override { return m_diagnostics; }

private:
    AliasCatalog m_catalog;
    std::vector<AliasDiagnostic> m_diagnostics;
};

enum class RefreshReason {
    Background,
    UserRequested,
    Initial
};

struct DiscoveryRequest {
    uint64_t requestGeneration = 0;
    RefreshReason reason = RefreshReason::Background;
    std::wstring selectedServiceKey;   // selection-aware probe priority
    size_t maxProbeTargets = 4;        // hard-capped by engine
    bool forceFreshProbe = false;      // explicit user verification bypasses cache
    uint32_t maxProbeDurationMs = 5000; // hard budget for one build's probe phase
    bool sampleVisibleResources = false; // flyout-visible demand-driven sampling
    std::vector<std::wstring> resourceSampleKeys; // explicit selected detail keys
    const DiscoverySnapshot* previousSnapshot = nullptr; // carry-over merge source
};

struct DiscoveryBuildResult {
    uint64_t generation = 0;
    std::shared_ptr<const DiscoverySnapshot> snapshot;
    bool cancelled = false;
    bool failed = false;
    std::wstring failureReason;
};

class DiscoveryEngine {
public:
    DiscoveryEngine(IDiscoverySource& source,
                    IAliasSource& aliases,
                    IHttpProbe* httpProbe = nullptr,
                    IResourceSampler* resourceSampler = nullptr);

    DiscoveryBuildResult BuildSnapshot(const DiscoveryRequest& request,
                                       const std::atomic<bool>& cancel);

    // Bounded probe eligibility helper exposed for tests/policy inspection.
    static std::vector<std::wstring> SelectProbeTargets(const DiscoverySnapshot& snapshot,
                                                        const DiscoveryRequest& request);

    // True only for local/private/loopback/wildcard bindings that are safe to
    // contact from the local probe adapter. Remote public addresses fail closed.
    static bool IsProbeableLocalEndpoint(const EndpointIdentity& endpoint);

    ProbeCache& Cache() { return m_probeCache; }
    const ProbeCache& Cache() const { return m_probeCache; }

private:
    IDiscoverySource& m_source;
    IAliasSource& m_aliases;
    IHttpProbe* m_httpProbe = nullptr;
    IResourceSampler* m_resourceSampler = nullptr;
    ProbeCache m_probeCache;
};

} // namespace PortPeekCore
