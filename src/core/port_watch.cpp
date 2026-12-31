#include "core/port_watch.h"

#include <sstream>

namespace PortPeekCore {

bool PortWatchManager::HasWatch(std::uint16_t port, bool isUdp, WatchEventKind event) const {
    for (const auto& r : m_rules) {
        if (!r.expired && r.port == port && r.isUdp == isUdp && r.event == event) return true;
    }
    return false;
}

std::uint64_t PortWatchManager::AddWatch(std::uint16_t port, bool isUdp, WatchEventKind event, bool oneTime) {
    if (port == 0 || m_rules.size() >= kMaxWatches) return 0;
    if (HasWatch(port, isUdp, event)) return 0;
    PortWatchRule r;
    r.id = m_nextId++;
    r.port = port;
    r.isUdp = isUdp;
    r.event = event;
    r.oneTime = oneTime;
    m_rules.push_back(std::move(r));
    return m_rules.back().id;
}

bool PortWatchManager::RemoveWatch(std::uint64_t id) {
    for (auto it = m_rules.begin(); it != m_rules.end(); ++it) {
        if (it->id == id) { m_rules.erase(it); return true; }
    }
    return false;
}

bool PortWatchManager::SetPaused(std::uint64_t id, bool paused) {
    for (auto& r : m_rules) {
        if (r.id == id) { r.paused = paused; return true; }
    }
    return false;
}

void PortWatchManager::Clear() {
    m_rules.clear();
}

std::vector<WatchNotification> PortWatchManager::Evaluate(
    const std::vector<WatchSnapshotEntry>& entries,
    bool snapshotPartialOrFailed,
    std::uint64_t nowMs,
    std::uint64_t cooldownMs,
    bool suppressDelivery) {
    std::vector<WatchNotification> out;
    if (snapshotPartialOrFailed) {
        // Never confuse incomplete/failed enumeration with a released endpoint!
        return out;
    }

    for (auto& r : m_rules) {
        if (r.paused || r.expired) continue;

        const WatchSnapshotEntry* found = nullptr;
        for (const auto& e : entries) {
            if (e.port == r.port && e.isUdp == r.isUdp) {
                found = &e;
                break;
            }
        }

        const bool occupied = (found != nullptr);
        const std::uint32_t pid = found ? found->pid : 0;
        const std::uint64_t ct = found ? found->creationTime : 0;
        const std::wstring owner = found ? found->ownerName : L"";

        if (!r.hasBaseline) {
            // Establish baseline silently — never spam on initial state or restart!
            r.hasBaseline = true;
            r.lastObservedOccupied = occupied;
            r.lastPid = pid;
            r.lastCreationTime = ct;
            r.lastOwnerName = owner;
            continue;
        }

        bool fired = false;
        std::wstring title;
        std::wstring body;
        const std::wstring proto = r.isUdp ? L"UDP" : L"TCP";

        if (r.event == WatchEventKind::BecomesOccupied && !r.lastObservedOccupied && occupied) {
            fired = true;
            title = proto + L" :" + std::to_wstring(r.port) + L" is now occupied";
            body = owner.empty()
                ? L"A listener was observed on this port. Click to review."
                : (owner + L" is now listening on this port. Click to review.");
        } else if (r.event == WatchEventKind::BecomesAvailable && r.lastObservedOccupied && !occupied) {
            fired = true;
            title = L"No listener observed on " + proto + L" :" + std::to_wstring(r.port);
            body = L"Previously observed listener exited. Bind availability is not guaranteed.";
        } else if (r.event == WatchEventKind::OwnerChanges && r.lastObservedOccupied && occupied) {
            const bool pidChanged = (pid != r.lastPid);
            const bool ctChanged = (r.lastCreationTime != 0 && ct != 0 && ct != r.lastCreationTime);
            if (pidChanged || ctChanged) {
                fired = true;
                title = L"Owner changed on " + proto + L" :" + std::to_wstring(r.port);
                body = (owner.empty() ? L"A new process" : owner) + L" now owns this port (possible PID reuse or restart).";
            }
        }

        // Always advance baseline so quiet mode / disabled notifications stay coherent
        // and cannot trigger stale spam when re-enabled.
        r.lastObservedOccupied = occupied;
        r.lastPid = pid;
        r.lastCreationTime = ct;
        r.lastOwnerName = owner;

        if (fired && !suppressDelivery) {
            const bool cooledDown = (r.lastNotifiedMs == 0) || (nowMs < r.lastNotifiedMs) ||
                                    ((nowMs - r.lastNotifiedMs) >= cooldownMs);
            if (cooledDown) {
                r.lastNotifiedMs = nowMs;
                if (r.oneTime) r.expired = true;
                out.push_back({ r.id, r.port, r.isUdp, r.event, std::move(title), std::move(body), r.expired });
            }
        }
    }
    return out;
}

std::wstring PortWatchManager::Serialize() const {
    std::wstringstream ss;
    ss << L"w1\n";
    for (const auto& r : m_rules) {
        if (r.expired) continue;
        ss << r.port << L"\t" << (r.isUdp ? 1 : 0) << L"\t"
           << static_cast<int>(r.event) << L"\t"
           << (r.oneTime ? 1 : 0) << L"\t"
           << (r.paused ? 1 : 0) << L"\n";
    }
    return ss.str();
}

size_t PortWatchManager::Deserialize(const std::wstring& data) {
    m_rules.clear();
    if (data.empty()) return 0;
    size_t pos = 0;
    bool headerOk = false;
    while (pos <= data.size() && m_rules.size() < kMaxWatches) {
        size_t end = data.find(L'\n', pos);
        if (end == std::wstring::npos) end = data.size();
        std::wstring line = data.substr(pos, end - pos);
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        if (end == data.size()) pos = data.size() + 1;
        else pos = end + 1;
        if (line.empty()) continue;
        if (!headerOk) {
            if (line != L"w1") return 0;
            headerOk = true;
            continue;
        }
        std::vector<std::wstring> cols;
        size_t p = 0;
        while (p <= line.size()) {
            size_t t = line.find(L'\t', p);
            if (t == std::wstring::npos) t = line.size();
            cols.push_back(line.substr(p, t - p));
            if (t == line.size()) break;
            p = t + 1;
        }
        if (cols.size() < 5) continue;
        try {
            const int port = std::stoi(cols[0]);
            const int udp = std::stoi(cols[1]);
            const int ev = std::stoi(cols[2]);
            const int one = std::stoi(cols[3]);
            const int paused = std::stoi(cols[4]);
            if (port < 1 || port > 65535 || ev < 0 || ev > 2) continue;
            const auto id = AddWatch(static_cast<std::uint16_t>(port), udp != 0,
                                     static_cast<WatchEventKind>(ev), one != 0);
            if (id && paused != 0) SetPaused(id, true);
        } catch (...) {
            continue;
        }
    }
    return m_rules.size();
}

} // namespace PortPeekCore
