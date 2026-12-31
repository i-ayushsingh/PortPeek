#include "core/dev_history.h"

#include <algorithm>
#include <cwctype>
#include <sstream>

namespace PortPeekCore {

namespace {

std::wstring LowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring CleanField(const std::wstring& s, size_t maxLen) {
    std::wstring out;
    out.reserve(std::min(s.size(), maxLen));
    for (wchar_t c : s) {
        if (c == L'\t' || c == L'\n' || c == L'\r' || c < 0x20) continue;
        // Strip query/fragment strings defensively so tokens/params can never leak into history.
        if (c == L'?' || c == L'#') break;
        out.push_back(c);
        if (out.size() >= maxLen) break;
    }
    return out;
}

std::wstring SanitizeFriendlyName(const std::wstring& raw) {
    std::wstring s = CleanField(raw, 80);
    // Strip URL scheme/credentials if accidentally passed as display name.
    const size_t schemePos = s.find(L"://");
    if (schemePos != std::wstring::npos) {
        s = s.substr(schemePos + 3);
        const size_t at = s.find(L'@');
        if (at != std::wstring::npos) s = s.substr(at + 1);
    }
    // Strip filesystem path prefixes — never persist full local directories.
    const size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash + 1 < s.size()) {
        s = s.substr(slash + 1);
    }
    return CleanField(s, 80);
}

std::wstring Fnv1a64Hex(const std::wstring& s) {
    std::uint64_t h = 14695981039346656037ULL;
    for (wchar_t c : s) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    static const wchar_t* kHex = L"0123456789abcdef";
    std::wstring out(16, L'0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<size_t>(i)] = kHex[h & 0xFULL];
        h >>= 4;
    }
    return out;
}

} // namespace

std::wstring DevHistoryStore::MakeOpaqueAssociationKey(const std::wstring& rawKey,
                                                       const std::wstring& friendlyName,
                                                       std::uint16_t port) {
    // If already an opaque key (dev-<16 hex>:<port>), preserve it as-is for round-trip stability.
    if (rawKey.rfind(L"dev-", 0) == 0 && rawKey.find(L':') != std::wstring::npos &&
        rawKey.find(L'\\') == std::wstring::npos && rawKey.find(L'/') == std::wstring::npos) {
        return CleanField(rawKey, 40);
    }
    const std::wstring basis = LowerW(rawKey.empty() ? (friendlyName + L"|" + std::to_wstring(port)) : rawKey);
    return L"dev-" + Fnv1a64Hex(basis) + L":" + std::to_wstring(port);
}

void DevHistoryStore::SetEnabled(bool enabled) {
    m_enabled = enabled;
}

void DevHistoryStore::SetRetention(std::uint32_t maxEntries, std::uint32_t maxAgeDays) {
    m_maxEntries = std::max<std::uint32_t>(5, std::min<std::uint32_t>(100, maxEntries));
    m_maxAgeDays = std::max<std::uint32_t>(1, std::min<std::uint32_t>(90, maxAgeDays));
    if (m_entries.size() > m_maxEntries) {
        m_entries.resize(m_maxEntries);
        m_dirty = true;
    }
}

bool DevHistoryStore::RecordObservation(const std::wstring& associationKey,
                                        const std::wstring& friendlyName,
                                        std::uint16_t port,
                                        const std::wstring& runtimeOrFramework,
                                        std::uint64_t nowUnixSec) {
    if (!m_enabled || port == 0) return false;
    const std::wstring safeName = SanitizeFriendlyName(friendlyName);
    if (safeName.empty()) return false;
    const std::wstring safeKey = MakeOpaqueAssociationKey(associationKey, safeName, port);
    const std::wstring safeRuntime = CleanField(runtimeOrFramework, 48);

    // Check existing entry to coalesce identical observations and avoid continuous writes.
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->associationKey == safeKey || (it->port == port && LowerW(it->friendlyName) == LowerW(safeName))) {
            const bool metaChanged = (it->friendlyName != safeName) ||
                                     (it->runtimeOrFramework != safeRuntime) ||
                                     (it->associationKey != safeKey);
            const bool tsAdvanced = (nowUnixSec > it->lastObservedUnixSec) &&
                                    ((nowUnixSec - it->lastObservedUnixSec) >= kTimestampCoalesceSec);
            if (!metaChanged && !tsAdvanced) {
                return false;
            }
            DevHistoryEntry updated = *it;
            updated.associationKey = safeKey;
            updated.friendlyName = safeName;
            updated.runtimeOrFramework = safeRuntime;
            if (tsAdvanced || updated.lastObservedUnixSec == 0) {
                updated.lastObservedUnixSec = nowUnixSec;
            }
            const bool movedToFront = (it != m_entries.begin()) && (metaChanged || tsAdvanced);
            if (movedToFront) {
                m_entries.erase(it);
                m_entries.insert(m_entries.begin(), std::move(updated));
            } else {
                *it = std::move(updated);
            }
            PruneExpired(nowUnixSec);
            if (m_entries.size() > m_maxEntries) m_entries.resize(m_maxEntries);
            m_dirty = true;
            return true;
        }
    }

    DevHistoryEntry entry;
    entry.associationKey = safeKey;
    entry.friendlyName = safeName;
    entry.port = port;
    entry.runtimeOrFramework = safeRuntime;
    entry.lastObservedUnixSec = nowUnixSec;
    m_entries.insert(m_entries.begin(), std::move(entry));

    PruneExpired(nowUnixSec);
    if (m_entries.size() > m_maxEntries) m_entries.resize(m_maxEntries);
    m_dirty = true;
    return true;
}

