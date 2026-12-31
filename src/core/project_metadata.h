#pragma once

// Bounded, pure project metadata parsers and workspace resolver.
// No directory is ever scanned recursively and no project script is executed.

#include "core/process_model.h"
#include <cstdint>
#include <string>
#include <vector>

namespace PortPeekCore {

enum class MetadataStatus {
    Available,
    Missing,
    Invalid,
    TooLarge,
    PermissionDenied
};

inline const wchar_t* MetadataStatusLabel(MetadataStatus status) {
    switch (status) {
    case MetadataStatus::Available: return L"Available";
    case MetadataStatus::Invalid: return L"Invalid";
    case MetadataStatus::TooLarge: return L"TooLarge";
    case MetadataStatus::PermissionDenied: return L"PermissionDenied";
    default: return L"Missing";
    }
}

struct ProjectMetadata {
    std::wstring projectName;
    std::wstring manifestPath;
    std::wstring manifestKind;       // package.json / pyproject.toml / Cargo.toml / csproj
    std::vector<std::wstring> frameworks; // recognized dependencies/metadata markers
    std::vector<std::wstring> diagnostics;
    MetadataStatus status = MetadataStatus::Missing;
    bool nameObserved = false;
};

struct ProjectResolution {
    std::wstring projectName;
    std::wstring projectFolder;
    std::wstring manifestPath;
    std::wstring manifestKind;
    std::vector<std::wstring> frameworks;
    std::vector<std::wstring> diagnostics;
    MetadataStatus status = MetadataStatus::Missing;
    bool fromWorkspaceMetadata = false;
    // True only when the folder was supplied by a verified source (process
    // working directory or an absolute observed/project path), never guessed
    // from a bare relative token. Workspace-scoped aliases require this.
    bool folderVerified = false;
};

class IProjectFileReader {
public:
    virtual ~IProjectFileReader() = default;
    // Reads at most maxBytes; returns false and sets status on failure.
    virtual bool ReadFileBounded(const std::wstring& path,
                                 size_t maxBytes,
                                 std::wstring& outContent,
                                 MetadataStatus& outStatus) = 0;
};

ProjectMetadata ParsePackageJson(const std::wstring& content, const std::wstring& manifestPath);
ProjectMetadata ParsePyprojectToml(const std::wstring& content, const std::wstring& manifestPath);
ProjectMetadata ParseCargoToml(const std::wstring& content, const std::wstring& manifestPath);
ProjectMetadata ParseCsprojMetadata(const std::wstring& content, const std::wstring& manifestPath);

// Walks from a known project directory upward (bounded by maxAncestors, default 4)
// checking only the fixed manifest filenames. Missing manifests do not scan
// sibling repositories. The optional csprojName is supplied by a bounded
// directory adapter when a single project file was observed.
ProjectResolution ResolveProjectMetadata(IProjectFileReader& reader,
                                         const std::wstring& startFolder,
                                         const std::wstring& fallbackName = L"",
                                         const std::wstring& csprojName = L"",
                                         int maxAncestors = 4);

} // namespace PortPeekCore
