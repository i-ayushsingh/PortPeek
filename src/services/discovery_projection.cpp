#include "ports.h"

#include <map>
#include <set>

std::vector<ListeningPort> ProjectDiscoveryRows(const PortPeekCore::DiscoverySnapshot& snapshot) {
    using namespace PortPeekCore;
    std::map<uint16_t, std::set<Pid>> tcpOwners;
    std::map<uint16_t, std::vector<const ObservedService*>> tcpBindings;
    for (const auto& service : snapshot.services) {
        if (service.endpoint.transport != TransportProtocol::Tcp) continue;
        tcpOwners[service.endpoint.port].insert(service.owner.pid);
        tcpBindings[service.endpoint.port].push_back(&service);
    }
    std::vector<ListeningPort> rows;
    rows.reserve(snapshot.services.size());
    for (const auto& service : snapshot.services) {
        const auto& endpoint = service.endpoint;
        ListeningPort row;
        row.serviceKey = service.ServiceKey();
        row.port = endpoint.port;
        row.pid = service.owner.pid;
        row.processIdentity = service.owner;
        row.snapshotGeneration = snapshot.generation;
        row.processName = !service.owner.name.empty() ? service.owner.name
                        : (!service.process.snapshotExeName.empty() ? service.process.snapshotExeName : L"");
        row.projectName = service.displayName;
        if (service.process.project.folderVerified) row.projectFolder = service.process.project.projectFolder;
        row.framework = service.classification.frameworkLabel;
        row.customAlias = service.searchFields.alias;
        row.searchText = ToLowerCopy(service.searchFields.Combined());
        row.category = service.classification.primary;
        row.bindingLabel = std::wstring(TransportLabel(endpoint.transport)) + L" " + endpoint.address;
        if (endpoint.scopeId) row.bindingLabel += L"%" + std::to_wstring(endpoint.scopeId);
        row.canVerify = endpoint.transport == TransportProtocol::Tcp && service.ownership == OwnershipStatus::Verified &&
                        (service.classification.httpProbeEligible || service.classification.webCapable);
        if (service.ownership != OwnershipStatus::Verified) row.processIdentity.creationTime = 0;
        if (endpoint.transport == TransportProtocol::Tcp) {
            row.listeners.push_back({L"tcp", AddressFamilyLabel(endpoint.addressFamily), endpoint.address,
                                     endpoint.port, endpoint.scopeId});
            for (const auto pid : tcpOwners.at(endpoint.port)) {
                if (pid != row.pid) row.otherListenerPids.push_back(pid);
            }
        }
        row.isDevServer = endpoint.transport == TransportProtocol::Tcp && service.classification.devServer;
        row.verificationLabel = service.protocol.stale ? L"Verification expired" : ProtocolVerificationLabel(service.protocol.status);
        if (service.protocol.statusCode) row.verificationLabel += L" (" + std::to_wstring(service.protocol.statusCode) + L")";
        if (!service.protocol.stale) {
            row.pageTitle = service.protocol.pageTitle;
            row.serverHeader = service.protocol.serverHeader;
        }
        if (service.IsWebActionEligible()) {
            const auto& peers = tcpBindings.at(endpoint.port);
            const bool ambiguous = std::any_of(peers.begin(), peers.end(), [&](const auto* peer) {
                if (peer == &service || SameProcessIdentity(peer->owner, service.owner)) return false;
                const auto& binding = peer->endpoint;
                if (binding.addressFamily != endpoint.addressFamily) {
                    return (binding.addressFamily == AddressFamily::IPv6 && binding.IsWildcard()) ||
                           (endpoint.addressFamily == AddressFamily::IPv6 && endpoint.IsWildcard());
                }
                return !binding.HasAddress() || binding.IsWildcard() || endpoint.IsWildcard() ||
                    (binding.address == endpoint.address && binding.scopeId == endpoint.scopeId);
            });
            if (!ambiguous) {
                row.protocol = service.protocol.httpProtocol.empty() ? L"http" : service.protocol.httpProtocol;
                row.webUrl = LocalWebUrl(endpoint, row.protocol);
                row.lanUrl = service.lan.candidateLanUrl;
                row.swaggerUrl = service.documentation.url;
                row.documentationKind = service.documentation.kind;
            } else {
                row.verificationLabel = L"Overlapping listener ownership";
            }
        }
        if (!service.protocol.stale && service.protocol.responseMs >= 0.0) {
            row.latencyMs = static_cast<int>(service.protocol.responseMs + 0.5);
            if (row.latencyMs > 500) row.health = NetProbe::PortHealth::Slow;
        }
        if (service.process.resources.memoryAvailable) row.memoryMb = service.process.resources.workingSetBytes / (1024 * 1024);
        row.isOrphaned = service.process.possibleOrphanHint;
        rows.push_back(std::move(row));
    }
    return rows;
}
