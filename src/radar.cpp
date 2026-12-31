#include "radar.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <shellapi.h>
#include <sstream>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "shell32.lib")

namespace ToolchainRadar {

namespace {

std::wstring ToLowerStr(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring TrimStr(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n\"");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n\"");
    return s.substr(first, (last - first + 1));
}

std::wstring ExpandEnv(const std::wstring& raw) {
    if (raw.find(L'%') == std::wstring::npos) return raw;
    DWORD needed = ExpandEnvironmentStringsW(raw.c_str(), nullptr, 0);
    if (needed == 0 || needed > 4096) return raw;
    std::wstring out(needed, L'\0');
    DWORD written = ExpandEnvironmentStringsW(raw.c_str(), &out[0], needed);
    if (written == 0) return raw;
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

std::wstring NormalizeDir(const std::wstring& raw) {
    std::wstring d = TrimStr(ExpandEnv(raw));
    std::replace(d.begin(), d.end(), L'/', L'\\');
    while (d.size() > 3 && d.back() == L'\\') d.pop_back();
    return d;
}

std::vector<std::wstring> SplitPathList(const std::wstring& pathVal) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start < pathVal.size()) {
        size_t end = pathVal.find(L';', start);
        if (end == std::wstring::npos) end = pathVal.size();
        std::wstring part = TrimStr(pathVal.substr(start, end - start));
        if (!part.empty()) out.push_back(part);
        start = end + 1;
    }
    return out;
}

std::wstring ReadRegistryPath(HKEY root, const wchar_t* subKey) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return L"";
    DWORD type = 0;
    DWORD bytes = 0;
    LSTATUS st = RegQueryValueExW(hKey, L"Path", nullptr, &type, nullptr, &bytes);
    if (st != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes == 0 || bytes > 65536) {
        RegCloseKey(hKey);
        return L"";
    }
    std::wstring val(bytes / sizeof(wchar_t), L'\0');
    st = RegQueryValueExW(hKey, L"Path", nullptr, &type, reinterpret_cast<LPBYTE>(&val[0]), &bytes);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS) return L"";
    while (!val.empty() && val.back() == L'\0') val.pop_back();
    return val;
}

bool DirExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY));
}

bool FileExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY));
}

bool IsFixedDrivePath(const std::wstring& path) {
    if (path.size() < 3 || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/')) return false;
    const wchar_t root[] = { path[0], L':', L'\\', L'\0' };
    return GetDriveTypeW(root) == DRIVE_FIXED;
}

std::wstring GetBinaryFileVersion(const std::wstring& filePath) {
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(filePath.c_str(), &dummy);
    if (size == 0 || size > 4 * 1024 * 1024) return L"";

    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(filePath.c_str(), 0, size, data.data())) return L"";

    VS_FIXEDFILEINFO* ffi = nullptr;
    UINT ffiLen = 0;
    if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID*>(&ffi), &ffiLen) && ffi) {
        const int major = HIWORD(ffi->dwFileVersionMS);
        const int minor = LOWORD(ffi->dwFileVersionMS);
        const int build = HIWORD(ffi->dwFileVersionLS);
        if (major > 0 || minor > 0) {
            std::wstring ver = std::to_wstring(major) + L"." + std::to_wstring(minor);
            if (build > 0) ver += L"." + std::to_wstring(build);
            return ver;
        }
    }
    return L"";
}

