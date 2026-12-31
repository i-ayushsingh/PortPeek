#include "alias.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <sstream>

namespace AliasManager {

namespace {

constexpr size_t kMaxAliasFileBytes = 64 * 1024;
constexpr size_t kMaxAliasNameLength = 120;

std::mutex g_mutex;
PortPeekCore::AliasCatalog g_catalog;
std::vector<PortPeekCore::AliasDiagnostic> g_diagnostics;
std::wstring g_testUserBaseDir;
bool g_initialized = false;

std::wstring JoinPath(const std::wstring& folder, const std::wstring& name) {
    if (folder.empty()) return name;
    if (folder.back() == L'\\' || folder.back() == L'/') return folder + name;
    return folder + L"\\" + name;
}

std::wstring GetUserBaseDir() {
    if (!g_testUserBaseDir.empty()) return g_testUserBaseDir;
    wchar_t userProfile[MAX_PATH * 4] = { 0 };
    const DWORD profileLength = GetEnvironmentVariableW(
        L"USERPROFILE", userProfile, static_cast<DWORD>(std::size(userProfile)));
    if (profileLength && profileLength < std::size(userProfile)) {
        return std::wstring(userProfile, profileLength);
    }
    return L"";
}

bool ReadTextFileBounded(const std::wstring& path, std::wstring& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string bytes;
    bytes.resize(kMaxAliasFileBytes + 1);
    in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
    const std::streamsize got = in.gcount();
    if (got < 0 || static_cast<size_t>(got) > kMaxAliasFileBytes) return false;
    bytes.resize(static_cast<size_t>(got));
    if (bytes.empty()) {
        out.clear();
        return true;
    }
    size_t offset = 0;
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        offset = 3;
    }
    const char* data = bytes.data() + offset;
    const int len = static_cast<int>(bytes.size() - offset);
    int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, len, nullptr, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (wideLen <= 0) {
        cp = CP_ACP;
        flags = 0;
        wideLen = MultiByteToWideChar(cp, flags, data, len, nullptr, 0);
    }
    if (wideLen <= 0) {
        out.clear();
        return true;
    }
    out.resize(static_cast<size_t>(wideLen));
    MultiByteToWideChar(cp, flags, data, len, &out[0], wideLen);
    return true;
}

std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()),
                        &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring EscapeJsonString(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 4);
    for (wchar_t c : s) {
        if (c == L'\\') out += L"\\\\";
        else if (c == L'"') out += L"\\\"";
        else out.push_back(c);
    }
    return out;
}

std::wstring SerializeAliasesJson(const std::vector<PortPeekCore::AliasEntry>& entries) {
    std::wstringstream ss;
    ss << L"{\n";
    for (size_t i = 0; i < entries.size(); ++i) {
        ss << L"  \"" << entries[i].port << L"\": \"" << EscapeJsonString(entries[i].alias) << L"\"";
        if (i + 1 < entries.size()) ss << L",";
        ss << L"\n";
    }
    ss << L"}\n";
    return ss.str();
}

AliasWriteResult AtomicWriteUtf8(const std::wstring& targetPath, const std::wstring& content) {
    AliasWriteResult res;
    res.targetPath = targetPath;

    const DWORD attrs = GetFileAttributesW(targetPath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
        res.status = AliasWriteStatus::ReadOnlyOrDenied;
        res.message = L"Configuration file is read-only.";
        return res;
    }

    const std::wstring tmpPath = targetPath + L".portpeek.tmp";
    const std::string utf8 = WideToUtf8(content);

    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        res.status = (err == ERROR_ACCESS_DENIED) ? AliasWriteStatus::ReadOnlyOrDenied : AliasWriteStatus::IoError;
        res.message = L"Could not create temporary file for atomic save.";
        return res;
    }

    DWORD written = 0;
    const BOOL wroteOk = utf8.empty() || WriteFile(hFile, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);

    if (!wroteOk || written != utf8.size()) {
        DeleteFileW(tmpPath.c_str());
        res.status = AliasWriteStatus::IoError;
        res.message = L"Failed to write updated alias configuration.";
        return res;
    }

    if (!MoveFileExW(tmpPath.c_str(), targetPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD err = GetLastError();
        DeleteFileW(tmpPath.c_str());
        res.status = (err == ERROR_ACCESS_DENIED) ? AliasWriteStatus::ReadOnlyOrDenied : AliasWriteStatus::IoError;
        res.message = L"Could not replace alias configuration file atomically.";
        return res;
    }

    res.status = AliasWriteStatus::Saved;
    res.message = L"Saved atomically.";
    return res;
}