void DevHistoryStore::PruneExpired(std::uint64_t nowUnixSec) {
    if (nowUnixSec == 0) return;
    const size_t before = m_entries.size();
    const std::uint64_t maxAgeSec = static_cast<std::uint64_t>(m_maxAgeDays) * 86400ULL;
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [&](const DevHistoryEntry& e) {
        return e.lastObservedUnixSec > 0 && nowUnixSec > e.lastObservedUnixSec &&
               (nowUnixSec - e.lastObservedUnixSec) > maxAgeSec;
    }), m_entries.end());
    if (m_entries.size() != before) m_dirty = true;
}

bool DevHistoryStore::RemoveEntry(const std::wstring& associationKey, std::uint16_t port) {
    const size_t before = m_entries.size();
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [&](const DevHistoryEntry& e) {
        return e.associationKey == associationKey && e.port == port;
    }), m_entries.end());
    if (m_entries.size() < before) { m_dirty = true; return true; }
    return false;
}

void DevHistoryStore::Clear() {
    if (!m_entries.empty()) m_dirty = true;
    m_entries.clear();
}

std::vector<DevHistoryEntry> DevHistoryStore::Search(const std::wstring& query) const {
    if (query.empty()) return m_entries;
    const std::wstring needle = LowerW(query);
    std::vector<DevHistoryEntry> out;
    for (const auto& e : m_entries) {
        const std::wstring hay = LowerW(e.friendlyName + L" " + e.runtimeOrFramework + L" " + std::to_wstring(e.port));
        if (hay.find(needle) != std::wstring::npos) {
            out.push_back(e);
        }
    }
    return out;
}

std::wstring DevHistoryStore::Serialize() const {
    std::wstringstream ss;
    ss << L"h1\n";
    for (const auto& e : m_entries) {
        ss << MakeOpaqueAssociationKey(e.associationKey, e.friendlyName, e.port) << L"\t"
           << SanitizeFriendlyName(e.friendlyName) << L"\t"
           << e.port << L"\t"
           << CleanField(e.runtimeOrFramework, 48) << L"\t"
           << e.lastObservedUnixSec << L"\n";
    }
    return ss.str();
}

size_t DevHistoryStore::Deserialize(const std::wstring& data, std::uint64_t nowUnixSec) {
    m_entries.clear();
    m_dirty = false;
    if (data.empty()) return 0;
    size_t pos = 0;
    bool headerOk = false;
    while (pos <= data.size() && m_entries.size() < m_maxEntries) {
        size_t end = data.find(L'\n', pos);
        if (end == std::wstring::npos) end = data.size();
        std::wstring line = data.substr(pos, end - pos);
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        if (end == data.size()) pos = data.size() + 1;
        else pos = end + 1;
        if (line.empty()) continue;
        if (!headerOk) {
            if (line != L"h1") return 0;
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
            const int port = std::stoi(cols[2]);
            const std::uint64_t ts = std::stoull(cols[4]);
            if (port < 1 || port > 65535) continue;
            DevHistoryEntry e;
            e.friendlyName = SanitizeFriendlyName(cols[1]);
            e.port = static_cast<std::uint16_t>(port);
            e.associationKey = MakeOpaqueAssociationKey(cols[0], e.friendlyName, e.port);
            e.runtimeOrFramework = CleanField(cols[3], 48);
            e.lastObservedUnixSec = ts;
            m_entries.push_back(std::move(e));
        } catch (...) {
            continue;
        }
    }
    PruneExpired(nowUnixSec);
    return m_entries.size();
}

} // namespace PortPeekCore
