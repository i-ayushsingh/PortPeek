#include "core/discovery_model.h"

#include <algorithm>

namespace PortPeekCore {

std::wstring MakeServiceKey(const EndpointIdentity& endpoint, const ProcessIdentity& owner) {
    std::wstring key = endpoint.Key();
    key += L"|pid=";
    key += std::to_wstring(owner.pid);
    key += L"|ct=";
    key += std::to_wstring(owner.creationTime);
    return key;
}

std::wstring ObservedService::ServiceKey() const {
    return MakeServiceKey(endpoint, owner);
}

std::wstring LocalWebUrl(const EndpointIdentity& endpoint, const std::wstring& scheme) {
    if (endpoint.transport != TransportProtocol::Tcp || !endpoint.HasAddress() || !endpoint.port ||
        endpoint.scopeId || (scheme != L"http" && scheme != L"https")) return {};
    const bool ipv6 = endpoint.addressFamily == AddressFamily::IPv6;
    std::wstring host = endpoint.address;
    if (endpoint.IsWildcard()) host = ipv6 ? L"::1" : L"127.0.0.1";
    if (ipv6) host = L"[" + host + L"]";
    return scheme + L"://" + host + L":" + std::to_wstring(endpoint.port);
}

std::wstring ServiceSearchFields::Combined() const {
    std::wstring combined;
    auto append = [&](const std::wstring& value) {
        if (value.empty()) return;
        if (!combined.empty()) combined += L" ";
        combined += value;
    };
    append(project);
    append(alias);
    append(friendlyName);
    append(serviceNames);
    append(publisher);
    append(port);
    append(pid);
    append(process);
    append(runtime);
    append(framework);
    append(protocol);
    append(transport);
    append(category);
    append(address);
    append(pageTitle);
    return combined;
}

bool ObservedService::IsWebActionEligible() const {
    if (endpoint.transport != TransportProtocol::Tcp) return false;
    if (ownership != OwnershipStatus::Verified) return false;
    if (!classification.webCapable || !classification.devServer) return false;
    if (protocol.stale || protocol.certificateVerificationFailed) return false;
    if (protocol.status != ProtocolVerification::Unverified && protocol.httpProtocol.empty()) return false;
    return !LocalWebUrl(endpoint, protocol.httpProtocol.empty() ? L"http" : protocol.httpProtocol).empty();
}

const ObservedService* DiscoverySnapshot::FindService(const std::wstring& serviceKey) const {
    for (const auto& service : services) {
        if (service.ServiceKey() == serviceKey) return &service;
    }
    return nullptr;
}

SelectionResolution ResolveSelection(const std::wstring& previousServiceKey,
                                     const DiscoverySnapshot& snapshot) {
    SelectionResolution result;
    if (previousServiceKey.empty()) {
        result.status = SelectionStatus::NoSelection;
        result.explanation = L"No previous selection.";
        return result;
    }
    const auto* current = snapshot.FindService(previousServiceKey);
    if (current && current->ownership == OwnershipStatus::Verified) {
        result.status = SelectionStatus::Preserved;
        result.serviceKey = previousServiceKey;
        result.explanation = L"Selected service still matches its stable identity.";
        return result;
    }
    if (current) {
        result.status = SelectionStatus::Vanished;
        result.explanation = L"Selected ownership could not be verified; selection was cleared.";
        return result;
    }

    // Determine whether an endpoint from the previous key now belongs to a
    // different process (port reuse / replacement) or disappeared entirely.
    const size_t pidPos = previousServiceKey.find(L"|pid=");
    const std::wstring previousEndpointKey = pidPos == std::wstring::npos
        ? previousServiceKey : previousServiceKey.substr(0, pidPos);
    for (const auto& service : snapshot.services) {
        if (service.endpoint.Key() == previousEndpointKey) {
            result.status = SelectionStatus::ReplacedByDifferentProcess;
            result.explanation = L"The selected endpoint is now owned by a different process identity; selection was cleared.";
            return result;
        }
    }
    result.status = SelectionStatus::Vanished;
    result.explanation = L"The selected service disappeared from the latest observation; selection was cleared.";
    return result;
}

bool SnapshotPublisher::Publish(std::shared_ptr<const DiscoverySnapshot> snapshot) {
    if (!snapshot) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (snapshot->generation == 0 || snapshot->generation <= m_generation) return false;
    m_latest = std::move(snapshot);
    m_generation = m_latest->generation;
    return true;
}

std::shared_ptr<const DiscoverySnapshot> SnapshotPublisher::Latest() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_latest;
}

uint64_t SnapshotPublisher::LatestGeneration() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_generation;
}

void SnapshotPublisher::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_latest.reset();
    m_generation = 0;
}

uint64_t WindowsTicksToUnixMs(uint64_t fileTimeTicks) {
    // Windows FILETIME epoch (1601-01-01) to Unix epoch (1970-01-01).
    constexpr uint64_t kEpochDelta100ns = 116444736000000000ULL;
    if (fileTimeTicks <= kEpochDelta100ns) return 0;
    return (fileTimeTicks - kEpochDelta100ns) / 10000ULL;
}

} // namespace PortPeekCore