bool ValidateAliasName(const std::wstring& name) {
    if (name.empty() || name.size() > kMaxAliasNameLength) return false;
    bool hasNonSpace = false;
    for (wchar_t c : name) {
        if (c < 0x20 && c != L'\t') return false;
        if (!std::iswspace(c)) hasNonSpace = true;
    }
    return hasNonSpace;
}

void LoadFileInto(PortPeekCore::AliasSourceKind source,
                  const std::wstring& workspacePath,
                  const std::wstring& path,
                  std::vector<PortPeekCore::AliasEntry>& outEntries,
                  std::vector<PortPeekCore::AliasDiagnostic>& outDiagnostics) {
    std::wstring content;
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (GetLastError() == ERROR_ACCESS_DENIED) {
            outDiagnostics.push_back({ path, 0, L"Alias file inaccessible" });
        }
        return;
    }
    if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return;
    if (!ReadTextFileBounded(path, content)) {
        outDiagnostics.push_back({ path, 0, L"Could not read alias file within the 64 KiB limit" });
        return;
    }
    PortPeekCore::AliasParseResult parsed =
        PortPeekCore::ParseAliasConfig(content, path, source, workspacePath);
    if (parsed.valid) {
        for (const auto& entry : parsed.entries) outEntries.push_back(entry);
    }
    for (const auto& diagnostic : parsed.diagnostics) {
        if (outDiagnostics.size() >= 128) break;
        outDiagnostics.push_back(diagnostic);
    }
}

void LoadWorkspaceFolderLocked(const std::wstring& folderPath) {
    if (folderPath.empty()) return;
    std::wstring folder = folderPath;
    while (folder.size() > 3 && (folder.back() == L'\\' || folder.back() == L'/')) folder.pop_back();
    std::vector<PortPeekCore::AliasEntry> entries;
    ReadWorkspaceAliases(folder, entries, g_diagnostics);
    g_catalog.ReplaceSource(PortPeekCore::AliasSourceKind::Workspace, folder, entries);
}

void InitializeLocked() {
    if (g_initialized) return;
    g_catalog.Clear();
    g_catalog.AddExamples();

    wchar_t cwd[MAX_PATH * 4] = { 0 };
    const DWORD cwdLength = GetCurrentDirectoryW(static_cast<DWORD>(std::size(cwd)), cwd);
    if (cwdLength && cwdLength < std::size(cwd)) {
        LoadWorkspaceFolderLocked(cwd);
    }

    const std::wstring base = GetUserBaseDir();
    if (!base.empty()) {
        std::vector<PortPeekCore::AliasEntry> entries;
        const std::wstring files[] = { L".portpeek", L".portpeek.json", L".portpeek\\config.json" };
        for (const auto& rel : files) {
            LoadFileInto(PortPeekCore::AliasSourceKind::User, L"",
                         JoinPath(base, rel), entries, g_diagnostics);
        }
        if (!entries.empty()) {
            g_catalog.ReplaceSource(PortPeekCore::AliasSourceKind::User, L"", entries);
        }
    }
    g_initialized = true;
}

