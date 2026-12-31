#include "core/alias_store.h"
#include "core/process_model.h"
#include "core/endpoint_model.h"
#include "core/json_object.h"

#include <algorithm>
#include <cwctype>

namespace PortPeekCore {

namespace {

constexpr size_t kMaxAliasContent = 64 * 1024;
constexpr size_t kMaxAliasLength = 120;

std::wstring Trim(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::wstring NormalizePath(std::wstring path) {
    std::replace(path.begin(), path.end(), L'/', L'\\');
    while (path.size() > 3 && path.back() == L'\\') path.pop_back();
    return ToLowerCopy(path);
}

bool ParsePortKey(const std::wstring& raw, std::uint16_t& port) {
    const std::wstring t = Trim(raw);
    if (t.empty() || t.size() > 5) return false;
    for (wchar_t c : t) {
        if (!std::iswdigit(c)) return false;
    }
    try {
        long value = std::stol(t);
        if (value <= 0 || value > 65535) return false;
        port = static_cast<std::uint16_t>(value);
        return true;
    } catch (...) {
        return false;
    }
}

bool ValidAliasText(const std::wstring& value) {
    if (value.empty() || value.size() > kMaxAliasLength) return false;
    for (wchar_t c : value) {
        if (c < 0x20 && c != L'\t') return false;
    }
    return true;
}

size_t CountNewlines(const std::wstring& content, size_t offset) {
    return static_cast<size_t>(std::count(content.begin(), content.begin() + std::min(offset, content.size()), L'\n')) + 1;
}

bool ParseJsonAliases(const std::wstring& content, const std::wstring& originPath,
                      AliasSourceKind source, const std::wstring& workspacePath,
                      AliasParseResult& result) {
    result.valid = JsonObjectReader(content).Read([&](std::wstring_view key, std::wstring_view raw) {
        const auto report = [&](const wchar_t* message) {
            if (result.diagnostics.size() < 128) result.diagnostics.push_back({originPath,
                CountNewlines(content, static_cast<size_t>(key.data() - content.data())), message});
        };
        std::uint16_t port = 0;
        if (!ParsePortKey(std::wstring(key), port)) { report(L"Skipped invalid alias port key"); return; }
        if (raw.front() != L'"' || raw.size() > 1024) { report(L"Alias must be a bounded JSON string"); return; }
        std::wstring name;
        for (size_t i = 1; i + 1 < raw.size(); ++i) {
            auto ch = raw[i];
            if (ch == L'\\') {
                ch = raw[++i];
                if (ch == L'u') {
                    std::uint16_t unit = 0;
                    for (int digit = 0; digit < 4; ++digit) {
                        const auto hex = static_cast<wchar_t>(std::towlower(raw[++i]));
                        unit = static_cast<std::uint16_t>(unit * 16 + (hex <= L'9' ? hex - L'0' : hex - L'a' + 10));
                    }
                    ch = static_cast<wchar_t>(unit);
                } else if (ch != L'"' && ch != L'\\' && ch != L'/') {
                    report(L"Alias contains a control character");
                    return;
                }
            }
            name.push_back(ch);
        }
        name = Trim(name);
        if (!ValidAliasText(name)) { report(L"Skipped empty, unsafe or overly long alias"); return; }
        result.entries.push_back({port, std::move(name), source, workspacePath, originPath});
    });
    if (!result.valid) {
        result.entries.clear();
        result.diagnostics.push_back({originPath, 0, L"Malformed alias JSON object"});
    }
    return result.valid;
}

} // namespace

bool WorkspaceScopeMatches(const std::wstring& workspacePath, const std::wstring& projectFolder) {
    if (workspacePath.empty() || projectFolder.empty()) return false;
    const std::wstring ws = NormalizePath(workspacePath);
    const std::wstring project = NormalizePath(projectFolder);
    if (ws == project) return true;
    if (project.rfind(ws, 0) == 0 && project.size() > ws.size() && project[ws.size()] == L'\\') return true;
    return false;
}

AliasParseResult ParseAliasConfig(const std::wstring& content,
                                  const std::wstring& originPath,
                                  AliasSourceKind source,
                                  const std::wstring& workspacePath) {
    AliasParseResult result;
    if (content.empty()) {
        result.valid = false;
        result.diagnostics.push_back({ originPath, 1, L"Alias configuration is empty" });
        return result;
    }
    if (content.size() > kMaxAliasContent) {
        result.valid = false;
        result.diagnostics.push_back({ originPath, 1, L"Alias configuration exceeds 64 KiB bound" });
        return result;
    }
    const size_t first = content.find_first_not_of(L" \t\r\n");
    if (first != std::wstring::npos && content[first] == L'{') {
        result.formatJson = true;
        ParseJsonAliases(content, originPath, source, workspacePath, result);
        return result;
    }

    size_t start = 0;
    size_t lineNumber = 0;
    while (start <= content.size()) {
        ++lineNumber;
        size_t end = content.find_first_of(L"\r\n", start);
        if (end == std::wstring::npos) end = content.size();
        std::wstring line = Trim(content.substr(start, end - start));
        if (!line.empty() && line[0] != L'#' && line[0] != L';') {
            if (line.front() == L'[') {
                result.diagnostics.push_back({ originPath, lineNumber,
                    L"Skipped unsupported INI section header in alias config" });
            } else {
                const size_t eq = line.find(L'=');
                if (eq == std::wstring::npos) {
                    result.diagnostics.push_back({ originPath, lineNumber,
                        L"Skipped malformed alias line (expected port=name)" });
                } else {
                    const std::wstring key = line.substr(0, eq);
                    const std::wstring value = Trim(line.substr(eq + 1));
                    std::uint16_t port = 0;
                    if (!ParsePortKey(key, port)) {
                        result.diagnostics.push_back({ originPath, lineNumber,
                            L"Skipped invalid alias port '" + Trim(key) + L"'" });
                    } else if (!ValidAliasText(value)) {
                        result.diagnostics.push_back({ originPath, lineNumber,
                            L"Skipped empty or overly long alias for port " + std::to_wstring(port) });
                    } else {
                        result.entries.push_back({ port, value, source, workspacePath, originPath });
                    }
                }
            }
        }
        if (end == content.size()) break;
        start = end + 1;
        if (content[end] == L'\r' && start < content.size() && content[start] == L'\n') ++start;
    }
    result.valid = true;
    return result;
}

void AliasCatalog::Clear() {
    m_examples.clear();
    m_user.clear();
    m_workspace.clear();
}

void AliasCatalog::AddExamples() {
    m_examples = {
        { 5432, L"Main PostgreSQL Database", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 3306, L"MySQL / MariaDB Server", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 6379, L"Redis Key-Value Cache", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 27017, L"MongoDB Daemon", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 11434, L"Ollama LLM", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 8080, L"Spring Boot / Tomcat", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 9090, L"Prometheus Metrics", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 8501, L"Streamlit Data App", AliasSourceKind::ExampleDefault, L"", L"built-in example" },
        { 7860, L"Gradio ML Web UI", AliasSourceKind::ExampleDefault, L"", L"built-in example" }
    };
}

void AliasCatalog::ReplaceSource(AliasSourceKind source, const std::wstring& workspacePath,
                                 const std::vector<AliasEntry>& entries) {
    if (source == AliasSourceKind::ExampleDefault) {
        m_examples = entries;
        return;
    }
    if (source == AliasSourceKind::User) {
        m_user = entries;
        return;
    }
    const std::wstring target = NormalizePath(workspacePath);
    m_workspace.erase(std::remove_if(m_workspace.begin(), m_workspace.end(), [&](const AliasEntry& e) {
        return NormalizePath(e.workspacePath) == target;
    }), m_workspace.end());
    for (const auto& entry : entries) {
        AliasEntry scoped = entry;
        scoped.source = AliasSourceKind::Workspace;
        scoped.workspacePath = workspacePath;
        m_workspace.push_back(std::move(scoped));
    }
}

bool AliasCatalog::Resolve(std::uint16_t port,
                           const std::wstring& projectFolder,
                           AliasEntry& outEntry) const {
    if (!projectFolder.empty()) {
        for (auto it = m_workspace.rbegin(); it != m_workspace.rend(); ++it) {
            if (it->port == port && WorkspaceScopeMatches(it->workspacePath, projectFolder)) {
                outEntry = *it;
                return true;
            }
        }
    }
    for (auto it = m_user.rbegin(); it != m_user.rend(); ++it) {
        if (it->port == port) {
            outEntry = *it;
            return true;
        }
    }
    for (auto it = m_examples.rbegin(); it != m_examples.rend(); ++it) {
        if (it->port == port) {
            outEntry = *it;
            return true;
        }
    }
    return false;
}

bool AliasCatalog::ResolveUnscoped(std::uint16_t port, AliasEntry& outEntry) const {
    for (auto it = m_workspace.rbegin(); it != m_workspace.rend(); ++it) {
        if (it->port == port) {
            outEntry = *it;
            return true;
        }
    }
    return Resolve(port, L"", outEntry);
}

std::vector<AliasEntry> AliasCatalog::All() const {
    std::vector<AliasEntry> all = m_examples;
    all.insert(all.end(), m_user.begin(), m_user.end());
    all.insert(all.end(), m_workspace.begin(), m_workspace.end());
    return all;
}

} // namespace PortPeekCore
