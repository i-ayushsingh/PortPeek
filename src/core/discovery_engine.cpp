#include "core/discovery_engine.h"
#include "core/api_docs.h"
#include "core/background_grouping.h"

#include <algorithm>
#include <cwctype>
#include <map>
#include <set>
#include <sstream>

namespace PortPeekCore {

namespace {

using Clock = std::chrono::system_clock;

uint64_t NowUnixMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
}

uint64_t NowSteadyMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool ParseIpv4(const std::wstring& address, unsigned& a, unsigned& b, unsigned& c, unsigned& d) {
    unsigned parts[4] = { 0, 0, 0, 0 };
    int partIndex = 0;
    unsigned value = 0;
    bool sawDigit = false;
    for (wchar_t ch : address) {
        if (ch == L'.') {
            if (!sawDigit || partIndex >= 3) return false;
            parts[partIndex++] = value;
            value = 0;
            sawDigit = false;
        } else if (ch >= L'0' && ch <= L'9') {
            value = value * 10 + static_cast<unsigned>(ch - L'0');
            if (value > 255) return false;
            sawDigit = true;
        } else {
            return false;
        }
    }
    if (!sawDigit || partIndex != 3) return false;
    parts[3] = value;
    a = parts[0]; b = parts[1]; c = parts[2]; d = parts[3];
    return true;
}

bool IsPrivateOrLocalIpv4(unsigned a, unsigned b) {
    if (a == 127) return true;                    // loopback
    if (a == 10) return true;                     // RFC1918
    if (a == 172 && b >= 16 && b <= 31) return true;
    if (a == 192 && b == 168) return true;
    if (a == 169 && b == 254) return true;        // link-local
    if (a == 100 && b >= 64 && b <= 127) return true; // CGNAT
    return false;
}

std::wstring ResolveDisplayName(const ProcessObservationInfo& process,
                                const ClassificationResult& classification,
                                const AliasEntry* explicitAlias,
                                const EndpointIdentity& endpoint) {
    // Explicit precedence:
    // workspace/user alias > project name > runtime > framework >
    // Windows service(s) > packaged app / PE description > executable name >
    // honest restricted/unidentified fallback.
    if (explicitAlias && explicitAlias->source != AliasSourceKind::ExampleDefault &&
        !explicitAlias->alias.empty()) {
        return explicitAlias->alias;
    }
    if (!process.project.projectName.empty()) return process.project.projectName;
    if (!process.runtime.runtime.empty()) return process.runtime.runtime;
    if (!classification.frameworkLabel.empty()) return classification.frameworkLabel;
    if (process.windowsServices.size() == 1 && !process.windowsServices[0].displayName.empty()) {
        return process.windowsServices[0].displayName;
    }
    if (process.windowsServices.size() > 1 && IsSharedServiceHostExe(process.identity.name)) {
        return L"Windows Service Host";
    }
    if (process.packagedApp.available && !process.packagedApp.displayName.empty()) {
        return process.packagedApp.displayName;
    }
    if (process.exeMetadata.available) {
        if (!process.exeMetadata.fileDescription.empty()) return process.exeMetadata.fileDescription;
        if (!process.exeMetadata.productName.empty()) return process.exeMetadata.productName;
    }
    if (!process.identity.name.empty() && !EqualsIgnoreCase(process.identity.name, L"Unknown process")) {
        return process.identity.name;
    }
    if (!process.snapshotExeName.empty()) return process.snapshotExeName;
    if (process.processExited) return L"Exited process";
    if (process.accessDenied) return L"Restricted process";
    if (process.identity.pid == 0) return L"Unidentified endpoint";
    return L"Restricted process (:" + std::to_wstring(endpoint.port) + L")";
}

LanObservation ComputeLan(const EndpointIdentity& endpoint, const ClassificationResult& classification,
                          const std::wstring& lanIpv4, const std::wstring& protocol) {
    LanObservation lan;
    if (endpoint.transport != TransportProtocol::Tcp || !classification.webCapable) {
        lan.eligibility = LanEligibility::NotWebService;
        lan.lanUrlPotentiallySuitable = false;
        lan.detail = L"UDP or non-web service; no LAN web URL is generated.";
        return lan;
    }
    const BindingScope scope = endpoint.Scope();
    if (scope == BindingScope::Loopback) {
        lan.eligibility = LanEligibility::LoopbackOnly;
        lan.lanUrlPotentiallySuitable = false;
        lan.detail = L"Loopback-only binding cannot be represented as LAN accessible.";
        return lan;
    }
    if (scope == BindingScope::Unavailable) {
        lan.eligibility = LanEligibility::Uncertain;
        lan.lanUrlPotentiallySuitable = false;
        lan.detail = L"Local address unavailable; LAN suitability cannot be determined.";
        return lan;
    }
    if (endpoint.addressFamily == AddressFamily::IPv6) {
        lan.eligibility = LanEligibility::Ipv6OnlyPotential;
        lan.lanUrlPotentiallySuitable = false;
        lan.detail = L"IPv6 binding detected; IPv4 LAN URL is not generated and external reachability is unverified.";
        return lan;
    }
    const std::wstring normalized = NormalizeAddress(endpoint.address);
    if (scope == BindingScope::Wildcard) {
        lan.eligibility = LanEligibility::WildcardBinding;
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (ParseIpv4(lanIpv4, a, b, c, d) && a != 0 && a != 127 && a < 224 && !(a == 169 && b == 254)) {
            lan.candidateLanUrl = protocol + L"://" + lanIpv4 + L":" + std::to_wstring(endpoint.port);
            lan.lanUrlPotentiallySuitable = true;
            lan.detail = L"Wildcard binding; candidate URL only. Firewall, routing and network isolation may still block other devices.";
        } else {
            lan.detail = L"Wildcard binding, but no non-loopback IPv4 interface was available.";
        }
        return lan;
    }
    if (normalized.rfind(L"169.254.", 0) == 0) {
        lan.eligibility = LanEligibility::Uncertain;
        lan.detail = L"Link-local binding; LAN suitability is uncertain.";
        return lan;
    }
    lan.eligibility = LanEligibility::PotentialLanBinding;
    lan.candidateLanUrl = protocol + L"://" + normalized + L":" + std::to_wstring(endpoint.port);
    lan.lanUrlPotentiallySuitable = true;
    lan.detail = L"Bound to a specific local interface; candidate URL only. External reachability is unverified.";
    return lan;
}

void ApplyProbeResponse(ObservedService& service, const HttpProbeResponse& response) {
    service.protocol = ProtocolObservation{};
    service.protocol.status = response.status;
    service.protocol.statusCode = response.statusCode;
    service.protocol.hasLatency = response.hasResponseLatency || response.hasConnectLatency;
    service.protocol.connectMs = response.hasConnectLatency ? response.connectMs : -1.0;
    service.protocol.responseMs = response.hasResponseLatency ? response.responseMs : -1.0;
    service.protocol.measuredAtUnixMs = response.completedAtUnixMs;
    service.protocol.failureReason = response.failureReason;
    service.protocol.fromCache = response.fromCache;
    service.protocol.stale = false;
    service.protocol.tlsHandshakeObserved = response.tlsHandshakeObserved;
    service.protocol.certificateVerificationFailed = response.certificateVerificationFailed;
    service.protocol.temporarilyUnavailable =
        response.status == ProtocolVerification::Timeout ||
        response.status == ProtocolVerification::ConnectionRefused ||
        response.status == ProtocolVerification::ServiceUnavailable;

    const bool webConfirmed = response.status == ProtocolVerification::HttpConfirmed ||
                              response.status == ProtocolVerification::HttpsConfirmed;
    if (webConfirmed) {
        service.protocol.httpProtocol = response.scheme == L"https" ? L"https" : L"http";
        service.protocol.serverHeader = ExtractServerHeaderValue(response.rawResponse);
        const std::wstring title = ExtractHtmlTitle(response.body);
        if (!title.empty()) service.protocol.pageTitle = title;
        // Only an observed HTTP(S) response promotes a development utility to
        // web-capable. An open socket alone never does.
        if (!service.classification.webCapable) {
            service.classification.webCapable = true;
            service.classification.devServer = true;
            service.classification.httpProbeEligible = true;
            if (service.classification.primary == ServiceCategory::DevelopmentUtility ||
                service.classification.primary == ServiceCategory::UnknownService ||
                service.classification.primary == ServiceCategory::BackgroundApplication) {
                service.classification.primary = ServiceCategory::WebDevServer;
                if (std::find(service.classification.categories.begin(),
                              service.classification.categories.end(),
                              ServiceCategory::WebDevServer) == service.classification.categories.end()) {
                    service.classification.categories.insert(service.classification.categories.begin(),
                                                             ServiceCategory::WebDevServer);
                }
            }
            bool hasEvidence = false;
            for (const auto& ev : service.classification.evidence) {
                if (ev.label == L"HTTP response verified by explicit user request") hasEvidence = true;
            }
            if (!hasEvidence) {
                service.classification.evidence.push_back(
                    { L"HTTP response verified by explicit user request", DetectionConfidence::Confirmed });
            }
            if (service.classification.confidence == DetectionConfidence::Unknown) {
                service.classification.confidence = DetectionConfidence::Likely;
            }
        }
    } else if (response.status == ProtocolVerification::CertificateVerificationFailed) {
        // Never treat a certificate failure as trusted HTTPS.
        service.protocol.httpProtocol.clear();
    }
}

EndpointIdentity ProbeEndpoint(const EndpointIdentity& endpoint) {
    EndpointIdentity probe = endpoint;
    if (probe.IsWildcard()) {
        if (probe.addressFamily == AddressFamily::IPv6) probe.address = L"::1";
        else probe.address = L"127.0.0.1";
        probe.scopeId = 0;
    }
    // Never send the probe to a remote host; wildcard/normalized local
    // addresses only.
    return probe;
}

bool IsProbeEligibleService(const ObservedService& service) {
    if (service.endpoint.transport != TransportProtocol::Tcp) return false;
    if (service.ownership != OwnershipStatus::Verified) return false;
    if (service.endpoint.port == 0 || service.endpoint.scopeId != 0) return false;
    if (!service.classification.httpProbeEligible && !service.classification.webCapable) return false;
    return DiscoveryEngine::IsProbeableLocalEndpoint(service.endpoint);
}

} // namespace

