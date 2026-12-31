#include "core/project_metadata.h"
#include "core/runtime_detection.h"
#include "core/endpoint_model.h"
#include "core/json_object.h"

#include <algorithm>
#include <cwctype>

namespace PortPeekCore {

namespace {

constexpr size_t kMaxManifestBytes = 64 * 1024;

std::wstring Lower(const std::wstring& s) { return ToLowerCopy(s); }

std::wstring Trim(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring ParentFolder(const std::wstring& path) {
    std::wstring p = path;
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    const size_t slash = p.find_last_of(L"\\/");
    if (slash == std::wstring::npos || slash <= 2) return L"";
    return p.substr(0, slash);
}

std::wstring JoinPath(const std::wstring& folder, const std::wstring& name) {
    if (folder.empty()) return name;
    if (folder.back() == L'\\' || folder.back() == L'/') return folder + name;
    return folder + L"\\" + name;
}

bool IsValidProjectName(const std::wstring& value) {
    const std::wstring t = Trim(value);
    if (t.empty() || t.size() > 120) return false;
    for (wchar_t c : t) {
        if (c < 0x20) return false;
    }
    return true;
}

void AddUnique(std::vector<std::wstring>& values, const std::wstring& value) {
    if (value.empty()) return;
    if (std::find(values.begin(), values.end(), value) == values.end()) values.push_back(value);
}

// Minimal bounded JSON string scanner (no comments/extension execution).
bool ParseJsonStringAt(const std::wstring& content, size_t quote, std::wstring& out, size_t& endPos) {
    if (quote >= content.size() || content[quote] != L'"') return false;
    out.clear();
    size_t i = quote + 1;
    while (i < content.size() && i - quote < 2048) {
        wchar_t c = content[i++];
        if (c == L'"') {
            endPos = i;
            return true;
        }
        if (c == L'\\') {
            if (i >= content.size()) return false;
            wchar_t esc = content[i++];
            switch (esc) {
            case L'"': out.push_back(L'"'); break;
            case L'\\': out.push_back(L'\\'); break;
            case L'/': out.push_back(L'/'); break;
            case L'n': out.push_back(L'\n'); break;
            case L't': out.push_back(L'\t'); break;
            default: out.push_back(esc); break;
            }
            continue;
        }
        if (c < 0x20) return false;
        out.push_back(c);
    }
    return false;
}

// Parses a top-level JSON object, extracting "name" and dependency keys.
ProjectMetadata ParsePackageJsonImpl(const std::wstring& content, const std::wstring& manifestPath) {
    ProjectMetadata result;
    result.manifestPath = manifestPath;
    result.manifestKind = L"package.json";
    result.status = MetadataStatus::Invalid;

    const bool valid = content.size() <= kMaxManifestBytes && JsonObjectReader(content).Read([&](auto key, auto value) {
        if (key == L"name") {
            std::wstring name;
            size_t end = 0;
            if (value.size() <= 256 && ParseJsonStringAt(std::wstring(value), 0, name, end) && IsValidProjectName(name)) {
                result.projectName = Trim(name);
                result.nameObserved = true;
            } else {
                result.diagnostics.push_back(L"package.json name is missing or invalid");
            }
        } else if (key == L"dependencies" || key == L"devDependencies" || key == L"peerDependencies") {
            JsonObjectReader(value).Read([&](auto dependency, auto version) {
                if (version.front() != L'"' || dependency.size() > 120) return;
                for (const auto& framework : FrameworksFromDependencyName(std::wstring(dependency))) {
                    AddUnique(result.frameworks, framework);
                }
            });
        }
    });
    if (valid) result.status = MetadataStatus::Available;
    else {
        result.projectName.clear();
        result.nameObserved = false;
        result.frameworks.clear();
        result.diagnostics.push_back(L"package.json is not a valid bounded JSON object");
    }
    return result;
}

ProjectMetadata ParseTomlImpl(const std::wstring& content, const std::wstring& manifestPath,
                              const wchar_t* kind, const wchar_t* targetSection) {
    ProjectMetadata result;
    result.manifestPath = manifestPath;
    result.manifestKind = kind;
    std::wstring section;
    bool sawSection = false;
    size_t invalidLines = 0;
    size_t start = 0;
    while (start < content.size()) {
        size_t end = content.find_first_of(L"\r\n", start);
        if (end == std::wstring::npos) end = content.size();
        std::wstring line = Trim(content.substr(start, end - start));
        start = end;
        while (start < content.size() && (content[start] == L'\r' || content[start] == L'\n')) ++start;
        if (line.empty() || line[0] == L'#') continue;
        if (line.front() == L'[') {
            if (line.find(L']') == std::wstring::npos) {
                ++invalidLines;
                continue;
            }
            section = Lower(Trim(line.substr(1, line.find(L']') - 1)));
            sawSection = true;
            continue;
        }
        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) {
            if (line.find(L'{') != std::wstring::npos || line.find(L'[') != std::wstring::npos) continue;
            ++invalidLines;
            continue;
        }
        if (section == targetSection) {
            const std::wstring key = Lower(Trim(line.substr(0, eq)));
            std::wstring value = Trim(line.substr(eq + 1));
            if (key == L"name") {
                if (value.size() >= 2 && (value.front() == L'"' || value.front() == L'\'')) {
                    const wchar_t quote = value.front();
                    const size_t close = value.find(quote, 1);
                    if (close != std::wstring::npos) {
                        std::wstring name = value.substr(1, close - 1);
                        if (IsValidProjectName(name)) {
                            result.projectName = name;
                            result.nameObserved = true;
                        } else {
                            result.diagnostics.push_back(std::wstring(kind) + L" name is invalid");
                        }
                    } else {
                        result.diagnostics.push_back(std::wstring(kind) + L" name string is unterminated");
                    }
                } else {
                    result.diagnostics.push_back(std::wstring(kind) + L" name must be a quoted string");
                }
            }
        } else if (section == L"dependencies" || section == L"dev-dependencies") {
            const std::wstring dep = Lower(Trim(line.substr(0, eq)));
            if (dep.find(L"fastapi") != std::wstring::npos) AddUnique(result.frameworks, L"FastAPI");
            else if (dep.find(L"flask") != std::wstring::npos) AddUnique(result.frameworks, L"Flask");
            else if (dep.find(L"django") != std::wstring::npos) AddUnique(result.frameworks, L"Django");
            else if (dep.find(L"uvicorn") != std::wstring::npos) AddUnique(result.frameworks, L"Uvicorn");
            else if (dep.find(L"streamlit") != std::wstring::npos) AddUnique(result.frameworks, L"Streamlit");
            else if (dep.find(L"gradio") != std::wstring::npos) AddUnique(result.frameworks, L"Gradio");
            else if (dep.find(L"spring-boot") != std::wstring::npos) AddUnique(result.frameworks, L"Spring Boot");
        }
        if (!sawSection && invalidLines == 0) {
            result.diagnostics.push_back(std::wstring(kind) + L" metadata appears before any section header");
            ++invalidLines;
        }
    }
    if (invalidLines > 0) {
        result.status = MetadataStatus::Invalid;
    } else {
        result.status = MetadataStatus::Available;
        if (!result.nameObserved) result.diagnostics.push_back(std::wstring(kind) + L" has no project name field");
    }
    return result;
}

} // namespace

ProjectMetadata ParsePackageJson(const std::wstring& content, const std::wstring& manifestPath) {
    return ParsePackageJsonImpl(content, manifestPath);
}

ProjectMetadata ParsePyprojectToml(const std::wstring& content, const std::wstring& manifestPath) {
    return ParseTomlImpl(content, manifestPath, L"pyproject.toml", L"project");
}

ProjectMetadata ParseCargoToml(const std::wstring& content, const std::wstring& manifestPath) {
    return ParseTomlImpl(content, manifestPath, L"Cargo.toml", L"package");
}

ProjectMetadata ParseCsprojMetadata(const std::wstring& content, const std::wstring& manifestPath) {
    ProjectMetadata result;
    result.manifestPath = manifestPath;
    result.manifestKind = L"csproj";
    result.status = MetadataStatus::Available;
    if (content.find(L"<Project") == std::wstring::npos) {
        result.status = MetadataStatus::Invalid;
        result.diagnostics.push_back(L"csproj is missing a <Project> element");
        return result;
    }
    if (Lower(content).find(L"microsoft.web.sdk") != std::wstring::npos ||
        Lower(content).find(L"microsoft.aspnetcore") != std::wstring::npos ||
        Lower(content).find(L"sdk=\"microsoft.net.sdk.web\"") != std::wstring::npos) {
        result.frameworks.push_back(L"ASP.NET Core");
    }
    const std::wstring base = BaseName(manifestPath);
    const size_t dot = base.find(L'.');
    result.projectName = dot == std::wstring::npos ? base : base.substr(0, dot);
    if (!IsValidProjectName(result.projectName)) {
        result.projectName.clear();
        result.status = MetadataStatus::Invalid;
        result.diagnostics.push_back(L"csproj file name is invalid");
    } else {
        result.nameObserved = true;
    }
    return result;
}

ProjectResolution ResolveProjectMetadata(IProjectFileReader& reader,
                                         const std::wstring& startFolder,
                                         const std::wstring& fallbackName,
                                         const std::wstring& csprojName,
                                         int maxAncestors) {
    ProjectResolution resolution;
    std::wstring folder = startFolder;
    while (folder.size() > 3 && (folder.back() == L'\\' || folder.back() == L'/')) folder.pop_back();
    if (folder.empty()) {
        resolution.projectName = fallbackName;
        resolution.status = MetadataStatus::Missing;
        return resolution;
    }

    const int depthLimit = std::max(0, std::min(maxAncestors, 8));
    for (int depth = 0; depth <= depthLimit && !folder.empty(); ++depth) {
        struct Candidate {
            std::wstring fileName;
            int kind; // 0 package, 1 pyproject, 2 cargo, 3 csproj
        };
        std::vector<Candidate> candidates = {
            { L"package.json", 0 },
            { L"pyproject.toml", 1 },
            { L"Cargo.toml", 2 }
        };
        if (depth == 0 && !csprojName.empty() && csprojName.find_first_of(L"\\/:") == std::wstring::npos) {
            candidates.insert(candidates.begin(), {csprojName, 3});
        }

        for (const auto& candidate : candidates) {
            const std::wstring path = JoinPath(folder, candidate.fileName);
            std::wstring content;
            MetadataStatus readStatus = MetadataStatus::Missing;
            if (!reader.ReadFileBounded(path, kMaxManifestBytes, content, readStatus)) {
                if (readStatus == MetadataStatus::Invalid || readStatus == MetadataStatus::TooLarge ||
                    readStatus == MetadataStatus::PermissionDenied) {
                    resolution.diagnostics.push_back(L"Could not read " + candidate.fileName +
                                                     L": " + MetadataStatusLabel(readStatus));
                    if (resolution.status == MetadataStatus::Missing) resolution.status = readStatus;
                }
                continue;
            }
            ProjectMetadata parsed;
            if (candidate.kind == 0) parsed = ParsePackageJson(content, path);
            else if (candidate.kind == 1) parsed = ParsePyprojectToml(content, path);
            else if (candidate.kind == 2) parsed = ParseCargoToml(content, path);
            else parsed = ParseCsprojMetadata(content, path);

            for (const auto& d : parsed.diagnostics) AddUnique(resolution.diagnostics, d);
            if (parsed.status == MetadataStatus::Available) {
                resolution.projectFolder = folder;
                resolution.manifestPath = path;
                resolution.manifestKind = parsed.manifestKind;
                resolution.frameworks = parsed.frameworks;
                resolution.status = parsed.status;
                resolution.fromWorkspaceMetadata = true;
                if (parsed.nameObserved) resolution.projectName = parsed.projectName;
                if (resolution.projectName.empty()) {
                    const std::wstring base = BaseName(folder);
                    resolution.projectName = !base.empty() ? base : fallbackName;
                }
                return resolution;
            }
            if (resolution.status == MetadataStatus::Missing) resolution.status = parsed.status;
        }
        folder = ParentFolder(folder);
    }

    resolution.projectFolder = startFolder;
    resolution.projectName = fallbackName.empty() ? BaseName(startFolder) : fallbackName;
    return resolution;
}

} // namespace PortPeekCore