AliasWriteResult ModifyPersistentAlias(uint16_t port,
                                       const std::wstring& name,
                                       bool removeMode,
                                       PortPeekCore::AliasSourceKind scope,
                                       const std::wstring& workspaceFolder,
                                       const FileStamp* expectedStamp) {
    AliasWriteResult res;
    if (port == 0) {
        res.status = AliasWriteStatus::InvalidInput;
        res.message = L"Port must be between 1 and 65535.";
        return res;
    }
    if (!removeMode && !ValidateAliasName(name)) {
        res.status = AliasWriteStatus::InvalidInput;
        res.message = L"Alias label cannot be empty, contain control characters, or exceed 120 characters.";
        return res;
    }

    std::wstring targetPath;
    if (scope == PortPeekCore::AliasSourceKind::Workspace) {
        if (workspaceFolder.empty()) {
            res.status = AliasWriteStatus::MissingWorkspace;
            res.message = L"No workspace folder is associated with this service.";
            return res;
        }
        const DWORD dirAttr = GetFileAttributesW(workspaceFolder.c_str());
        if (dirAttr == INVALID_FILE_ATTRIBUTES || !(dirAttr & FILE_ATTRIBUTE_DIRECTORY)) {
            res.status = AliasWriteStatus::MissingWorkspace;
            res.message = L"Workspace folder does not exist or is inaccessible.";
            return res;
        }
        targetPath = GetWorkspaceConfigPath(workspaceFolder);
    } else {
        const std::wstring base = GetUserBaseDir();
        if (base.empty()) {
            res.status = AliasWriteStatus::IoError;
            res.message = L"User profile directory is unavailable.";
            return res;
        }
        targetPath = JoinPath(base, L".portpeek.json");
    }
    res.targetPath = targetPath;

    const FileStamp currentStamp = GetFileStamp(targetPath);
    if (expectedStamp) {
        if (currentStamp.exists != expectedStamp->exists ||
            currentStamp.sizeBytes != expectedStamp->sizeBytes ||
            currentStamp.lastWriteTime != expectedStamp->lastWriteTime) {
            res.status = AliasWriteStatus::ExternalModificationConflict;
            res.message = L"Alias file was modified externally. Reload before saving to avoid overwriting changes.";
            return res;
        }
    }

    std::vector<PortPeekCore::AliasEntry> entries;
    bool writeJson = true;

    if (currentStamp.exists) {
        std::wstring raw;
        if (!ReadTextFileBounded(targetPath, raw)) {
            res.status = AliasWriteStatus::IoError;
            res.message = L"Could not read existing alias file.";
            return res;
        }
        // Refuse destructive rewrite of commented INI files; ask user to edit manually.
        const size_t first = raw.find_first_not_of(L" \t\r\n");
        if (first != std::wstring::npos && raw[first] != L'{') {
            res.status = AliasWriteStatus::ManualEditRequired;
            res.message = L"Existing INI/text alias file may contain comments. Open it for manual editing to preserve formatting.";
            return res;
        }
        auto parsed = PortPeekCore::ParseAliasConfig(raw, targetPath, scope, workspaceFolder);
        if (!parsed.valid || !parsed.diagnostics.empty()) {
            res.status = AliasWriteStatus::ManualEditRequired;
            res.message = L"Existing alias file contains custom or invalid fields. Open it for manual editing to avoid data loss.";
            return res;
        }
        entries = std::move(parsed.entries);
        writeJson = parsed.formatJson || !raw.empty();
    }

    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const PortPeekCore::AliasEntry& e) {
        return e.port == port;
    }), entries.end());

    if (!removeMode) {
        PortPeekCore::AliasEntry ne;
        ne.port = port;
        ne.alias = name;
        ne.source = scope;
        ne.workspacePath = (scope == PortPeekCore::AliasSourceKind::Workspace) ? workspaceFolder : L"";
        ne.originPath = targetPath;
        entries.push_back(std::move(ne));
    }

    std::sort(entries.begin(), entries.end(), [](const PortPeekCore::AliasEntry& a, const PortPeekCore::AliasEntry& b) {
        return a.port < b.port;
    });

    (void)writeJson;
    auto writeRes = AtomicWriteUtf8(targetPath, SerializeAliasesJson(entries));
    if (writeRes.Ok()) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_catalog.Clear();
        g_diagnostics.clear();
        g_initialized = false;
        InitializeLocked();
        if (scope == PortPeekCore::AliasSourceKind::Workspace && !workspaceFolder.empty()) {
            LoadWorkspaceFolderLocked(workspaceFolder);
        }
    }
    return writeRes;
}

} // namespace

