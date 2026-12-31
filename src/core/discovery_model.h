#pragma once

// Phase 3 immutable discovery snapshot and projection-neutral service model.
// Domain code only: no Win32 or UI headers.

#include "core/endpoint_model.h"
#include "core/process_model.h"
#include "core/project_metadata.h"
#include "core/runtime_detection.h"
#include "core/service_classifier.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class OwnershipStatus {
    Verified,
    Inaccessible,
    ProcessExited,
    Unavailable
};

// Evidence-based identity confidence (strictly separate from action authority).
enum class IdentityConfidence {
    Verified,            // Full limited-info process query succeeded with creation time
    ServiceAssociated,   // Associated with one or more running Windows services via SCM
    ApplicationMetadata, // Enriched via PE version resource or packaged app identity
    ObservedFilename,    // Filename observed via Toolhelp snapshot only (display only!)
    InferredFamily,      // Supported by parent-child or weak pattern inference
    RestrictedAccess,    // Access denied to direct inspection; limited/no info
    ProcessExited,       // Process exited during observation
    OwnerUnavailable,    // Endpoint owner PID missing or unavailable
    Unidentified         // No identifying evidence available
};

inline const wchar_t* IdentityConfidenceLabel(IdentityConfidence c) {
    switch (c) {
    case IdentityConfidence::Verified:            return L"Verified process identity";
    case IdentityConfidence::ServiceAssociated:   return L"Associated Windows service(s)";
    case IdentityConfidence::ApplicationMetadata: return L"Application metadata";
    case IdentityConfidence::ObservedFilename:    return L"Observed filename (snapshot only)";
    case IdentityConfidence::InferredFamily:      return L"Inferred application family";
    case IdentityConfidence::RestrictedAccess:    return L"Restricted process information";
    case IdentityConfidence::ProcessExited:       return L"Process exited";
    case IdentityConfidence::OwnerUnavailable:    return L"Endpoint ownership unavailable";
    default:                                      return L"Unidentified endpoint";
    }
}

struct WindowsServiceInfo {
    std::wstring serviceName;   // Internal SCM name (e.g. "SSDPSRV")
    std::wstring displayName;   // Friendly name (e.g. "SSDP Discovery")
    std::wstring description;   // Populated on demand for details panel
    std::wstring state;         // e.g. "Running"
    std::wstring serviceType;   // e.g. "Shared process" / "Own process"
};

struct ExecutableMetadata {
    bool available = false;
    std::wstring fileDescription;
    std::wstring productName;
    std::wstring companyName;
    std::wstring fileVersion;
    std::wstring productVersion;
    std::wstring originalFilename;
};

struct PackagedAppInfo {
    bool available = false;
    std::wstring packageFullName;
    std::wstring aumid;
    std::wstring displayName;
};

inline const wchar_t* OwnershipStatusLabel(OwnershipStatus status) {
    switch (status) {
    case OwnershipStatus::Verified: return L"Verified owner";
    case OwnershipStatus::Inaccessible: return L"Owner inaccessible";
    case OwnershipStatus::ProcessExited: return L"Owner exited during observation";
    default: return L"Ownership unavailable";
    }
}

enum class ProtocolVerification {
    Unverified,
    HttpConfirmed,
    HttpsConfirmed,
    TlsHandshakeObserved,
    CertificateVerificationFailed,
    ProtocolUnknown,
    ConnectionRefused,
    Timeout,
    ServiceUnavailable,
    ProbeSkipped,
    Stale
};

inline const wchar_t* ProtocolVerificationLabel(ProtocolVerification status) {
    switch (status) {
    case ProtocolVerification::HttpConfirmed: return L"HTTP confirmed";
    case ProtocolVerification::HttpsConfirmed: return L"HTTPS confirmed";
    case ProtocolVerification::TlsHandshakeObserved: return L"TLS handshake observed";
    case ProtocolVerification::CertificateVerificationFailed: return L"Certificate verification failed";
    case ProtocolVerification::ProtocolUnknown: return L"Protocol unknown";
    case ProtocolVerification::ConnectionRefused: return L"Connection refused";
    case ProtocolVerification::Timeout: return L"Timeout";
    case ProtocolVerification::ServiceUnavailable: return L"Service unavailable";
    case ProtocolVerification::ProbeSkipped: return L"Probe skipped";
    case ProtocolVerification::Stale: return L"Stale observation";
    default: return L"Unverified";
    }
}

enum class DocumentationKind {
    None,
    InteractiveUi,
    OpenApiJson
};

