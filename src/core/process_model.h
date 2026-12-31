#pragma once

// PortPeek Phase 2 process/listener identity model.
// This file is intentionally free of Win32 and UI dependencies so stop and
// notification policy can be compiled and tested without a tray window.

#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

// Note: Phase 3 discovery intentionally never stores a raw command line in
// snapshots or UI models. Runtime/framework recognition extracts only bounded
// labels and a project path candidate from the command line in memory.

namespace PortPeekCore {

using Pid = std::uint32_t;
using CreationTime = std::uint64_t; // Windows FILETIME ticks; 0 means unavailable.

inline bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

struct ProcessIdentity {
    Pid pid = 0;
    CreationTime creationTime = 0;
    std::wstring imagePath;
    std::wstring name;

    bool HasStableIdentity() const {
        return pid > 4 && creationTime != 0;
    }
};

inline bool SameProcessIdentity(const ProcessIdentity& a, const ProcessIdentity& b) {
    if (a.pid != b.pid || a.creationTime != b.creationTime) return false;
    if (!a.imagePath.empty() && !b.imagePath.empty() &&
        !EqualsIgnoreCase(a.imagePath, b.imagePath)) {
        return false;
    }
    if (!a.name.empty() && !b.name.empty() &&
        !EqualsIgnoreCase(a.name, b.name)) {
        return false;
    }
    return true;
}

struct ListenerEndpoint {
    std::wstring protocol = L"tcp";
    std::wstring addressFamily;
    std::wstring address;
    std::uint16_t port = 0;
    std::uint32_t scopeId = 0;
};

inline bool SameListenerEndpoint(const ListenerEndpoint& a, const ListenerEndpoint& b) {
    return a.port == b.port &&
           a.scopeId == b.scopeId &&
           EqualsIgnoreCase(a.protocol, b.protocol) &&
           EqualsIgnoreCase(a.addressFamily, b.addressFamily) &&
           EqualsIgnoreCase(a.address, b.address);
}

struct ListenerIdentity {
    ListenerEndpoint endpoint;
    ProcessIdentity owner;
};

} // namespace PortPeekCore
