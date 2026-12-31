#include "core/lan_policy.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace PortPeekCore {

namespace {

std::wstring LowerCopy(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

bool ContainsAny(const std::wstring& haystack, std::initializer_list<const wchar_t*> needles) {
    for (const wchar_t* n : needles) {
        if (haystack.find(n) != std::wstring::npos) return true;
    }
    return false;
}

std::wstring StripBracketsAndZone(std::wstring addr) {
    while (!addr.empty() && std::iswspace(addr.front())) addr.erase(addr.begin());
    while (!addr.empty() && std::iswspace(addr.back())) addr.pop_back();
    if (addr.size() >= 2 && addr.front() == L'[' && addr.back() == L']') {
        addr = addr.substr(1, addr.size() - 2);
    }
    const size_t pct = addr.find(L'%');
    if (pct != std::wstring::npos) addr.resize(pct);
    return LowerCopy(addr);
}

} // namespace

LanInterfaceKind ClassifyLanInterface(const std::wstring& adapterName,
                                      const std::wstring& description,
                                      std::uint32_t ifType,
                                      bool isUp) {
    if (!isUp) return LanInterfaceKind::Disconnected;
    if (ifType == 24) return LanInterfaceKind::Loopback; // IF_TYPE_SOFTWARE_LOOPBACK

    const std::wstring combined = LowerCopy(adapterName + L" " + description);

    if (ContainsAny(combined, { L"loopback", L"npcap loopback" })) {
        return LanInterfaceKind::Loopback;
    }
    if (ContainsAny(combined, { L"wsl", L"docker", L"vethernet (wsl", L"vethernet (default switch", L"br-" })) {
        return LanInterfaceKind::DockerOrWsl;
    }
    if (ifType == 131 || ContainsAny(combined, {
            L"vpn", L"wireguard", L"tailscale", L"zerotier", L"openvpn",
            L"tap-windows", L"wintun", L"nordlynx", L"protonvpn", L"anyconnect",
            L"fortinet", L"globalprotect", L"hamachi", L"radmin" })) {
        return LanInterfaceKind::Vpn;
    }
    if (ContainsAny(combined, {
            L"vethernet", L"hyper-v", L"vmware", L"virtualbox", L"virtual",
            L"vbox", L"bluetooth", L"teredo", L"isatap", L"6to4", L"bridge" })) {
        return LanInterfaceKind::Virtual;
    }
    if (ifType == 71 || ContainsAny(combined, { L"wi-fi", L"wifi", L"wlan", L"wireless", L"802.11" })) {
        return LanInterfaceKind::PhysicalWifi;
    }
    if (ifType == 6) { // IF_TYPE_ETHERNET_CSMACD
        return LanInterfaceKind::PhysicalEthernet;
    }
    return LanInterfaceKind::OtherPhysical;
}

int LanInterfacePriority(LanInterfaceKind kind, bool isIpv6) {
    int base = 900;
    switch (kind) {
    case LanInterfaceKind::PhysicalWifi:     base = 10; break;
    case LanInterfaceKind::PhysicalEthernet: base = 20; break;
    case LanInterfaceKind::OtherPhysical:    base = 30; break;
    case LanInterfaceKind::Vpn:              base = 60; break;
    case LanInterfaceKind::Virtual:          base = 80; break;
    case LanInterfaceKind::DockerOrWsl:      base = 90; break;
    case LanInterfaceKind::Loopback:         base = 500; break;
    case LanInterfaceKind::Disconnected:     base = 600; break;
    default:                                 base = 100; break;
    }
    // Prefer IPv4 slightly on consumer LANs unless user picks IPv6 explicitly.
    return base + (isIpv6 ? 5 : 0);
}

bool IsLoopbackBindAddress(const std::wstring& addr) {
    const std::wstring clean = StripBracketsAndZone(addr);
    if (clean.empty()) return false;
    if (clean == L"127.0.0.1" || clean == L"::1" || clean == L"localhost" || clean == L"::ffff:127.0.0.1") {
        return true;
    }
    if (clean.rfind(L"127.", 0) == 0) return true;
    return false;
}

bool IsWildcardBindAddress(const std::wstring& addr) {
    const std::wstring clean = StripBracketsAndZone(addr);
    return clean.empty() || clean == L"0.0.0.0" || clean == L"::" || clean == L"*";
}

std::vector<LanCandidate> RankLanCandidates(const std::vector<LanCandidate>& input) {
    std::vector<LanCandidate> out;
    out.reserve(input.size());
    for (auto c : input) {
        if (!c.isUp || c.isLoopback || c.isLinkLocal) continue;
        if (c.kind == LanInterfaceKind::Disconnected || c.kind == LanInterfaceKind::Loopback) continue;
        if (c.address.empty()) continue;
        if (IsLoopbackBindAddress(c.address)) continue;
        // Skip IPv4 link-local 169.254.x.x and IPv6 fe80:: link-local
        const std::wstring clean = StripBracketsAndZone(c.address);
        if (clean.rfind(L"169.254.", 0) == 0 || clean.rfind(L"fe80:", 0) == 0) continue;
        c.priority = LanInterfacePriority(c.kind, c.isIpv6);
        // Deduplicate by exact normalized address
        bool dup = false;
        for (const auto& existing : out) {
            if (StripBracketsAndZone(existing.address) == clean) { dup = true; break; }
        }
        if (!dup) out.push_back(std::move(c));
    }
    std::stable_sort(out.begin(), out.end(), [](const LanCandidate& a, const LanCandidate& b) {
        if (a.priority != b.priority) return a.priority < b.priority;
        return a.adapterName < b.adapterName;
    });
    return out;
}

std::wstring FormatLanShareUrl(const std::wstring& scheme,
                               const std::wstring& address,
                               std::uint16_t port,
                               bool isIpv6) {
    if (address.empty() || port == 0) return L"";
    const std::wstring proto = (LowerCopy(scheme) == L"https") ? L"https" : L"http";
    std::wstring clean = address;
    while (!clean.empty() && std::iswspace(clean.front())) clean.erase(clean.begin());
    while (!clean.empty() && std::iswspace(clean.back())) clean.pop_back();
    if (clean.size() >= 2 && clean.front() == L'[' && clean.back() == L']') {
        clean = clean.substr(1, clean.size() - 2);
    }
    // Strip IPv6 scope ID for URLs (RFC 3986 phones generally reject raw %zone)
    if (isIpv6) {
        const size_t pct = clean.find(L'%');
        if (pct != std::wstring::npos) clean.resize(pct);
    }
    if (isIpv6 || clean.find(L':') != std::wstring::npos) {
        return proto + L"://[" + clean + L"]:" + std::to_wstring(port);
    }
    return proto + L"://" + clean + L":" + std::to_wstring(port);
}

FrameworkLanGuidance GetFrameworkLanBindGuidance(const std::wstring& framework, std::uint16_t port) {
    FrameworkLanGuidance g;
    const std::wstring fw = LowerCopy(framework);
    if (fw.empty() || fw == L"unknown" || fw == L"generic") return g;
    const std::wstring p = port > 0 ? std::to_wstring(port) : L"3000";

    if (fw.find(L"vite") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Vite";
        g.exampleCommand = L"npx vite --host 0.0.0.0 --port " + p;
    } else if (fw.find(L"astro") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Astro";
        g.exampleCommand = L"npx astro dev --host 0.0.0.0 --port " + p;
    } else if (fw.find(L"next") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Next.js";
        g.exampleCommand = L"npx next dev -H 0.0.0.0 -p " + p;
    } else if (fw.find(L"nuxt") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Nuxt";
        g.exampleCommand = L"npx nuxt dev --host 0.0.0.0 --port " + p;
    } else if (fw.find(L"fastapi") != std::wstring::npos || fw.find(L"uvicorn") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Uvicorn / FastAPI";
        g.exampleCommand = L"uvicorn main:app --host 0.0.0.0 --port " + p;
    } else if (fw.find(L"flask") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Flask";
        g.exampleCommand = L"flask run --host=0.0.0.0 --port=" + p;
    } else if (fw.find(L"django") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"Django";
        g.exampleCommand = L"python manage.py runserver 0.0.0.0:" + p;
    } else if (fw.find(L"svelte") != std::wstring::npos) {
        g.recognized = true;
        g.frameworkName = L"SvelteKit";
        g.exampleCommand = L"npx vite dev --host 0.0.0.0 --port " + p;
    } else {
        return g;
    }

    g.note = L"Binding to 0.0.0.0 exposes this service to other reachable devices on your network.";
    return g;
}

LanShareEvaluation EvaluateLanShare(const std::wstring& bindingAddress,
                                    std::uint16_t port,
                                    bool isHttps,
                                    const std::wstring& framework,
                                    const std::vector<LanCandidate>& allCandidates,
                                    const std::wstring& preferredAddress) {
    LanShareEvaluation eval;
    eval.hasHttpsNotice = isHttps;
    eval.reachabilityVerified = false;
    eval.guidance = GetFrameworkLanBindGuidance(framework, port);

    if (port == 0) {
        eval.status = LanShareStatus::InterfaceUnavailable;
        eval.headline = L"No valid port selected";
        eval.detail = L"Select a running local web service to generate a LAN QR code.";
        return eval;
    }

    if (IsLoopbackBindAddress(bindingAddress)) {
        eval.status = LanShareStatus::LocalhostOnly;
        eval.headline = L"This server is only available on this computer.";
        eval.detail = L"It is bound to loopback (" + bindingAddress +
                      L"), so phones on your Wi-Fi cannot connect. Binding to 0.0.0.0 exposes the service to other reachable devices.";
        return eval;
    }

    const auto ranked = RankLanCandidates(allCandidates);

    // If bound to a specific non-wildcard interface address, only that matching interface is valid.
    if (!IsWildcardBindAddress(bindingAddress)) {
        const std::wstring bindClean = StripBracketsAndZone(bindingAddress);
        for (const auto& c : ranked) {
            if (StripBracketsAndZone(c.address) == bindClean) {
                eval.eligibleCandidates.push_back(c);
            }
        }
        if (eval.eligibleCandidates.empty()) {
            // Bound to an address that isn't an active local LAN candidate right now.
            eval.status = LanShareStatus::InterfaceUnavailable;
            eval.headline = L"Bound network interface is unavailable";
            eval.detail = L"This server is bound to " + bindingAddress +
                          L", which is not currently active on a connected LAN adapter.";
            return eval;
        }
    } else {
        eval.eligibleCandidates = ranked;
    }

    if (eval.eligibleCandidates.empty()) {
        eval.status = LanShareStatus::NetworkUnavailable;
        eval.headline = L"No active LAN network interface found";
        eval.detail = L"Connect to Wi-Fi or Ethernet to share this service on your local network.";
        return eval;
    }

    const LanCandidate* chosen = &eval.eligibleCandidates.front();
    if (!preferredAddress.empty()) {
        const std::wstring prefClean = StripBracketsAndZone(preferredAddress);
        for (const auto& c : eval.eligibleCandidates) {
            if (StripBracketsAndZone(c.address) == prefClean) {
                chosen = &c;
                break;
            }
        }
    }

    eval.status = LanShareStatus::EligibleLan;
    eval.selectedAddress = chosen->address;
    eval.selectedIsIpv6 = chosen->isIpv6;
    eval.selectedAdapterLabel = std::wstring(LanInterfaceKindLabel(chosen->kind));
    if (!chosen->adapterName.empty() && LowerCopy(chosen->adapterName) != LowerCopy(eval.selectedAdapterLabel)) {
        eval.selectedAdapterLabel += L" \u00B7 " + chosen->adapterName;
    }
    eval.url = FormatLanShareUrl(isHttps ? L"https" : L"http", chosen->address, port, chosen->isIpv6);
    eval.headline = L"Candidate URL \u2014 reachability not verified";
    eval.detail = isHttps
        ? L"Same Wi-Fi/LAN required. Local HTTPS certificates may show a browser trust warning on mobile devices."
        : L"Same Wi-Fi/LAN required. Windows Firewall must allow inbound traffic on this port.";
    return eval;
}

QrPixelLayout ComputeQrLayout(int matrixSize, float boxWidth, float boxHeight, int quietZoneModules) {
    QrPixelLayout layout;
    if (matrixSize <= 0 || boxWidth <= 0.0f || boxHeight <= 0.0f) return layout;
    const int qz = std::max(4, quietZoneModules);
    const int totalModules = matrixSize + qz * 2;
    const float avail = std::min(boxWidth, boxHeight);
    const int modPx = static_cast<int>(avail / static_cast<float>(totalModules));
    if (modPx < 1) return layout;

    layout.moduleSizePx = modPx;
    layout.quietZoneModules = qz;
    layout.totalDrawSize = static_cast<float>(totalModules * modPx);
    layout.offsetX = std::floor((boxWidth - layout.totalDrawSize) * 0.5f);
    layout.offsetY = std::floor((boxHeight - layout.totalDrawSize) * 0.5f);
    layout.valid = true;
    return layout;
}

} // namespace PortPeekCore