std::wstring RunCliVersionCommand(const std::wstring& exePath,
                                  const std::wstring& versionFlag,
                                  const std::atomic<bool>* cancelFlag) {
    if (!IsSafeForVersionProbe(exePath)) return L"";

    HANDLE hReadPipe = nullptr;
    HANDLE hWritePipe = nullptr;
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) return L"";
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exePath + L"\" " + versionFlag;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    const BOOL ok = CreateProcessW(
        exePath.c_str(),
        cmdBuf.data(),
        nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW,
        nullptr, nullptr,
        &si, &pi);

    CloseHandle(hWritePipe);
    if (!ok) {
        CloseHandle(hReadPipe);
        return L"";
    }

    std::string output;
    char buffer[512];
    DWORD bytesRead = 0;
    const ULONGLONG startTime = GetTickCount64();

    while (GetTickCount64() - startTime < 350) {
        if (cancelFlag && cancelFlag->load()) break;
        DWORD bytesAvail = 0;
        if (PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &bytesAvail, nullptr) && bytesAvail > 0) {
            const DWORD toRead = (bytesAvail < sizeof(buffer) - 1) ? bytesAvail : static_cast<DWORD>(sizeof(buffer) - 1);
            if (ReadFile(hReadPipe, buffer, toRead, &bytesRead, nullptr) && bytesRead > 0) {
                buffer[bytesRead] = '\0';
                output.append(buffer, bytesRead);
                if (output.size() >= 1024) break;
            }
        }
        DWORD exitCode = 0;
        if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode != STILL_ACTIVE) {
            while (PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &bytesAvail, nullptr) && bytesAvail > 0 && output.size() < 1024) {
                const DWORD toRead = (bytesAvail < sizeof(buffer) - 1) ? bytesAvail : static_cast<DWORD>(sizeof(buffer) - 1);
                if (ReadFile(hReadPipe, buffer, toRead, &bytesRead, nullptr) && bytesRead > 0) {
                    output.append(buffer, bytesRead);
                } else {
                    break;
                }
            }
            break;
        }
        Sleep(15);
    }

    DWORD exitCode = 0;
    if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode == STILL_ACTIVE) {
        TerminateProcess(pi.hProcess, 0);
        WaitForSingleObject(pi.hProcess, 200);
    }
    CloseHandle(hReadPipe);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    if (output.empty()) return L"";
    const size_t lineEnd = output.find_first_of("\r\n");
    if (lineEnd != std::string::npos) output.resize(lineEnd);

    const int wlen = MultiByteToWideChar(CP_UTF8, 0, output.c_str(), static_cast<int>(output.size()), nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring wout(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, output.c_str(), static_cast<int>(output.size()), &wout[0], wlen);

    const std::wstring lower = ToLowerStr(wout);
    const wchar_t* prefixes[] = {
        L"git version ", L"python ", L"docker version ",
        L"node ", L"bun ", L"go version ", L"deno ", L"cargo ", L"php "
    };
    for (const auto* pfx : prefixes) {
        if (lower.rfind(pfx, 0) == 0) {
            wout = wout.substr(wcslen(pfx));
            break;
        }
    }
    return TrimStr(wout);
}

struct ToolSpec {
    const wchar_t* name;
    std::vector<const wchar_t*> binaryNames;
    const wchar_t* versionFlag;
};

const ToolSpec KNOWN_TOOLS[] = {
    { L"Git",          { L"git.exe" },                L"--version" },
    { L"Python",       { L"python.exe", L"python3.exe" }, L"--version" },
    { L"Node.js",      { L"node.exe" },               L"--version" },
    { L"npm",          { L"npm.cmd", L"npm.exe" },    L"--version" },
    { L"Bun",          { L"bun.exe" },                L"--version" },
    { L"Deno",         { L"deno.exe" },               L"--version" },
    { L"Rust (Cargo)", { L"cargo.exe" },              L"--version" },
    { L"Go",           { L"go.exe" },                 L"version" },
    { L"Java",         { L"java.exe" },               L"-version" },
    { L".NET",         { L"dotnet.exe" },             L"--version" },
    { L"PHP",          { L"php.exe" },                L"--version" },
    { L"Docker",       { L"docker.exe" },             L"--version" },
    { L"pnpm",         { L"pnpm.cmd", L"pnpm.exe" },  L"--version" },
    { L"Yarn",         { L"yarn.cmd", L"yarn.exe" },  L"--version" }
};

} // namespace

bool IsWindowsStoreAliasPath(const std::wstring& path) {
    const std::wstring low = ToLowerStr(path);
    return low.find(L"\\microsoft\\windowsapps\\") != std::wstring::npos ||
           low.find(L"\\windowsapps\\") != std::wstring::npos;
}

bool IsPackageOrVersionManagerShim(const std::wstring& path) {
    const std::wstring low = ToLowerStr(path);
    return low.find(L"\\scoop\\shims\\") != std::wstring::npos ||
           low.find(L"\\winget\\links\\") != std::wstring::npos ||
           low.find(L"\\chocolatey\\bin\\") != std::wstring::npos ||
           low.find(L"\\volta\\bin\\") != std::wstring::npos ||
           low.find(L"\\fnm\\") != std::wstring::npos ||
           low.find(L"\\nvm\\") != std::wstring::npos ||
           low.find(L"\\pyenv\\") != std::wstring::npos ||
           low.find(L"\\asdf\\shims\\") != std::wstring::npos ||
           low.find(L"\\mise\\shims\\") != std::wstring::npos;
}

bool IsSafeForVersionProbe(const std::wstring& exePath, const std::wstring& workspaceFolder) {
    if (exePath.size() < 6) return false;
    if (!IsFixedDrivePath(exePath)) return false;
    if (exePath.find(L"..") != std::wstring::npos) return false;
    const std::wstring low = ToLowerStr(exePath);
    if (low.size() < 4 || low.compare(low.size() - 4, 4, L".exe") != 0) return false;
    // Never probe Windows Store execution stubs (they can pop the Microsoft Store!)
    if (IsWindowsStoreAliasPath(exePath)) return false;
    if (!workspaceFolder.empty()) {
        const std::wstring ws = ToLowerStr(NormalizeDir(workspaceFolder));
        if (!ws.empty() && low.rfind(ws, 0) == 0 && (low.size() == ws.size() || low[ws.size()] == L'\\')) {
            return false;
        }
    }
    return true;
}