const ProcessObservationInfo* RawDiscoveryBatch::FindProcess(const ProcessIdentity& identity) const {
    for (const auto& process : processes) {
        if (SameProcessIdentity(process.identity, identity)) return &process;
    }
    // Fall back to stable PID+creation-time match when optional path/name
    // fields differ between endpoint and process observations.
    for (const auto& process : processes) {
        if (process.identity.pid == identity.pid &&
            process.identity.creationTime == identity.creationTime &&
            process.identity.creationTime != 0) {
            return &process;
        }
    }
    return nullptr;
}

DiscoveryEngine::DiscoveryEngine(IDiscoverySource& source,
                                 IAliasSource& aliases,
                                 IHttpProbe* httpProbe,
                                 IResourceSampler* resourceSampler)
    : m_source(source), m_aliases(aliases), m_httpProbe(httpProbe), m_resourceSampler(resourceSampler) {}

bool DiscoveryEngine::IsProbeableLocalEndpoint(const EndpointIdentity& endpoint) {
    if (endpoint.transport != TransportProtocol::Tcp || endpoint.port == 0) return false;
    const std::wstring address = NormalizeAddress(endpoint.address);
    if (address.empty()) return false;
    if (IsWildcardAddress(address) || IsLoopbackAddress(address)) return true;

    if (endpoint.addressFamily == AddressFamily::IPv4) {
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (!ParseIpv4(address, a, b, c, d)) return false;
        return IsPrivateOrLocalIpv4(a, b);
    }

    // IPv4-mapped IPv6.
    if (address.rfind(L"::ffff:", 0) == 0) {
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (ParseIpv4(address.substr(7), a, b, c, d)) return IsPrivateOrLocalIpv4(a, b);
        return false;
    }
    // Unique local (fc00::/7) and link-local (fe80::/10) IPv6 only.
    if (address.rfind(L"fc", 0) == 0 || address.rfind(L"fd", 0) == 0) return true;
    if (address.rfind(L"fe8", 0) == 0 || address.rfind(L"fe9", 0) == 0 ||
        address.rfind(L"fea", 0) == 0 || address.rfind(L"feb", 0) == 0) {
        return true;
    }
    return false;
}

