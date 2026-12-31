#include "core/editor_integration.h"

#include <algorithm>
#include <cwctype>

namespace PortPeekCore {

bool IsValidWorkspacePath(const std::wstring& path, std::wstring& outReason) {
    if (path.size() < 3) {
        outReason = L"No workspace directory is associated with this service.";
        return false;
    }
    for (wchar_t c : path) {
        if (c < 0x20 || c == L'"' || c == L'|' || c == L'&' || c == L';' || c == L'`') {
            outReason = L"Workspace path contains invalid or unsafe characters.";
            return false;
        }
    }
    const bool isDrive = ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
                         path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
    if (!isDrive) {
        outReason = L"Workspace path must be a local absolute Windows directory.";
        return false;
    }
    return true;
}

std::wstring QuoteProcessPathArgument(const std::wstring& path) {
    std::wstring trimmed = path;
    while (trimmed.size() > 3 && (trimmed.back() == L'\\' || trimmed.back() == L'/')) {
        trimmed.pop_back();
    }
    // Avoid trailing backslash escaping the closing quote in MSVC argv parsing.
    if (trimmed.size() == 3 && trimmed[1] == L':' && trimmed[2] == L'\\') {
        return L"\"" + trimmed + L"\\\"";
    }
    return L"\"" + trimmed + L"\"";
}

std::wstring BuildEditorArguments(const std::wstring& workspaceFolder) {
    return QuoteProcessPathArgument(workspaceFolder);
}

std::wstring BuildTerminalArguments(const std::wstring& terminalExeName,
                                    const std::wstring& workspaceFolder) {
    std::wstring low = terminalExeName;
    std::transform(low.begin(), low.end(), low.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    const std::wstring q = QuoteProcessPathArgument(workspaceFolder);
    if (low.find(L"wt.exe") != std::wstring::npos || low == L"wt") {
        return L"-d " + q;
    }
    // PowerShell / cmd use lpCurrentDirectory on CreateProcessW without injecting commands.
    return L"";
}

} // namespace PortPeekCore