void ReadWorkspaceAliases(const std::wstring& folder, std::vector<PortPeekCore::AliasEntry>& entries,
                          std::vector<PortPeekCore::AliasDiagnostic>& diagnostics) {
    for (const auto* name : { L".portpeek.ini", L".portpeek", L"portpeek.json" }) {
        LoadFileInto(PortPeekCore::AliasSourceKind::Workspace, folder, JoinPath(folder, name), entries, diagnostics);
    }
}

void LoadAliasesFromFolder(const std::wstring& folderPath) {
    if (folderPath.empty()) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    LoadWorkspaceFolderLocked(folderPath);
}

void Initialize() {
    std::lock_guard<std::mutex> lock(g_mutex);
    InitializeLocked();
}

void Reload() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_catalog.Clear();
    g_diagnostics.clear();
    g_initialized = false;
    InitializeLocked();
}

std::wstring GetAliasForPort(uint16_t port) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    PortPeekCore::AliasEntry entry;
    if (g_catalog.ResolveUnscoped(port, entry)) return entry.alias;
    return L"";
}

bool ResolveAliasForPort(uint16_t port,
                         const std::wstring& projectFolder,
                         PortPeekCore::AliasEntry& outEntry) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    return g_catalog.Resolve(port, projectFolder, outEntry);
}

std::vector<PortPeekCore::AliasDiagnostic> GetAliasDiagnostics() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    return g_diagnostics;
}

std::vector<PortPeekCore::AliasEntry> GetAliasEntries() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    return g_catalog.All();
}

std::wstring GetUserConfigPath() {
    const std::wstring base = GetUserBaseDir();
    if (base.empty()) return L"";
    const std::wstring preferred = JoinPath(base, L".portpeek.json");
    return preferred;
}

std::wstring GetWorkspaceConfigPath(const std::wstring& workspaceFolder) {
    if (workspaceFolder.empty()) return L"";
    for (const auto* name : { L"portpeek.json", L".portpeek", L".portpeek.ini" }) {
        const std::wstring candidate = JoinPath(workspaceFolder, name);
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return candidate;
        }
    }
    return JoinPath(workspaceFolder, L"portpeek.json");
}

FileStamp GetFileStamp(const std::wstring& path) {
    FileStamp st;
    if (path.empty()) return st;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return st;
    }
    st.exists = true;
    st.sizeBytes = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    st.lastWriteTime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                       data.ftLastWriteTime.dwLowDateTime;
    return st;
}

AliasWriteResult SaveAliasPersistent(uint16_t port,
                                     const std::wstring& name,
                                     PortPeekCore::AliasSourceKind scope,
                                     const std::wstring& workspaceFolder,
                                     const FileStamp* expectedStamp) {
    return ModifyPersistentAlias(port, name, false, scope, workspaceFolder, expectedStamp);
}

AliasWriteResult RemoveAliasPersistent(uint16_t port,
                                       PortPeekCore::AliasSourceKind scope,
                                       const std::wstring& workspaceFolder,
                                       const FileStamp* expectedStamp) {
    return ModifyPersistentAlias(port, L"", true, scope, workspaceFolder, expectedStamp);
}

void SetAlias(uint16_t port, const std::wstring& name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    std::vector<PortPeekCore::AliasEntry> user;
    for (auto entry : g_catalog.All()) {
        if (entry.source == PortPeekCore::AliasSourceKind::User && entry.port != port) {
            user.push_back(std::move(entry));
        }
    }
    if (!name.empty()) {
        PortPeekCore::AliasEntry entry;
        entry.port = port;
        entry.alias = name;
        entry.source = PortPeekCore::AliasSourceKind::User;
        entry.originPath = L"in-memory";
        user.push_back(std::move(entry));
    }
    g_catalog.ReplaceSource(PortPeekCore::AliasSourceKind::User, L"", user);
}

std::unordered_map<uint16_t, std::wstring> GetAllAliases() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) InitializeLocked();
    std::unordered_map<uint16_t, std::wstring> result;
    for (const auto& entry : g_catalog.All()) {
        result[entry.port] = entry.alias;
    }
    return result;
}

void SetUserBaseDirForTesting(const std::wstring& dir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_testUserBaseDir = dir;
    g_catalog.Clear();
    g_diagnostics.clear();
    g_initialized = false;
}

} // namespace AliasManager