std::vector<std::wstring> DiscoveryEngine::SelectProbeTargets(
    const DiscoverySnapshot& snapshot, const DiscoveryRequest& request) {
    std::vector<std::wstring> targets;
    if (request.reason != RefreshReason::UserRequested) return targets;
    const size_t cap = std::min<size_t>(request.maxProbeTargets, 4);
    if (cap == 0) return targets;

    if (!request.selectedServiceKey.empty()) {
        const ObservedService* selected = snapshot.FindService(request.selectedServiceKey);
        if (selected && IsProbeEligibleService(*selected)) targets.push_back(selected->ServiceKey());
        return targets;
    }
    for (const auto& service : snapshot.services) {
        if (targets.size() >= cap) break;
        if (!IsProbeEligibleService(service)) continue;
        const std::wstring key = service.ServiceKey();
        if (std::find(targets.begin(), targets.end(), key) == targets.end()) targets.push_back(key);
    }
    return targets;
}

DiscoveryBuildResult DiscoveryEngine::BuildSnapshot(const DiscoveryRequest& request,
                                                    const std::atomic<bool>& cancel) {
    DiscoveryBuildResult result;
    const uint64_t startedSteady = NowSteadyMs();
    const uint64_t startedUnix = NowUnixMs();
    RawDiscoveryBatch batch;
    const bool collected = m_source.CollectRaw(cancel, batch);
    const uint64_t collectedSteady = NowSteadyMs();
    if (cancel.load()) {
        result.cancelled = true;
        return result;
    }
    if (!collected || (batch.diagnostics.AnyTableFailed() && !batch.diagnostics.tcpIpv4.succeeded &&
                       !batch.diagnostics.tcpIpv6.succeeded && !batch.diagnostics.udpIpv4.succeeded &&
                       !batch.diagnostics.udpIpv6.succeeded)) {
        result.failed = true;
        result.failureReason = L"Discovery source failed to collect endpoint observations.";
        return result;
    }

    auto snapshot = std::make_shared<DiscoverySnapshot>();
    snapshot->generation = request.requestGeneration;
    snapshot->observedAtUnixMs = startedUnix;
    snapshot->diagnostics = batch.diagnostics;
    snapshot->diagnostics.enumerationDurationMs = collectedSteady - startedSteady;
    m_aliases.BeginObservation();

    std::vector<RawEndpointObservation> endpoints = batch.endpoints;
    std::sort(endpoints.begin(), endpoints.end(), [](const RawEndpointObservation& a, const RawEndpointObservation& b) {
        if (!SameEndpointIdentity(a.endpoint, b.endpoint)) return EndpointLess(a.endpoint, b.endpoint);
        if (a.owner.pid != b.owner.pid) return a.owner.pid < b.owner.pid;
        return a.owner.creationTime < b.owner.creationTime;
    });
    // De-duplicate identical raw endpoint+owner rows emitted by table quirks.
    endpoints.erase(std::unique(endpoints.begin(), endpoints.end(), [](const RawEndpointObservation& a,
                                                                       const RawEndpointObservation& b) {
        return SameEndpointIdentity(a.endpoint, b.endpoint) &&
               a.owner.pid == b.owner.pid &&
               a.owner.creationTime == b.owner.creationTime;
    }), endpoints.end());

    std::map<std::wstring, std::wstring> explicitAliasByServiceKey;
    std::map<std::pair<Pid, CreationTime>, const ProcessObservationInfo*> processByIdentity;
    for (const auto& process : batch.processes) {
        processByIdentity.emplace(std::make_pair(process.identity.pid, process.identity.creationTime), &process);
    }

    for (const auto& raw : endpoints) {
        if (cancel.load()) { result.cancelled = true; return result; }
        ObservedService service;
        service.endpoint = raw.endpoint;
        service.endpoint.address = NormalizeAddress(service.endpoint.address);
        service.owner = raw.owner;
        service.observedAtUnixMs = raw.observedAtUnixMs != 0 ? raw.observedAtUnixMs : startedUnix;

        if (raw.ownerExited) {
            service.ownership = OwnershipStatus::ProcessExited;
            snapshot->diagnostics.processesExitedDuringObservation++;
        } else if (raw.ownerAccessDenied) {
            service.ownership = OwnershipStatus::Inaccessible;
            snapshot->diagnostics.processInaccessible++;
        } else if (raw.owner.HasStableIdentity()) {
            service.ownership = OwnershipStatus::Verified;
        } else if (raw.owner.pid == 0 || raw.owner.pid == 4) {
            service.ownership = OwnershipStatus::Inaccessible;
            snapshot->diagnostics.processInaccessible++;
        } else {
            service.ownership = OwnershipStatus::Unavailable;
            snapshot->diagnostics.processInaccessible++;
        }

        const auto process = processByIdentity.find({raw.owner.pid, raw.owner.creationTime});
        if (process != processByIdentity.end()) {
            service.process = *process->second;
            service.process.identity = raw.owner;
            service.process.accessDenied = raw.ownerAccessDenied;
            service.process.processExited = raw.ownerExited;
        } else {
            service.process.identity = raw.owner;
            service.process.accessDenied = raw.ownerAccessDenied;
            service.process.processExited = raw.ownerExited;
            service.process.parentAvailable = false;
            service.process.ageAvailable = false;
            service.process.workingDirectoryAvailable = false;
            service.process.runtime = RuntimeHints{};
            service.process.project = ProjectResolution{};
            service.process.resources = ResourceSample{};
        }

        if (service.process.project.diagnostics.size() > 0) {
            snapshot->diagnostics.projectMetadataDiagnostics += service.process.project.diagnostics.size();
        }

        AliasEntry alias;
        std::wstring projectFolder;
        if (service.ownership == OwnershipStatus::Verified && service.process.workingDirectoryAvailable) {
            projectFolder = service.process.workingDirectory;
        } else if (service.ownership == OwnershipStatus::Verified && service.process.project.folderVerified) {
            projectFolder = service.process.project.projectFolder;
        }
        const bool aliasFound = m_aliases.Resolve(raw.endpoint.port, projectFolder, alias) && !alias.alias.empty();
        const bool explicitAlias = aliasFound && alias.source != AliasSourceKind::ExampleDefault;

        ClassificationInput input;
        input.process = raw.owner;
        input.transport = raw.endpoint.transport;
        input.port = raw.endpoint.port;
        input.processAccessible = service.ownership == OwnershipStatus::Verified;
        input.runtime = service.process.runtime;
        input.project = service.process.project;
        input.hasAlias = explicitAlias;
        input.alias = explicitAlias ? alias : AliasEntry{};
        service.classification = ClassifyService(input);

        service.displayName = ResolveDisplayName(service.process, service.classification,
                                                 explicitAlias ? &alias : nullptr, raw.endpoint);
        const std::wstring protocolHint = L"http";
        service.lan = ComputeLan(raw.endpoint, service.classification, batch.lanIpv4, protocolHint);

        if (explicitAlias) explicitAliasByServiceKey[service.ServiceKey()] = alias.alias;

        service.process.ageAvailable = false;
        if (raw.owner.creationTime != 0 && startedUnix > 0) {
            const uint64_t createdMs = WindowsTicksToUnixMs(raw.owner.creationTime);
            if (createdMs > 0 && startedUnix >= createdMs) {
                service.process.processAgeSeconds = (startedUnix - createdMs) / 1000;
                service.process.ageAvailable = true;
            }
        }
        snapshot->services.push_back(std::move(service));
    }

    for (const auto& diag : m_aliases.Diagnostics()) {
        ++snapshot->diagnostics.aliasDiagnostics;
        snapshot->diagnostics.warnings.push_back(
            L"Alias config " + diag.originPath + L" line " + std::to_wstring(diag.line) + L": " + diag.message);
    }

    // Carry over previously verified enrichment for unchanged service identity.
    // Older results remain visible but are explicitly marked stale and lose
    // actionable documentation shortcuts.
    if (request.previousSnapshot != nullptr) {
        std::map<std::wstring, const ObservedService*> previousServices;
        for (const auto& service : request.previousSnapshot->services) {
            previousServices.emplace(service.ServiceKey(), &service);
        }
        for (auto& service : snapshot->services) {
            const auto found = previousServices.find(service.ServiceKey());
            if (found == previousServices.end() || service.ownership != OwnershipStatus::Verified) continue;
            const auto* previous = found->second;
            service.measurements = previous->measurements;
            if (previous->protocol.status != ProtocolVerification::Unverified) {
                service.protocol = previous->protocol;
                const uint64_t measured = previous->protocol.measuredAtUnixMs;
                const uint64_t age = (measured > 0 && startedUnix >= measured) ? startedUnix - measured : UINT64_MAX;
                if (previous->protocol.stale || age > kEnrichmentFreshMs) {
                    service.protocol.stale = true;
                }
                service.protocol.fromCache = true;
            }
            if (previous->documentation.kind != DocumentationKind::None) {
                service.documentation = previous->documentation;
                const uint64_t verifiedAt = previous->documentation.verifiedAtUnixMs != 0
                    ? previous->documentation.verifiedAtUnixMs
                    : previous->protocol.measuredAtUnixMs;
                const uint64_t age = (verifiedAt > 0 && startedUnix >= verifiedAt)
                    ? startedUnix - verifiedAt : UINT64_MAX;
                if (previous->documentation.stale || service.protocol.stale || age > kEnrichmentFreshMs) {
                    service.documentation.stale = true;
                    service.documentation.url.clear();
                    if (service.documentation.detail.empty()) {
                        service.documentation.detail = L"Previously verified API documentation is stale; verify again.";
                    }
                }
            }
            if (!previous->documentationOptions.empty()) {
                service.documentationOptions = previous->documentationOptions;
                for (auto& option : service.documentationOptions) {
                    const uint64_t verifiedAt = option.verifiedAtUnixMs;
                    const uint64_t age = (verifiedAt > 0 && startedUnix >= verifiedAt)
                        ? startedUnix - verifiedAt : UINT64_MAX;
                    if (option.stale || service.protocol.stale || age > kEnrichmentFreshMs) {
                        option.stale = true;
                        option.url.clear();
                    }
                }
            }
            if ((service.protocol.status == ProtocolVerification::HttpConfirmed ||
                 service.protocol.status == ProtocolVerification::HttpsConfirmed) &&
                !service.protocol.stale && !service.protocol.httpProtocol.empty()) {
                if (service.classification.httpProbeEligible && !service.classification.webCapable) {
                    service.classification = previous->classification;
                }
                service.lan = ComputeLan(service.endpoint, service.classification,
                                         batch.lanIpv4, service.protocol.httpProtocol);
            }
            if (service.protocol.status != ProtocolVerification::Unverified &&
                (service.protocol.stale || service.protocol.httpProtocol.empty())) {
                service.lan.candidateLanUrl.clear();
                service.lan.lanUrlPotentiallySuitable = false;
            }
            const auto& resources = previous->process.resources;
            if (resources.sampledAtUnixMs && startedUnix >= resources.sampledAtUnixMs &&
                startedUnix - resources.sampledAtUnixMs <= kEnrichmentFreshMs) service.process.resources = resources;
        }
    }

    // Deterministic display grouping: same process identity + transport + port
    // are grouped; distinct owners and protocols are never collapsed.
    std::map<std::wstring, DisplayGroup> groups;
    for (size_t i = 0; i < snapshot->services.size(); ++i) {
        const auto& service = snapshot->services[i];
        std::wstring key = std::wstring(TransportLabel(service.endpoint.transport)) + L"|" +
            std::to_wstring(service.endpoint.port) + L"|pid=" + std::to_wstring(service.owner.pid) +
            L"|ct=" + std::to_wstring(service.owner.creationTime);
        auto it = groups.find(key);
        if (it == groups.end()) {
            DisplayGroup group;
            group.key = key;
            group.transport = service.endpoint.transport;
            group.port = service.endpoint.port;
            group.owner = service.owner;
            group.displayName = service.displayName;
            group.primaryCategory = service.classification.primary;
            group.serviceKeys.push_back(service.ServiceKey());
            groups.emplace(key, std::move(group));
        } else {
            it->second.serviceKeys.push_back(service.ServiceKey());
        }
    }

    // Prune stale cache entries for services that disappeared or were replaced.
    std::set<std::wstring> currentKeys;
    for (const auto& service : snapshot->services) {
        if (service.ownership == OwnershipStatus::Verified) currentKeys.insert(service.ServiceKey());
    }
    m_probeCache.PruneToServices(currentKeys);

    // Selection-aware, bounded, explicit-only probing.
    const std::vector<std::wstring> probeTargets = SelectProbeTargets(*snapshot, request);
    if (!probeTargets.empty() && m_httpProbe != nullptr) {
        const uint64_t probeStartSteady = NowSteadyMs();
        const uint32_t budget = std::min<uint32_t>(request.maxProbeDurationMs, 15000);
        const uint64_t deadlineSteady = probeStartSteady + budget;

        auto probeWithCache = [&](const std::wstring& serviceKey,
                                  const EndpointIdentity& endpoint,
                                  const ObservedService& service,
                                  const std::wstring& scheme,
                                  const std::wstring& path,
                                  HttpProbeResponse& outResponse) -> bool {
            const std::wstring cacheKey = ProbeCache::MakeKey(serviceKey, scheme, path);
            const uint64_t nowMs = NowUnixMs();
            if (!request.forceFreshProbe && m_probeCache.Lookup(cacheKey, nowMs, outResponse)) {
                outResponse.fromCache = true;
                snapshot->diagnostics.probeCacheHits++;
                return true;
            }
            HttpProbeRequest probeReq;
            probeReq.endpoint = endpoint;
            probeReq.observedBinding = service.endpoint;
            probeReq.owner = service.owner;
            probeReq.scheme = scheme;
            probeReq.path = path;
            const auto now = NowSteadyMs();
            if (now >= deadlineSteady) return true;
            const auto remaining = static_cast<uint32_t>(deadlineSteady - now);
            probeReq.connectTimeoutMs = (std::min)(probeReq.connectTimeoutMs, remaining);
            probeReq.responseTimeoutMs = (std::min)(probeReq.responseTimeoutMs, remaining);
            outResponse = m_httpProbe->ProbeLocal(probeReq, cancel);
            if (outResponse.attemptMade) snapshot->diagnostics.probeRequests++;
            if (cancel.load()) return false;
            m_probeCache.Store(cacheKey, outResponse, NowUnixMs());
            return true;
        };

        for (const auto& key : probeTargets) {
            if (cancel.load()) {
                result.cancelled = true;
                return result;
            }
            if (NowSteadyMs() >= deadlineSteady) {
                snapshot->diagnostics.warnings.push_back(
                    L"HTTP verification budget reached; remaining eligible services were not probed.");
                break;
            }
            ObservedService* service = nullptr;
            for (auto& candidate : snapshot->services) {
                if (candidate.ServiceKey() == key) { service = &candidate; break; }
            }
            if (!service) continue;

            const EndpointIdentity probeEndpoint = ProbeEndpoint(service->endpoint);
            HttpProbeResponse response;
            if (!probeWithCache(key, probeEndpoint, *service, L"http", L"/", response)) {
                result.cancelled = true;
                return result;
            }
            if (response.status == ProtocolVerification::ProtocolUnknown ||
                response.status == ProtocolVerification::ServiceUnavailable ||
                response.status == ProtocolVerification::Timeout ||
                (response.status == ProtocolVerification::HttpConfirmed && response.statusCode == 400)) {
                if (NowSteadyMs() < deadlineSteady) {
                    HttpProbeResponse tlsResponse;
                    if (!probeWithCache(key, probeEndpoint, *service, L"https", L"/", tlsResponse)) {
                        result.cancelled = true;
                        return result;
                    }
                    if (tlsResponse.status == ProtocolVerification::HttpsConfirmed ||
                        tlsResponse.status == ProtocolVerification::TlsHandshakeObserved ||
                        tlsResponse.status == ProtocolVerification::CertificateVerificationFailed) {
                        response = std::move(tlsResponse);
                    }
                }
            }
            service->documentation = {};
            service->documentationOptions.clear();
            ApplyProbeResponse(*service, response);
            if (response.attemptMade && !response.fromCache && response.completedAtUnixMs) {
                if (service->measurements.size() == 6) service->measurements.erase(service->measurements.begin());
                service->measurements.push_back({response.completedAtUnixMs, response.status, service->protocol.connectMs,
                                                 service->protocol.responseMs});
            }

            const bool webConfirmed = service->protocol.status == ProtocolVerification::HttpConfirmed ||
                                      service->protocol.status == ProtocolVerification::HttpsConfirmed;
            if (webConfirmed) {
                service->lan = ComputeLan(service->endpoint, service->classification,
                                           batch.lanIpv4, service->protocol.httpProtocol);
            } else {
                service->lan.candidateLanUrl.clear();
                service->lan.lanUrlPotentiallySuitable = false;
            }

            if (webConfirmed) {
                const auto candidates = SelectDocumentationCandidates(
                    service->classification, service->classification.frameworkLabel, 9);
                DocumentationObservation verifiedInteractive;
                DocumentationObservation verifiedMachine;
                std::vector<DocumentationObservation> verifiedOptions;
                bool budgetStopped = false;
                for (const auto& candidate : candidates) {
                    if (cancel.load()) {
                        result.cancelled = true;
                        return result;
                    }
                    if (NowSteadyMs() >= deadlineSteady) {
                        budgetStopped = true;
                        break;
                    }
                    HttpProbeResponse docResponse;
                    if (!probeWithCache(key, probeEndpoint, *service, service->protocol.httpProtocol,
                                        candidate.path, docResponse)) {
                        result.cancelled = true;
                        return result;
                    }
                    if (docResponse.statusCode < 200 || docResponse.statusCode >= 300 ||
                        (docResponse.status != ProtocolVerification::HttpConfirmed &&
                         docResponse.status != ProtocolVerification::HttpsConfirmed)) continue;
                    std::wstring detail;
                    if (!VerifyDocumentationContent(docResponse.body, candidate, detail)) continue;
                    DocumentationObservation observation;
                    observation.kind = candidate.expectedKind;
                    observation.path = candidate.path;
                    observation.url = LocalWebUrl(service->endpoint, service->protocol.httpProtocol) + candidate.path;
                    observation.statusCode = docResponse.statusCode;
                    observation.detail = detail;
                    observation.verifiedAtUnixMs = docResponse.completedAtUnixMs != 0
                        ? docResponse.completedAtUnixMs : NowUnixMs();
                    verifiedOptions.push_back(observation);
                    if (candidate.expectedKind == DocumentationKind::InteractiveUi &&
                        verifiedInteractive.kind == DocumentationKind::None) {
                        verifiedInteractive = observation;
                    } else if (candidate.expectedKind == DocumentationKind::OpenApiJson &&
                               verifiedMachine.kind == DocumentationKind::None) {
                        verifiedMachine = observation;
                    }
                }
                if (!verifiedOptions.empty()) {
                    service->documentationOptions = verifiedOptions;
                    service->documentation = verifiedInteractive.kind != DocumentationKind::None
                        ? verifiedInteractive : verifiedMachine;
                } else if (!candidates.empty()) {
                    service->documentation.detail = budgetStopped
                        ? L"API documentation verification budget reached before completion."
                        : L"No candidate route passed content verification.";
                }
                if (budgetStopped) {
                    snapshot->diagnostics.warnings.push_back(
                        L"HTTP verification budget reached while checking API documentation candidates.");
                }
            }
        }
    }

    // Demand-driven resource sampling: only explicit selected detail keys and
    // (when the flyout is visible) a bounded set of visible web/dev services.
    if (m_resourceSampler != nullptr) {
        std::vector<std::wstring> sampleKeys = request.resourceSampleKeys;
        if (request.sampleVisibleResources) {
            size_t visibleSampled = 0;
            for (const auto& service : snapshot->services) {
                if (visibleSampled >= 8) break;
                if (!service.IsWebActionEligible()) continue;
                const std::wstring key = service.ServiceKey();
                if (std::find(sampleKeys.begin(), sampleKeys.end(), key) == sampleKeys.end()) {
                    sampleKeys.push_back(key);
                }
                ++visibleSampled;
            }
        }
        std::set<std::wstring> sampled;
        for (const auto& key : sampleKeys) {
            if (cancel.load()) { result.cancelled = true; return result; }
            if (sampled.size() >= 8) break;
            if (!sampled.insert(key).second) continue;
            ObservedService* service = nullptr;
            for (auto& candidate : snapshot->services) {
                if (candidate.ServiceKey() == key) { service = &candidate; break; }
            }
            if (!service || service->ownership != OwnershipStatus::Verified) continue;
            ResourceSample sample;
            m_resourceSampler->Sample(service->owner, sample);
            service->process.resources = sample;
        }
    }

    // Build structured search fields from observed/enriched values.
    for (auto& service : snapshot->services) {
        ServiceSearchFields fields;
        fields.project = service.process.project.projectName;
        auto aliasIt = explicitAliasByServiceKey.find(service.ServiceKey());
        if (aliasIt != explicitAliasByServiceKey.end()) fields.alias = aliasIt->second;
        fields.friendlyName = service.displayName;
        fields.publisher = service.process.exeMetadata.companyName;
        std::wstring svcJoined;
        for (const auto& ws : service.process.windowsServices) {
            if (!svcJoined.empty()) svcJoined += L" ";
            svcJoined += ws.serviceName + L" " + ws.displayName;
        }
        fields.serviceNames = svcJoined;
        fields.port = std::to_wstring(service.endpoint.port);
        fields.pid = std::to_wstring(service.owner.pid);
        fields.process = !service.owner.name.empty() ? service.owner.name : service.process.snapshotExeName;
        fields.runtime = service.process.runtime.runtime;
        fields.framework = service.classification.frameworkLabel;
        fields.protocol = !service.protocol.httpProtocol.empty()
            ? service.protocol.httpProtocol : std::wstring(TransportLabel(service.endpoint.transport));
        fields.category = ServiceCategoryLabel(service.classification.primary);
        fields.address = NormalizeAddress(service.endpoint.address);
        if (!service.protocol.stale) fields.pageTitle = service.protocol.pageTitle;
        fields.transport = TransportLabel(service.endpoint.transport);
        service.searchFields = std::move(fields);
    }

    for (const auto& service : snapshot->services) {
        if (!service.IsWebActionEligible()) continue;
        const auto key = std::wstring(TransportLabel(service.endpoint.transport)) + L"|" +
            std::to_wstring(service.endpoint.port) + L"|pid=" + std::to_wstring(service.owner.pid) +
            L"|ct=" + std::to_wstring(service.owner.creationTime);
        auto group = groups.find(key);
        if (group != groups.end()) {
            group->second.webActionEligible = true;
            group->second.primaryCategory = service.classification.primary;
        }
    }
    for (auto& entry : groups) snapshot->displayGroups.push_back(std::move(entry.second));
    std::sort(snapshot->displayGroups.begin(), snapshot->displayGroups.end(),
              [](const DisplayGroup& a, const DisplayGroup& b) {
                  if (a.port != b.port) return a.port < b.port;
                  if (a.transport != b.transport) return a.transport < b.transport;
                  if (a.owner.pid != b.owner.pid) return a.owner.pid < b.owner.pid;
                  return a.owner.creationTime < b.owner.creationTime;
              });

    if (snapshot->diagnostics.AnyTableFailed()) snapshot->diagnostics.partial = true;
    const auto idStats = ComputeIdentificationStats(*snapshot);
    snapshot->diagnostics.rawEndpointCount = idStats.rawEndpointCount;
    snapshot->diagnostics.uniqueProcessCount = idStats.uniqueProcessCount;
    snapshot->diagnostics.verifiedOwnerCount = idStats.verifiedOwnerCount;
    snapshot->diagnostics.snapshotOnlyCount = idStats.snapshotOnlyCount;
    snapshot->diagnostics.serviceAssociatedCount = idStats.serviceAssociatedCount;
    snapshot->diagnostics.restrictedOwnerCount = idStats.restrictedOwnerCount;
    snapshot->diagnostics.unidentifiedCount = idStats.unidentifiedCount;
    snapshot->diagnostics.groupedRowCount = idStats.groupedRowCount;
    const uint64_t finishedSteady = NowSteadyMs();
    snapshot->diagnostics.snapshotBuildDurationMs =
        finishedSteady - collectedSteady;
    snapshot->durationMs = snapshot->diagnostics.enumerationDurationMs + snapshot->diagnostics.snapshotBuildDurationMs;
    result.snapshot = std::move(snapshot);
    return result;
}

} // namespace PortPeekCore
