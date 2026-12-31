#include "core/probe_cache.h"

#include <algorithm>

namespace PortPeekCore {

namespace {

constexpr wchar_t kKeySeparator = 0x1F; // unit separator, never in paths/keys

bool IsSuccessStatus(ProtocolVerification status) {
    return status == ProtocolVerification::HttpConfirmed ||
           status == ProtocolVerification::HttpsConfirmed;
}

} // namespace

ProbeCache::ProbeCache(size_t maxEntries, uint64_t successTtlMs, uint64_t failureTtlMs)
    : m_maxEntries(maxEntries == 0 ? 1 : maxEntries),
      m_successTtlMs(successTtlMs),
      m_failureTtlMs(failureTtlMs) {}

std::wstring ProbeCache::MakeKey(const std::wstring& serviceKey,
                                 const std::wstring& scheme,
                                 const std::wstring& path) {
    std::wstring key = serviceKey;
    key.push_back(kKeySeparator);
    key += scheme;
    key.push_back(kKeySeparator);
    key += path;
    return key;
}

void ProbeCache::RemoveAt(size_t index) {
    if (index < m_entries.size()) m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
}

bool ProbeCache::Lookup(const std::wstring& key, uint64_t nowUnixMs, HttpProbeResponse& out) {
    for (size_t i = 0; i < m_entries.size(); ++i) {
        Entry& entry = m_entries[i];
        if (entry.key != key) continue;
        const uint64_t age = nowUnixMs >= entry.storedAtUnixMs ? nowUnixMs - entry.storedAtUnixMs : UINT64_MAX;
        if (age > entry.ttlMs) {
            RemoveAt(i);
            return false;
        }
        out = entry.response;
        return true;
    }
    return false;
}

void ProbeCache::Store(const std::wstring& key, const HttpProbeResponse& response, uint64_t nowUnixMs) {
    const uint64_t ttl = IsSuccessStatus(response.status) ? m_successTtlMs : m_failureTtlMs;
    if (ttl == 0) return;
    for (auto& entry : m_entries) {
        if (entry.key == key) {
            entry.response = response;
            entry.storedAtUnixMs = nowUnixMs;
            entry.ttlMs = ttl;
            return;
        }
    }
    if (m_entries.size() >= m_maxEntries) {
        RemoveAt(0);
    }
    Entry entry;
    entry.key = key;
    entry.response = response;
    entry.storedAtUnixMs = nowUnixMs;
    entry.ttlMs = ttl;
    m_entries.push_back(std::move(entry));
}

void ProbeCache::PruneToServices(const std::set<std::wstring>& validServiceKeys) {
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [&](const Entry& entry) {
        const size_t sep = entry.key.find(kKeySeparator);
        const std::wstring serviceKey = sep == std::wstring::npos ? entry.key : entry.key.substr(0, sep);
        return validServiceKeys.find(serviceKey) == validServiceKeys.end();
    }), m_entries.end());
}

void ProbeCache::Clear() {
    m_entries.clear();
}

size_t ProbeCache::Size() const {
    return m_entries.size();
}

} // namespace PortPeekCore
