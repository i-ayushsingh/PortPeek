#pragma once

// Pure domain Port Watch engine driven strictly by existing asynchronous
// discovery snapshots (zero independent polling loops, zero destructive actions).

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class WatchEventKind {
    BecomesOccupied  = 0,
    BecomesAvailable = 1,
    OwnerChanges     = 2
};

inline const wchar_t* WatchEventLabel(WatchEventKind e) {
    switch (e) {
    case WatchEventKind::BecomesOccupied:  return L"Notify when occupied";
    case WatchEventKind::BecomesAvailable: return L"Notify when free";
    case WatchEventKind::OwnerChanges:     return L"Notify when owner changes";
    default:                               return L"Watch event";
    }
}

struct PortWatchRule {
    std::uint64_t id = 0;
    std::uint16_t port = 0;
    bool isUdp = false;
    WatchEventKind event = WatchEventKind::BecomesAvailable;
    bool oneTime = false;
    bool paused = false;
    bool expired = false;

    // Runtime baseline (never serialized as authority across restarts)
    bool hasBaseline = false;
    bool lastObservedOccupied = false;
    std::uint32_t lastPid = 0;
    std::uint64_t lastCreationTime = 0;
    std::wstring lastOwnerName;
    std::uint64_t lastNotifiedMs = 0;
};

struct WatchSnapshotEntry {
    std::uint16_t port = 0;
    bool isUdp = false;
    std::uint32_t pid = 0;
    std::uint64_t creationTime = 0;
    std::wstring ownerName;
};

struct WatchNotification {
    std::uint64_t watchId = 0;
    std::uint16_t port = 0;
    bool isUdp = false;
    WatchEventKind event = WatchEventKind::BecomesAvailable;
    std::wstring title;
    std::wstring body;
    bool expiredAfterFire = false;
};

class PortWatchManager {
public:
    static constexpr size_t kMaxWatches = 32;

    bool HasWatch(std::uint16_t port, bool isUdp, WatchEventKind event) const;
    std::uint64_t AddWatch(std::uint16_t port, bool isUdp, WatchEventKind event, bool oneTime);
    bool RemoveWatch(std::uint64_t id);
    bool SetPaused(std::uint64_t id, bool paused);
    void Clear();

    const std::vector<PortWatchRule>& Rules() const { return m_rules; }

    // Evaluates all watches against a complete snapshot.
    // Ignores partial/failed enumerations completely so missing socket tables
    // never falsely trigger "no listener observed".
    // Suppresses initial-state spam and respects cooldownMs.
    // When suppressDelivery is true (e.g. quiet mode or notifications disabled),
    // baselines are still updated to keep observation state coherent and prevent
    // stale spam when quiet mode ends; one-time watches do NOT silently expire
    // while delivery is suppressed.
    std::vector<WatchNotification> Evaluate(
        const std::vector<WatchSnapshotEntry>& entries,
        bool snapshotPartialOrFailed,
        std::uint64_t nowMs,
        std::uint64_t cooldownMs = 120000,
        bool suppressDelivery = false);

    std::wstring Serialize() const;
    size_t Deserialize(const std::wstring& data);

private:
    std::uint64_t m_nextId = 1;
    std::vector<PortWatchRule> m_rules;
};

} // namespace PortPeekCore
