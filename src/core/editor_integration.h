#pragma once

// Pure domain helpers for safe project/editor/terminal argument handling.
// Never executes project-defined scripts or arbitrary command strings.
// Zero Win32 or UI headers.

#include <string>
#include <vector>

namespace PortPeekCore {

struct EditorCandidate {
    std::wstring id;       // e.g. "vscode", "cursor", "antigravity", "vs", "zed", "custom"
    std::wstring name;     // Friendly label
    std::wstring exePath;  // Full validated path
};

// Validates that a workspace path is absolute, contains no control chars or
// unsafe quotes, and is suitable for opening in an editor or terminal.
// Allows spaces, Unicode characters, parentheses, and normal Windows path chars.
bool IsValidWorkspacePath(const std::wstring& path, std::wstring& outReason);

// Safely quotes a single path argument for CreateProcessW (handles spaces,
// Unicode, parentheses, and trailing backslashes cleanly).
std::wstring QuoteProcessPathArgument(const std::wstring& path);

// Builds safe launch arguments for opening a workspace folder in an editor.
std::wstring BuildEditorArguments(const std::wstring& workspaceFolder);

// Builds safe launch arguments for opening a supported terminal at a folder
// without executing any project scripts.
std::wstring BuildTerminalArguments(const std::wstring& terminalExeName,
                                    const std::wstring& workspaceFolder);

} // namespace PortPeekCore
