#pragma once

// Bounded in-memory probe cache. Entries are keyed by stable service identity
// (which includes process creation time, so PID reuse never hits old data) plus
// scheme and path. Success and failure outcomes are both cached for bounded
// intervals; explicit user verification can bypass the cache.

#include "core/http_probe.h"

#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <vector>

namespace PortPeekCore {

class ProbeCache {
public:
    explicit ProbeCache(size_t maxEntries = 128,
                        uint64_t successTtlMs = 60000,
                        uint64_t failureTtlMs = 15000);

    // Returns true only for a fresh entry (age <= TTL). Expired entries are
    // removed and treated as a miss. The response keeps its original
    // completedAtUnixMs so callers can show when it was actually measured.
    bool Lookup(const std::wstring& key, uint64_t nowUnixMs, HttpProbeResponse& out);

    void Store(const std::wstring& key, const HttpProbeResponse& response, uint64_t nowUnixMs);

    // Drops entries whose service key is no longer present in the current
    // observation (disappeared/replaced services, PID reuse).
    void PruneToServices(const std::set<std::wstring>& validServiceKeys);

    void Clear();
    size_t Size() const;
    size_t MaxEntries() const { return m_maxEntries; }

    static std::wstring MakeKey(const std::wstring& serviceKey,
                                const std::wstring& scheme,
                                const std::wstring& path);

private:
    struct Entry {
        std::wstring key;
        HttpProbeResponse response;
        uint64_t storedAtUnixMs = 0;
        uint64_t ttlMs = 0;
    };

    void RemoveAt(size_t index);

    size_t m_maxEntries = 128;
    uint64_t m_successTtlMs = 60000;
    uint64_t m_failureTtlMs = 15000;
    std::vector<Entry> m_entries; // bounded LRU-ish: oldest inserted at front
};

} // namespace PortPeekCore