std::vector<PathEntryInfo> AnalyzePathEntries(
    const std::vector<std::pair<std::wstring, std::wstring>>& rawEntriesWithScope,
    bool checkFilesystem) {
    std::vector<PathEntryInfo> out;
    std::set<std::wstring> seen;

    for (const auto& [raw, scope] : rawEntriesWithScope) {
        const std::wstring norm = NormalizeDir(raw);
        if (norm.empty()) continue;
        const std::wstring key = ToLowerStr(norm);

        PathEntryInfo info;
        info.rawDir = raw;
        info.normalizedDir = norm;
        info.scope = scope;
        info.isDuplicate = !seen.insert(key).second;
        info.exists = checkFilesystem ? DirExists(norm) : true;
        out.push_back(std::move(info));
    }
    return out;
}

RadarScanResult ScanToolchains(bool forceRefresh, bool allowCliProbe,
                               const std::atomic<bool>* cancelFlag) {
    static RadarScanResult cachedResult;
    static ULONGLONG lastScanTime = 0;
    const ULONGLONG now = GetTickCount64();

    if (!forceRefresh && lastScanTime > 0 && (now - lastScanTime < 15000)) {
        return cachedResult;
    }

    RadarScanResult result;
    const std::wstring machinePath = ReadRegistryPath(
        HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment");
    const std::wstring userPath = ReadRegistryPath(HKEY_CURRENT_USER, L"Environment");

    std::vector<std::pair<std::wstring, std::wstring>> combined;
    for (const auto& d : SplitPathList(machinePath)) {
        combined.emplace_back(d, L"Machine PATH");
        ++result.pathDiagnostics.machineEntries;
    }
    for (const auto& d : SplitPathList(userPath)) {
        combined.emplace_back(d, L"User PATH");
        ++result.pathDiagnostics.userEntries;
    }
    if (combined.empty()) {
        const DWORD procLen = GetEnvironmentVariableW(L"PATH", nullptr, 0);
        if (procLen > 0) {
            std::wstring procPath(procLen, L'\0');
            GetEnvironmentVariableW(L"PATH", &procPath[0], procLen);
            while (!procPath.empty() && procPath.back() == L'\0') procPath.pop_back();
            for (const auto& d : SplitPathList(procPath)) {
                combined.emplace_back(d, L"Process PATH");
            }
        }
    }

    auto analyzed = AnalyzePathEntries(combined, true);
    if (analyzed.size() > 160) analyzed.resize(160);

    for (const auto& e : analyzed) {
        if (e.isDuplicate) {
            ++result.pathDiagnostics.duplicateEntries;
            result.pathDiagnostics.duplicateDirs.push_back(e.normalizedDir);
        }
        if (!e.exists) ++result.pathDiagnostics.missingDirs;
    }

    for (const auto& spec : KNOWN_TOOLS) {
        if (cancelFlag && cancelFlag->load()) break;

        ToolchainEntry entry;
        entry.name = spec.name;
        entry.primaryBinary = spec.binaryNames.front();
        std::set<std::wstring> seenFiles;
        std::set<std::wstring> seenDirs;

        for (const auto& pEntry : analyzed) {
            if (!pEntry.exists || !IsFixedDrivePath(pEntry.normalizedDir)) continue;
            for (const auto* bin : spec.binaryNames) {
                const std::wstring fullPath = pEntry.normalizedDir + L"\\" + bin;
                if (FileExists(fullPath)) {
                    const std::wstring lowFile = ToLowerStr(fullPath);
                    if (!seenFiles.insert(lowFile).second) continue;

                    // Don't count python.exe and python3.exe inside the exact same directory as two conflicting installs.
                    const std::wstring lowDir = ToLowerStr(pEntry.normalizedDir);
                    const bool isPrimaryInDir = seenDirs.insert(lowDir).second;
                    if (entry.allPaths.empty()) {
                        entry.pathScope = pEntry.scope;
                    }
                    if (isPrimaryInDir || entry.allPaths.empty()) {
                        entry.allPaths.push_back(fullPath);
                    }
                }
            }
        }

        if (entry.allPaths.empty()) {
            entry.isInstalled = false;
            entry.status = ToolResolutionStatus::NotFound;
            ++result.totalMissing;
            result.tools.push_back(std::move(entry));
            continue;
        }

        entry.isInstalled = true;
        entry.activePath = entry.allPaths.front();
        for (size_t i = 1; i < entry.allPaths.size(); ++i) {
            entry.additionalPaths.push_back(entry.allPaths[i]);
        }

        entry.hasWindowsStoreShim = IsWindowsStoreAliasPath(entry.activePath);
        entry.isPackageManagerShim = IsPackageOrVersionManagerShim(entry.activePath);
        entry.hasMultipleInstalls = (entry.allPaths.size() > 1);

        if (entry.hasWindowsStoreShim && entry.allPaths.size() > 1) {
            entry.hasCollision = true;
            entry.status = ToolResolutionStatus::Shadowed;
            entry.warningMessage = L"Windows Store execution alias shadows another installation later in PATH.";
            ++result.totalCollisions;
        } else if (entry.hasWindowsStoreShim) {
            entry.status = ToolResolutionStatus::StoreAlias;
            entry.warningMessage = L"Resolved to a Windows Store execution alias.";
        } else if (entry.hasMultipleInstalls) {
            entry.status = ToolResolutionStatus::MultipleInstalls;
            entry.warningMessage = std::to_wstring(entry.allPaths.size()) +
                                   L" distinct installations found in PATH. First entry wins; multiple installs are not automatically a conflict.";
            ++result.totalMultipleInstalls;
        } else {
            entry.status = ToolResolutionStatus::Active;
        }

        // Metadata-first passive versioning
        std::wstring ver = GetBinaryFileVersion(entry.activePath);
        if (!ver.empty()) {
            entry.versionSource = L"PE metadata";
        } else if (allowCliProbe && IsSafeForVersionProbe(entry.activePath)) {
            ver = RunCliVersionCommand(entry.activePath, spec.versionFlag, cancelFlag);
            entry.versionSource = ver.empty() ? L"Unverified" : L"CLI probe";
        } else {
            entry.versionSource = L"Unverified";
        }
        entry.activeVersion = ver;

        ++result.totalToolsFound;
        result.tools.push_back(std::move(entry));
    }

    result.scanDurationMs = static_cast<uint64_t>(GetTickCount64() - now);

    if (result.totalCollisions > 0) {
        result.summaryText = std::to_wstring(result.totalCollisions) + L" shadowed toolchain" +
            (result.totalCollisions == 1 ? L"" : L"s") + L" detected";
    } else if (result.totalMultipleInstalls > 0) {
        result.summaryText = std::to_wstring(result.totalToolsFound) + L" tools found \u00B7 " +
            std::to_wstring(result.totalMultipleInstalls) + L" with multiple installs";
    } else {
        result.summaryText = std::to_wstring(result.totalToolsFound) + L" tools found \u00B7 no shadowed aliases";
    }

    if (!cancelFlag || !cancelFlag->load()) {
        cachedResult = result;
        lastScanTime = GetTickCount64();
    }
    return result;
}

std::wstring GenerateAuditMarkdown(const RadarScanResult& scan) {
    std::wstringstream ss;
    ss << L"# PortPeek Toolchain & PATH Audit\n\n";
    ss << L"- **Summary**: " << scan.summaryText << L"\n";
    ss << L"- **Tools found**: " << scan.totalToolsFound << L"\n";
    ss << L"- **Missing**: " << scan.totalMissing << L"\n";
    ss << L"- **Multiple installs**: " << scan.totalMultipleInstalls << L"\n";
    ss << L"- **Shadowed Store aliases**: " << scan.totalCollisions << L"\n";
    ss << L"- **Duplicate PATH entries**: " << scan.pathDiagnostics.duplicateEntries << L"\n";
    ss << L"- **Missing PATH directories**: " << scan.pathDiagnostics.missingDirs << L"\n\n";

    ss << L"| Tool | Status | Version | Active Path | Scope |\n";
    ss << L"| :--- | :--- | :--- | :--- | :--- |\n";

    for (const auto& t : scan.tools) {
        if (!t.isInstalled) {
            ss << L"| " << t.name << L" | Not found | - | - | - |\n";
            continue;
        }
        ss << L"| " << t.name
           << L" | " << ToolStatusLabel(t.status)
           << L" | " << (t.activeVersion.empty() ? L"Unverified" : t.activeVersion)
           << L" | `" << t.activePath << L"`"
           << L" | " << (t.pathScope.empty() ? L"PATH" : t.pathScope) << L" |\n";
        for (const auto& alt : t.additionalPaths) {
            ss << L"| (additional) | Alternate | - | `" << alt << L"` | - |\n";
        }
    }

    ss << L"\n*Environment variables and secret values are intentionally omitted.*\n";
    return ss.str();
}

void OpenEnvironmentVariablesEditor() {
    ShellExecuteW(nullptr, L"open", L"rundll32.exe", L"sysdm.cpl,EditEnvironmentVariables", nullptr, SW_SHOWNORMAL);
}

void RevealInExplorer(const std::wstring& filePath) {
    if (filePath.empty()) return;
    std::wstring param = L"/select,\"" + filePath + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
}

} // namespace ToolchainRadar
