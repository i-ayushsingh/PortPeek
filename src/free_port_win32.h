#pragma once

#include "core/free_port.h"
#include "core/editor_integration.h"

namespace PortPeekPlatform {

class Win32LocalPortBindChecker : public PortPeekCore::ILocalPortBindChecker {
public:
    PortPeekCore::PortAvailability CheckTcpBind(const std::wstring& bindingAddress, std::uint16_t port) override;
};

// Discovers installed supported editors (VS Code, Cursor, Antigravity, Visual Studio, Zed).
std::vector<PortPeekCore::EditorCandidate> DiscoverInstalledEditors();

// Safely launches an editor with a validated workspace directory.
bool LaunchEditorWithWorkspace(const std::wstring& editorExe, const std::wstring& workspaceFolder, std::wstring* outError = nullptr);

// Safely opens an installed terminal (Windows Terminal preferred, PowerShell fallback)
// at the validated workspace directory without running any project scripts.
bool LaunchTerminalAtWorkspace(const std::wstring& workspaceFolder, std::wstring* outError = nullptr);

} // namespace PortPeekPlatform
