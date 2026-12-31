#pragma once

// Pure domain logic for Batch 3.5 background service classification,
// honest friendly naming, weak protocol hints, and meaningful binding grouping.
// Zero Win32 or UI headers.

#include "core/discovery_model.h"
#include "core/endpoint_model.h"

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class BackgroundCategory {
    WindowsServices,
    DevelopmentTools,
    Browsers,
    DatabasesAndCaches,
    NetworkDiscovery,
    VirtualizationAndContainers,
    BackgroundApplications,
    LimitedAccessProcesses,
    UnidentifiedEndpoints
};

inline const wchar_t* BackgroundCategoryLabel(BackgroundCategory cat) {
    switch (cat) {
    case BackgroundCategory::WindowsServices:             return L"Windows services";
    case BackgroundCategory::DevelopmentTools:            return L"Development tools";
    case BackgroundCategory::Browsers:                    return L"Browsers";
    case BackgroundCategory::DatabasesAndCaches:          return L"Databases & caches";
    case BackgroundCategory::NetworkDiscovery:            return L"Network discovery";
    case BackgroundCategory::VirtualizationAndContainers: return L"Virtualization & containers";
    case BackgroundCategory::BackgroundApplications:      return L"Background applications";
    case BackgroundCategory::LimitedAccessProcesses:      return L"Limited-access processes";
    case BackgroundCategory::UnidentifiedEndpoints:
    default:                                              return L"Unidentified endpoints";
    }
}

inline const wchar_t* BackgroundCategoryDescription(BackgroundCategory cat) {
    switch (cat) {
    case BackgroundCategory::WindowsServices:             return L"Running Windows service hosts and OS services";
    case BackgroundCategory::DevelopmentTools:            return L"Editors, LSP servers, compilers and dev helpers";
    case BackgroundCategory::Browsers:                    return L"Browser processes and local helper listeners";
    case BackgroundCategory::DatabasesAndCaches:          return L"Database engines, caches and message brokers";
    case BackgroundCategory::NetworkDiscovery:            return L"SSDP, mDNS, LLMNR, NetBIOS and discovery protocols";
    case BackgroundCategory::VirtualizationAndContainers: return L"Docker, WSL, Hyper-V and VM networking";
    case BackgroundCategory::BackgroundApplications:      return L"Identified desktop and background applications";
    case BackgroundCategory::LimitedAccessProcesses:      return L"Protected or elevated processes with limited visibility";
    case BackgroundCategory::UnidentifiedEndpoints:
    default:                                              return L"Endpoints without verified process ownership";
    }
}

// Weak port association hint for Service Details ONLY.
// NEVER used to identify an application or confirm a protocol.
const wchar_t* WeakProtocolHint(TransportProtocol transport, std::uint16_t port);

// True if the executable name is a known Windows service host (e.g. svchost.exe).
bool IsSharedServiceHostExe(const std::wstring& exeName);

// Determines the evidence-based display category for a background observation.
BackgroundCategory ClassifyBackgroundCategory(const ObservedService& obs);

// Formats an honest, non-repetitive title + subtitle pair.
// Never emits "Unknown process" as both title and subtitle.
struct DisplayIdentityText {
    std::wstring title;
    std::wstring subtitle;
    IdentityConfidence confidence = IdentityConfidence::Unidentified;
    bool isRestricted = false;
    bool isUnidentified = false;
};

DisplayIdentityText FormatObservationDisplayText(const ObservedService& obs);

// Grouped background display row preserving all underlying service keys.
struct GroupedBackgroundEntry {
    std::wstring groupKey;
    BackgroundCategory category = BackgroundCategory::UnidentifiedEndpoints;
    std::wstring title;
    std::wstring subtitle;
    std::wstring exeName;
    std::wstring publisher;
    std::wstring serviceNamesJoined;
    std::uint16_t port = 0;
    std::uint32_t pid = 0;
    TransportProtocol transport = TransportProtocol::Tcp;
    IdentityConfidence confidence = IdentityConfidence::Unidentified;
    bool isRestricted = false;
    bool isUnidentified = false;
    bool hasActionableWarning = false;
    std::vector<std::wstring> serviceKeys;  // All underlying raw bindings
    std::vector<std::wstring> bindingLabels; // Individual "IPv4 127.0.0.1" etc.
    std::wstring searchTextLower;
};

// Groups observations by (verified identity or snapshot-exe+pid, transport, port)
// without collapsing distinct processes or unrelated inaccessible owners.
std::vector<GroupedBackgroundEntry> BuildGroupedBackgroundEntries(
    const std::vector<ObservedService>& services,
    bool includeDevServers = false);

struct IdentificationStats {
    size_t rawEndpointCount = 0;
    size_t uniqueProcessCount = 0;
    size_t verifiedOwnerCount = 0;
    size_t snapshotOnlyCount = 0;
    size_t serviceAssociatedCount = 0;
    size_t restrictedOwnerCount = 0;
    size_t unidentifiedCount = 0;
    size_t groupedRowCount = 0;

    double IdentifiedPercent() const {
        if (uniqueProcessCount == 0) return 100.0;
        const size_t identified = uniqueProcessCount >= unidentifiedCount ? (uniqueProcessCount - unidentifiedCount) : 0;
        return 100.0 * static_cast<double>(identified) / static_cast<double>(uniqueProcessCount);
    }
};

IdentificationStats ComputeIdentificationStats(const DiscoverySnapshot& snapshot);

} // namespace PortPeekCore
