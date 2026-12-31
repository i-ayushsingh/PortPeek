#pragma once

// Lightweight opt-in local development history (disabled by default).
// Privacy-by-design: never stores command lines, env vars, query URLs,
// auth tokens, public tunnel URLs, or private filesystem paths.
// Zero Win32 or UI headers.

#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

struct DevHistoryEntry {
    std::wstring associationKey;     // Opaque local dedupe key (never contains PID or command line)
    std::wstring friendlyName;       // Project/display name
    std::uint16_t port = 0;
    std::wstring runtimeOrFramework; // e.g. "Vite · Node.js"
    std::uint64_t lastObservedUnixSec = 0;
};

class DevHistoryStore {
public:
    void SetEnabled(bool enabled);
    bool IsEnabled() const { return m_enabled; }

    void SetRetention(std::uint32_t maxEntries, std::uint32_t maxAgeDays);
    std::uint32_t MaxEntries() const { return m_maxEntries; }
    std::uint32_t MaxAgeDays() const { return m_maxAgeDays; }

    // Coalesce repeated timestamp-only writes (default 5 minutes).
    static constexpr std::uint64_t kTimestampCoalesceSec = 300;

    // Converts any raw service/association string (possibly containing paths or query URLs)
    // into an opaque, privacy-safe key suitable for persistent history storage.
    static std::wstring MakeOpaqueAssociationKey(const std::wstring& rawKey,
                                                const std::wstring& friendlyName,
                                                std::uint16_t port);

    // Records an eligible dev service ONLY when enabled. Deduplicates by associationKey/port/name.
    // Returns true ONLY if the serialized history actually changed enough to warrant persistence
    // (new entry, metadata change, pruning, or timestamp advanced >= kTimestampCoalesceSec).
    bool RecordObservation(const std::wstring& associationKey,
                           const std::wstring& friendlyName,
                           std::uint16_t port,
                           const std::wstring& runtimeOrFramework,
                           std::uint64_t nowUnixSec);

    bool IsDirty() const { return m_dirty; }
    void ClearDirty() { m_dirty = false; }

    void PruneExpired(std::uint64_t nowUnixSec);
    bool RemoveEntry(const std::wstring& associationKey, std::uint16_t port);
    void Clear();

    std::vector<DevHistoryEntry> Search(const std::wstring& query) const;
    const std::vector<DevHistoryEntry>& Entries() const { return m_entries; }

    std::wstring Serialize() const;
    size_t Deserialize(const std::wstring& data, std::uint64_t nowUnixSec);

private:
    bool m_enabled = false;
    bool m_dirty = false;
    std::uint32_t m_maxEntries = 20;
    std::uint32_t m_maxAgeDays = 7;
    std::vector<DevHistoryEntry> m_entries;
};

} // namespace PortPeekCore
