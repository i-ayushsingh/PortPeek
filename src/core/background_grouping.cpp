#include "core/background_grouping.h"

#include <algorithm>
#include <map>
#include <set>

namespace PortPeekCore {

namespace {

bool ContainsLower(const std::wstring& lowerHay, const wchar_t* needle) {
    return lowerHay.find(needle) != std::wstring::npos;
}

bool IsBrowserExe(const std::wstring& exeLower) {
    return exeLower == L"chrome.exe" || exeLower == L"msedge.exe" || exeLower == L"firefox.exe" ||
           exeLower == L"brave.exe" || exeLower == L"opera.exe" || exeLower == L"vivaldi.exe" ||
           exeLower == L"arc.exe" || exeLower == L"chromium.exe" || exeLower == L"msedgewebview2.exe";
}

bool IsVirtualizationExe(const std::wstring& exeLower) {
    return ContainsLower(exeLower, L"docker") || ContainsLower(exeLower, L"wsl") ||
           ContainsLower(exeLower, L"vmwp") || ContainsLower(exeLower, L"vmms") ||
           ContainsLower(exeLower, L"vmcompute") || ContainsLower(exeLower, L"vmmem") ||
           ContainsLower(exeLower, L"hyper-v") || ContainsLower(exeLower, L"virtualbox") ||
           ContainsLower(exeLower, L"vmware") || ContainsLower(exeLower, L"qemu") ||
           ContainsLower(exeLower, L"hns") || exeLower == L"com.docker.backend.exe";
}

bool IsNetworkDiscoveryServiceOrPort(const ObservedService& obs, const std::wstring& exeLower) {
    for (const auto& svc : obs.process.windowsServices) {
        const std::wstring n = ToLowerCopy(svc.serviceName);
        if (n == L"ssdpsrv" || n == L"fdrespub" || n == L"fdphost" || n == L"dnscache" ||
            n == L"upnphost" || n == L"lltdsvc" || n == L"pnrpsvc" || n == L"p2psvc") {
            return true;
        }
    }
    if (obs.endpoint.transport == TransportProtocol::Udp) {
        const auto p = obs.endpoint.port;
        if (p == 137 || p == 138 || p == 1900 || p == 3702 || p == 5353 || p == 5355 || p == 2177) {
            // Only treat as Network Discovery if process looks like OS/discovery host.
            if (exeLower == L"svchost.exe" || exeLower == L"system" || exeLower == L"dashost.exe" ||
                ContainsLower(exeLower, L"mdns") || ContainsLower(exeLower, L"bonjour") ||
                obs.process.exeMetadata.available) {
                return true;
            }
        }
    }
    return false;
}

std::wstring BestExeName(const ObservedService& obs) {
    if (!obs.owner.name.empty() && !EqualsIgnoreCase(obs.owner.name, L"Unknown process")) {
        return obs.owner.name;
    }
    if (!obs.process.snapshotExeName.empty()) {
        return obs.process.snapshotExeName;
    }
    return L"";
}

std::wstring ServiceListSummary(const std::vector<WindowsServiceInfo>& svcs) {
    if (svcs.empty()) return L"";
    if (svcs.size() == 1) {
        return !svcs[0].displayName.empty() ? svcs[0].displayName : svcs[0].serviceName;
    }
    return std::to_wstring(svcs.size()) + L" associated services";
}

} // namespace

const wchar_t* WeakProtocolHint(TransportProtocol transport, std::uint16_t port) {
    if (transport == TransportProtocol::Udp) {
        switch (port) {
        case 53:    return L"Common DNS port (hint only)";
        case 67:
        case 68:    return L"Common DHCP port (hint only)";
        case 123:   return L"Common NTP port (hint only)";
        case 137:
        case 138:   return L"Common NetBIOS port (hint only)";
        case 500:
        case 4500:  return L"Common IPSec / IKE port (hint only)";
        case 1900:  return L"Common SSDP / UPnP port (hint only)";
        case 2177:  return L"Common qWave (QWAVE) port (hint only)";
        case 3702:  return L"Common WS-Discovery port (hint only)";
        case 5353:  return L"Common mDNS port (hint only)";
        case 5355:  return L"Common LLMNR port (hint only)";
        default:    return L"";
        }
    }
    switch (port) {
    case 22:    return L"Common SSH port (hint only)";
    case 80:    return L"Common HTTP port (hint only)";
    case 135:   return L"Common RPC Endpoint Mapper port (hint only)";
    case 139:   return L"Common NetBIOS Session port (hint only)";
    case 443:   return L"Common HTTPS port (hint only)";
    case 445:   return L"Common SMB port (hint only)";
    case 1433:  return L"Common SQL Server port (hint only)";
    case 3306:  return L"Common MySQL port (hint only)";
    case 3389:  return L"Common RDP port (hint only)";
    case 5040:  return L"Common Connected Devices Platform port (hint only)";
    case 5357:  return L"Common WSDAPI HTTP port (hint only)";
    case 5432:  return L"Common PostgreSQL port (hint only)";
    case 6379:  return L"Common Redis port (hint only)";
    case 7680:  return L"Common Delivery Optimization port (hint only)";
    case 11434: return L"Common Ollama API port (hint only)";
    case 27017: return L"Common MongoDB port (hint only)";
    default:    return L"";
    }
}

bool IsSharedServiceHostExe(const std::wstring& exeName) {
    const std::wstring lower = ToLowerCopy(exeName);
    return lower == L"svchost.exe" || lower == L"rundll32.exe" || lower == L"dllhost.exe" ||
           lower == L"taskhostw.exe" || lower == L"sihost.exe" || lower == L"dashost.exe" ||
           lower == L"wudfhost.exe";
}

BackgroundCategory ClassifyBackgroundCategory(const ObservedService& obs) {
    const std::wstring exeLower = ToLowerCopy(BestExeName(obs));
    const auto primary = obs.classification.primary;

    if (obs.owner.pid == 0 && exeLower.empty()) {
        return BackgroundCategory::UnidentifiedEndpoints;
    }
    if (IsVirtualizationExe(exeLower)) {
        return BackgroundCategory::VirtualizationAndContainers;
    }
    if (primary == ServiceCategory::Database || primary == ServiceCategory::CacheOrMessageBroker) {
        return BackgroundCategory::DatabasesAndCaches;
    }
    if (primary == ServiceCategory::BrowserHelper || IsBrowserExe(exeLower)) {
        return BackgroundCategory::Browsers;
    }
    if (primary == ServiceCategory::IdeOrLanguageServer || primary == ServiceCategory::DevelopmentUtility ||
        primary == ServiceCategory::WebDevServer || primary == ServiceCategory::ApiServer ||
        primary == ServiceCategory::StaticFileServer || primary == ServiceCategory::LocalAiService) {
        return BackgroundCategory::DevelopmentTools;
    }
    if (IsNetworkDiscoveryServiceOrPort(obs, exeLower)) {
        return BackgroundCategory::NetworkDiscovery;
    }
    if (!obs.process.windowsServices.empty() || primary == ServiceCategory::WindowsSystemService ||
        obs.owner.pid == 4 || exeLower == L"svchost.exe" || exeLower == L"lsass.exe" ||
        exeLower == L"services.exe" || exeLower == L"wininit.exe" || exeLower == L"spoolsv.exe" ||
        exeLower == L"msmpeng.exe" || exeLower == L"nissrv.exe") {
        return BackgroundCategory::WindowsServices;
    }
    if (exeLower.empty()) {
        if (obs.ownership == OwnershipStatus::Inaccessible) {
            return BackgroundCategory::LimitedAccessProcesses;
        }
        return BackgroundCategory::UnidentifiedEndpoints;
    }
    if (obs.ownership == OwnershipStatus::Inaccessible && obs.process.windowsServices.empty() &&
        !obs.process.exeMetadata.available && !obs.process.packagedApp.available) {
        return BackgroundCategory::LimitedAccessProcesses;
    }
    return BackgroundCategory::BackgroundApplications;
}

DisplayIdentityText FormatObservationDisplayText(const ObservedService& obs) {
    DisplayIdentityText out;
    const std::wstring exe = BestExeName(obs);
    const std::wstring trans = (obs.endpoint.transport == TransportProtocol::Udp) ? L"UDP" : L"TCP";
    const std::wstring fam = AddressFamilyLabel(obs.endpoint.addressFamily);
    out.confidence = obs.process.identityConfidence;

    // Case 1: Explicit user/workspace alias or project name always wins.
    if (!obs.searchFields.alias.empty()) {
        out.title = obs.searchFields.alias;
        out.subtitle = exe.empty() ? (trans + L" \u00B7 " + fam) : (exe + L" \u00B7 " + trans);
        return out;
    }
    if (!obs.process.project.projectName.empty()) {
        out.title = obs.process.project.projectName;
        std::wstring sub;
        if (!obs.classification.frameworkLabel.empty()) sub += obs.classification.frameworkLabel + L" \u00B7 ";
        sub += exe.empty() ? trans : exe;
        out.subtitle = sub;
        return out;
    }

    // Case 2: Windows Service(s) associated via SCM.
    if (!obs.process.windowsServices.empty()) {
        const auto& svcs = obs.process.windowsServices;
        if (svcs.size() == 1) {
            out.title = !svcs[0].displayName.empty() ? svcs[0].displayName : svcs[0].serviceName;
            out.subtitle = (!exe.empty() ? (exe + L" \u00B7 ") : L"") + trans;
        } else {
            out.title = IsSharedServiceHostExe(exe) ? L"Windows Service Host" : (exe.empty() ? L"Windows Services" : exe);
            out.subtitle = (!exe.empty() ? (exe + L" \u00B7 ") : L"") + ServiceListSummary(svcs);
        }
        out.confidence = IdentityConfidence::ServiceAssociated;
        return out;
    }

    // Case 3: Kernel/System special PIDs.
    if (obs.owner.pid == 4) {
        out.title = L"System";
        out.subtitle = L"NT Kernel \u00B7 " + trans + L" \u00B7 " + fam;
        out.isRestricted = true;
        out.confidence = IdentityConfidence::Verified;
        return out;
    }
    if (obs.owner.pid == 0 && exe.empty()) {
        out.title = L"Unidentified endpoint";
        out.subtitle = trans + L" \u00B7 " + fam + L" \u00B7 Owner unavailable";
        out.isUnidentified = true;
        out.confidence = IdentityConfidence::OwnerUnavailable;
        return out;
    }

    // Case 4: Packaged app / PE executable metadata friendly name.
    if (obs.process.packagedApp.available && !obs.process.packagedApp.displayName.empty()) {
        out.title = obs.process.packagedApp.displayName;
        out.subtitle = (!exe.empty() ? (exe + L" \u00B7 ") : L"") + trans;
        out.confidence = IdentityConfidence::ApplicationMetadata;
        return out;
    }
    if (obs.process.exeMetadata.available) {
        const auto& md = obs.process.exeMetadata;
        const std::wstring friendly = !md.fileDescription.empty() ? md.fileDescription : md.productName;
        if (!friendly.empty() && !EqualsIgnoreCase(friendly, exe)) {
            out.title = friendly;
            out.subtitle = (!exe.empty() ? (exe + L" \u00B7 ") : L"") + trans;
            out.confidence = IdentityConfidence::ApplicationMetadata;
            return out;
        }
    }

    // Case 5: Observed executable filename (from verified query OR snapshot fallback).
    if (!exe.empty()) {
        out.title = exe;
        if (obs.ownership == OwnershipStatus::Inaccessible || obs.process.hasSnapshotOnlyName) {
            out.subtitle = L"PID " + std::to_wstring(obs.owner.pid) + L" \u00B7 " + trans + L" \u00B7 Limited access";
            out.isRestricted = true;
        } else {
            out.subtitle = L"PID " + std::to_wstring(obs.owner.pid) + L" \u00B7 " + trans + L" \u00B7 " + fam;
        }
        return out;
    }

    // Case 6: Restricted or completely unidentified — NEVER duplicate "Unknown process"!
    if (obs.ownership == OwnershipStatus::ProcessExited) {
        out.title = L"Exited process";
        out.subtitle = L"PID " + std::to_wstring(obs.owner.pid) + L" \u00B7 " + trans + L" \u00B7 " + fam;
        out.isUnidentified = true;
        out.confidence = IdentityConfidence::ProcessExited;
        return out;
    }
    if (obs.ownership == OwnershipStatus::Inaccessible) {
        out.title = L"Restricted process";
        out.subtitle = L"PID " + std::to_wstring(obs.owner.pid) + L" \u00B7 " + trans + L" \u00B7 " + fam;
        out.isRestricted = true;
        out.confidence = IdentityConfidence::RestrictedAccess;
        return out;
    }
    out.title = L"Unidentified endpoint";
    out.subtitle = trans + L" \u00B7 " + fam + L" \u00B7 Owner unavailable";
    out.isUnidentified = true;
    out.confidence = IdentityConfidence::OwnerUnavailable;
    return out;
}

std::vector<GroupedBackgroundEntry> BuildGroupedBackgroundEntries(
    const std::vector<ObservedService>& services,
    bool includeDevServers) {
    std::map<std::wstring, GroupedBackgroundEntry> groups;

    for (const auto& obs : services) {
        if (!includeDevServers && obs.classification.devServer && obs.endpoint.transport == TransportProtocol::Tcp) {
            continue;
        }

        const auto disp = FormatObservationDisplayText(obs);
        const auto cat = ClassifyBackgroundCategory(obs);
        const std::wstring exe = BestExeName(obs);
        const std::wstring transStr = (obs.endpoint.transport == TransportProtocol::Udp) ? L"UDP" : L"TCP";

        // Group strictly when owner PID + creation time + exe + transport + port match.
        // Never collapse unrelated unidentified owners (pid == 0 gets address-specific key).
        std::wstring key;
        if (obs.owner.pid == 0 && exe.empty()) {
            key = obs.ServiceKey();
        } else {
            key = transStr + L"|" + std::to_wstring(obs.endpoint.port) +
                  L"|pid=" + std::to_wstring(obs.owner.pid) +
                  L"|ct=" + std::to_wstring(obs.owner.creationTime) +
                  L"|exe=" + ToLowerCopy(exe);
        }

        std::wstring bindLabel = transStr + L" " + AddressFamilyLabel(obs.endpoint.addressFamily) + L" " +
                                 (obs.endpoint.address.empty() ? L"?" : obs.endpoint.address);
        if (obs.endpoint.scopeId != 0) bindLabel += L"%" + std::to_wstring(obs.endpoint.scopeId);

        auto it = groups.find(key);
        if (it == groups.end()) {
            GroupedBackgroundEntry g;
            g.groupKey = key;
            g.category = cat;
            g.title = disp.title;
            g.subtitle = disp.subtitle;
            g.exeName = exe;
            g.publisher = obs.process.exeMetadata.companyName;
            g.port = obs.endpoint.port;
            g.pid = obs.owner.pid;
            g.transport = obs.endpoint.transport;
            g.confidence = disp.confidence;
            g.isRestricted = disp.isRestricted;
            g.isUnidentified = disp.isUnidentified;
            g.hasActionableWarning = obs.protocol.certificateVerificationFailed;
            g.serviceKeys.push_back(obs.ServiceKey());
            g.bindingLabels.push_back(bindLabel);

            std::wstring svcJoined;
            for (const auto& s : obs.process.windowsServices) {
                if (!svcJoined.empty()) svcJoined += L" ";
                svcJoined += s.serviceName + L" " + s.displayName;
            }
            g.serviceNamesJoined = svcJoined;
            g.searchTextLower = ToLowerCopy(
                g.title + L" " + g.subtitle + L" " + g.exeName + L" " + g.publisher + L" " +
                g.serviceNamesJoined + L" " + std::to_wstring(g.port) + L" " +
                std::to_wstring(g.pid) + L" " + transStr + L" " +
                BackgroundCategoryLabel(g.category) + L" " + bindLabel);
            groups.emplace(key, std::move(g));
        } else {
            it->second.serviceKeys.push_back(obs.ServiceKey());
            if (std::find(it->second.bindingLabels.begin(), it->second.bindingLabels.end(), bindLabel) ==
                it->second.bindingLabels.end()) {
                it->second.bindingLabels.push_back(bindLabel);
            }
            it->second.searchTextLower += L" " + ToLowerCopy(bindLabel);
        }
    }

    std::vector<GroupedBackgroundEntry> out;
    out.reserve(groups.size());
    for (auto& kv : groups) {
        auto& g = kv.second;
        if (g.serviceKeys.size() > 1) {
            const std::wstring transStr = (g.transport == TransportProtocol::Udp) ? L"UDP" : L"TCP";
            if (!g.exeName.empty()) {
                g.subtitle = g.exeName + L" \u00B7 " + transStr + L" \u00B7 " +
                             std::to_wstring(g.serviceKeys.size()) + L" bindings";
            } else {
                g.subtitle = transStr + L" \u00B7 " + std::to_wstring(g.serviceKeys.size()) + L" bindings";
            }
        }
        out.push_back(std::move(g));
    }

    std::sort(out.begin(), out.end(), [](const GroupedBackgroundEntry& a, const GroupedBackgroundEntry& b) {
        if (a.category != b.category) return static_cast<int>(a.category) < static_cast<int>(b.category);
        if (a.title != b.title) return ToLowerCopy(a.title) < ToLowerCopy(b.title);
        return a.port < b.port;
    });
    return out;
}

IdentificationStats ComputeIdentificationStats(const DiscoverySnapshot& snapshot) {
    IdentificationStats st;
    st.rawEndpointCount = snapshot.services.size();
    std::set<std::pair<Pid, CreationTime>> seenProcs;
    for (const auto& s : snapshot.services) {
        const auto pk = std::make_pair(s.owner.pid, s.owner.creationTime);
        if (!seenProcs.insert(pk).second) continue;
        ++st.uniqueProcessCount;

        if (!s.process.windowsServices.empty()) {
            ++st.serviceAssociatedCount;
        }
        if (s.ownership == OwnershipStatus::Verified) {
            ++st.verifiedOwnerCount;
        } else if (s.process.hasSnapshotOnlyName || !s.process.snapshotExeName.empty()) {
            ++st.snapshotOnlyCount;
            if (s.ownership == OwnershipStatus::Inaccessible) ++st.restrictedOwnerCount;
        } else if (s.ownership == OwnershipStatus::Inaccessible) {
            ++st.restrictedOwnerCount;
            ++st.unidentifiedCount;
        } else {
            ++st.unidentifiedCount;
        }
    }
    st.groupedRowCount = BuildGroupedBackgroundEntries(snapshot.services, true).size();
    return st;
}

} // namespace PortPeekCore