struct ProtocolObservation {
    ProtocolVerification status = ProtocolVerification::Unverified;
    std::wstring httpProtocol;       // "http" or "https" once verified; display-only hint otherwise
    int statusCode = 0;
    std::wstring serverHeader;
    std::wstring pageTitle;
    bool hasLatency = false;
    double connectMs = -1.0;         // local TCP connect time where measured
    double responseMs = -1.0;        // HTTP response time where measured
    uint64_t measuredAtUnixMs = 0;
    std::wstring failureReason;
    bool temporarilyUnavailable = false;
    bool stale = false;              // true when carried over and older than freshness bound
    bool fromCache = false;          // served from bounded in-memory probe cache
    bool tlsHandshakeObserved = false;
    bool certificateVerificationFailed = false;
};

struct ProtocolMeasurement {
    uint64_t measuredAtUnixMs = 0;
    ProtocolVerification status = ProtocolVerification::Unverified;
    double connectMs = -1.0;
    double responseMs = -1.0;
};

struct DocumentationObservation {
    DocumentationKind kind = DocumentationKind::None;
    std::wstring url;                // only set when sufficiently verified and fresh
    std::wstring path;
    int statusCode = 0;
    std::wstring detail;
    bool stale = false;
    uint64_t verifiedAtUnixMs = 0;
};

enum class LanEligibility {
    LoopbackOnly,
    PotentialLanBinding,
    WildcardBinding,
    Ipv6OnlyPotential,
    Uncertain,
    NotWebService
};

inline const wchar_t* LanEligibilityLabel(LanEligibility value) {
    switch (value) {
    case LanEligibility::LoopbackOnly: return L"Loopback-only (not LAN reachable)";
    case LanEligibility::PotentialLanBinding: return L"Bound to a local interface (LAN may work)";
    case LanEligibility::WildcardBinding: return L"Bound to all interfaces (LAN may work)";
    case LanEligibility::Ipv6OnlyPotential: return L"IPv6 binding (LAN suitability uncertain)";
    case LanEligibility::NotWebService: return L"Not a web service";
    default: return L"Binding unavailable or uncertain";
    }
}

struct LanObservation {
    LanEligibility eligibility = LanEligibility::Uncertain;
    bool lanUrlPotentiallySuitable = false;
    std::wstring candidateLanUrl;    // candidate only; reachability is never claimed
    std::wstring detail;
};

struct ResourceSample {
    bool memoryAvailable = false;
    uint64_t workingSetBytes = 0;
    uint64_t privateBytes = 0;
    bool uptimeAvailable = false;
    uint64_t uptimeSeconds = 0;
    bool cpuAvailable = false;
    double cpuPercent = 0.0;         // only set when a valid elapsed interval exists
    uint64_t sampledAtUnixMs = 0;
};

struct ProcessObservationInfo {
    ProcessIdentity identity;
    std::wstring snapshotExeName;   // Display-only filename from Toolhelp snapshot (never action authority!)
    bool hasSnapshotOnlyName = false;
    Pid parentPid = 0;
    std::wstring parentName;        // Observed parent filename (supporting evidence only)
    bool parentAvailable = false;
    uint32_t threadCount = 0;
    bool threadCountAvailable = false;
    uint64_t processAgeSeconds = 0;
    bool ageAvailable = false;
    bool accessDenied = false;
    bool processExited = false;
    bool possibleOrphanHint = false; // inference only; never proof of a port conflict
    bool workingDirectoryAvailable = false;
    std::wstring workingDirectory;
    IdentityConfidence identityConfidence = IdentityConfidence::Unidentified;
    std::wstring accessStatusReason;
    std::vector<WindowsServiceInfo> windowsServices;
    ExecutableMetadata exeMetadata;
    PackagedAppInfo packagedApp;
    RuntimeHints runtime;
    ProjectResolution project;
    ResourceSample resources;
};

// Structured, projection-neutral search fields. The legacy flyout filters on
// Combined(); future views can query the fields independently.
struct ServiceSearchFields {
    std::wstring project;
    std::wstring alias;
    std::wstring friendlyName;
    std::wstring serviceNames;
    std::wstring publisher;
    std::wstring port;
    std::wstring pid;
    std::wstring process;
    std::wstring runtime;
    std::wstring framework;
    std::wstring protocol;
    std::wstring category;
    std::wstring address;
    std::wstring pageTitle;
    std::wstring transport;
    std::wstring Combined() const;
};

struct ObservedService {
    EndpointIdentity endpoint;
    ProcessIdentity owner;
    OwnershipStatus ownership = OwnershipStatus::Unavailable;
    ProcessObservationInfo process;
    ClassificationResult classification;
    ProtocolObservation protocol;
    std::vector<ProtocolMeasurement> measurements;
    DocumentationObservation documentation;
    std::vector<DocumentationObservation> documentationOptions; // verified options, interactive + machine-readable
    LanObservation lan;
    ServiceSearchFields searchFields;
    std::wstring displayName;
    uint64_t observedAtUnixMs = 0;

    std::wstring ServiceKey() const;
    bool IsWebActionEligible() const;
};

struct DisplayGroup {
    std::wstring key;
    TransportProtocol transport = TransportProtocol::Tcp;
    std::uint16_t port = 0;
    ProcessIdentity owner;
    std::vector<std::wstring> serviceKeys;
    std::wstring displayName;
    ServiceCategory primaryCategory = ServiceCategory::UnknownService;
    bool webActionEligible = false;
};

struct TableCoverage {
    bool attempted = false;
    bool succeeded = false;
    uint32_t errorCode = 0;
    size_t rawRowCount = 0;
    std::wstring detail;
};

struct DiscoveryDiagnostics {
    TableCoverage tcpIpv4;
    TableCoverage tcpIpv6;
    TableCoverage udpIpv4;
    TableCoverage udpIpv6;
    size_t processCacheHits = 0;
    size_t processInaccessible = 0;
    size_t processesExitedDuringObservation = 0;
    size_t projectMetadataDiagnostics = 0;
    size_t aliasDiagnostics = 0;
    // Aggregate Batch 3.5 identification statistics (privacy-safe counts only)
    size_t rawEndpointCount = 0;
    size_t uniqueProcessCount = 0;
    size_t verifiedOwnerCount = 0;
    size_t snapshotOnlyCount = 0;
    size_t serviceAssociatedCount = 0;
    size_t restrictedOwnerCount = 0;
    size_t unidentifiedCount = 0;
    size_t groupedRowCount = 0;
    uint64_t enumerationDurationMs = 0;
    uint64_t snapshotBuildDurationMs = 0;
    size_t probeRequests = 0;
    size_t probeCacheHits = 0;
    bool partial = false;
    std::vector<std::wstring> warnings;

    bool AnyTableFailed() const {
        return (tcpIpv4.attempted && !tcpIpv4.succeeded) ||
               (tcpIpv6.attempted && !tcpIpv6.succeeded) ||
               (udpIpv4.attempted && !udpIpv4.succeeded) ||
               (udpIpv6.attempted && !udpIpv6.succeeded);
    }
};

struct DiscoverySnapshot {
    uint64_t generation = 0;
    uint64_t observedAtUnixMs = 0;
    std::vector<ObservedService> services;   // raw observations, deterministic order
    std::vector<DisplayGroup> displayGroups; // user-facing grouping, deterministic order
    DiscoveryDiagnostics diagnostics;
    uint64_t durationMs = 0;

    // Convenience lookup. Services remain the authoritative raw list.
    const ObservedService* FindService(const std::wstring& serviceKey) const;
    bool IsStale(uint64_t nowUnixMs, uint64_t maxAgeMs) const {
        return observedAtUnixMs > 0 && nowUnixMs > observedAtUnixMs && nowUnixMs - observedAtUnixMs > maxAgeMs;
    }
};

enum class SelectionStatus {
    NoSelection,
    Preserved,
    Vanished,
    ReplacedByDifferentProcess
};

struct SelectionResolution {
    SelectionStatus status = SelectionStatus::NoSelection;
    std::wstring serviceKey;
    std::wstring explanation;
};

std::wstring MakeServiceKey(const EndpointIdentity& endpoint, const ProcessIdentity& owner);
std::wstring LocalWebUrl(const EndpointIdentity& endpoint, const std::wstring& scheme);
SelectionResolution ResolveSelection(const std::wstring& previousServiceKey,
                                     const DiscoverySnapshot& snapshot);

// Thread-safe latest-snapshot publication. Rejects stale/out-of-order
// generations so an old worker can never overwrite newer observations.
class SnapshotPublisher {
public:
    bool Publish(std::shared_ptr<const DiscoverySnapshot> snapshot);
    std::shared_ptr<const DiscoverySnapshot> Latest() const;
    uint64_t LatestGeneration() const;
    void Clear();

private:
    mutable std::mutex m_mutex;
    std::shared_ptr<const DiscoverySnapshot> m_latest;
    uint64_t m_generation = 0;
};

uint64_t WindowsTicksToUnixMs(uint64_t fileTimeTicks);

// Demand-driven resource sampling seam. Implementations must not fabricate
// zero values when access is denied or an interval is invalid.
class IResourceSampler {
public:
    virtual ~IResourceSampler() = default;
    virtual bool Sample(const ProcessIdentity& identity, ResourceSample& out) = 0;
};

inline constexpr uint64_t kEnrichmentFreshMs = 60000;

} // namespace PortPeekCore
