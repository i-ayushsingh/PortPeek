#include "core/runtime_detection.h"
#include "core/endpoint_model.h"

#include <algorithm>
#include <cwctype>

namespace PortPeekCore {

namespace {

constexpr size_t kMaxCommandLineChars = 16384;
constexpr size_t kMaxTokens = 256;
constexpr size_t kMaxTokenChars = 1024;
constexpr size_t kMaxPathCandidateChars = 512;
constexpr size_t kMaxScriptNameChars = 128;

std::wstring Lower(const std::wstring& value) {
    return ToLowerCopy(value);
}

bool EndsWith(const std::wstring& value, const std::wstring& suffix) {
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool Contains(const std::wstring& value, const wchar_t* needle) {
    return value.find(needle) != std::wstring::npos;
}

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring TrimBounded(const std::wstring& value, size_t maxChars) {
    if (value.size() <= maxChars) return value;
    return value.substr(0, maxChars);
}

bool LooksLikePath(const std::wstring& token) {
    if (token.empty()) return false;
    if (token.find(L'\\') != std::wstring::npos || token.find(L'/') != std::wstring::npos) return true;
    if (token.size() >= 3 && token[1] == L':' && std::iswalpha(token[0])) return true;
    return false;
}

bool IsRuntimeInstallPath(const std::wstring& lower) {
    static const wchar_t* const kInstallMarkers[] = {
        L"\\node_modules\\", L"/node_modules/",
        L"\\site-packages\\", L"/site-packages/",
        L"\\dist-packages\\", L"/dist-packages/",
        L"\\appdata\\local\\programs\\", L"/appdata/local/programs/",
        L"\\windows\\system32\\", L"/windows/system32/",
        L"\\windows\\syswow64\\", L"/windows/syswow64/",
        L"\\microsoft.net\\", L"/microsoft.net/",
        L"\\dotnet\\shared\\", L"/dotnet/shared/"
    };
    for (const wchar_t* marker : kInstallMarkers) {
        if (lower.find(marker) != std::wstring::npos) return true;
    }
    // Virtualenv Scripts/bin launchers are runtime entry points, not project paths.
    if (lower.find(L"\\scripts\\") != std::wstring::npos || lower.find(L"/scripts/") != std::wstring::npos ||
        lower.find(L"\\venv\\") != std::wstring::npos || lower.find(L"/venv/") != std::wstring::npos ||
        lower.find(L"\\.venv\\") != std::wstring::npos || lower.find(L"/.venv/") != std::wstring::npos) {
        return true;
    }
    return false;
}

std::vector<std::wstring> TokenizeBounded(const std::wstring& input, bool& truncated) {
    std::vector<std::wstring> tokens;
    const size_t limit = input.size() > kMaxCommandLineChars ? kMaxCommandLineChars : input.size();
    truncated = input.size() > kMaxCommandLineChars;
    size_t i = 0;
    while (i < limit && tokens.size() < kMaxTokens) {
        while (i < limit && std::iswspace(input[i])) ++i;
        if (i >= limit) break;
        std::wstring token;
        bool inQuotes = false;
        while (i < limit) {
            wchar_t c = input[i++];
            if (c == L'"') {
                inQuotes = !inQuotes;
                continue;
            }
            if (!inQuotes && std::iswspace(c)) break;
            if (token.size() < kMaxTokenChars) token.push_back(c);
            else truncated = true;
        }
        if (!token.empty()) tokens.push_back(std::move(token));
    }
    if (tokens.size() >= kMaxTokens) truncated = true;
    return tokens;
}

void AddEvidence(RuntimeHints& hints, std::wstring label, DetectionConfidence confidence) {
    if (label.empty()) return;
    for (auto& existing : hints.evidence) {
        if (EqualsIgnoreCase(existing.label, label)) {
            if (static_cast<int>(confidence) < static_cast<int>(existing.confidence)) {
                existing.confidence = confidence;
            }
            return;
        }
    }
    hints.evidence.push_back({ std::move(label), confidence });
}

void AddFramework(RuntimeHints& hints, const std::wstring& framework, DetectionConfidence confidence) {
    if (framework.empty()) return;
    auto it = std::find(hints.frameworks.begin(), hints.frameworks.end(), framework);
    if (it == hints.frameworks.end()) hints.frameworks.push_back(framework);
    AddEvidence(hints, L"framework:" + framework, confidence);
}

void SetRuntime(RuntimeHints& hints, const std::wstring& runtime, const std::wstring& evidence,
                DetectionConfidence confidence) {
    if (hints.runtime.empty()) hints.runtime = runtime;
    AddEvidence(hints, evidence, confidence);
}

void DetectExecutable(RuntimeHints& hints, const std::wstring& lowerName, const std::wstring& lowerImagePath) {
    if (lowerName == L"node.exe" || lowerName == L"node") {
        SetRuntime(hints, L"Node.js", L"executable: node", DetectionConfidence::Confirmed);
    } else if (lowerName == L"bun.exe" || lowerName == L"bun") {
        SetRuntime(hints, L"Bun", L"executable: bun", DetectionConfidence::Confirmed);
    } else if (lowerName == L"deno.exe" || lowerName == L"deno") {
        SetRuntime(hints, L"Deno", L"executable: deno", DetectionConfidence::Confirmed);
    } else if (lowerName == L"python.exe" || lowerName == L"pythonw.exe" ||
               lowerName == L"python3.exe" || lowerName == L"python") {
        SetRuntime(hints, L"Python", L"executable: python", DetectionConfidence::Confirmed);
    } else if (lowerName == L"py.exe" || lowerName == L"py") {
        SetRuntime(hints, L"Python", L"executable: Python launcher (py.exe)", DetectionConfidence::Likely);
    } else if (lowerName == L"dotnet.exe" || lowerName == L"dotnet") {
        SetRuntime(hints, L".NET", L"executable: dotnet", DetectionConfidence::Confirmed);
    } else if (lowerName == L"iisexpress.exe") {
        SetRuntime(hints, L".NET", L"executable: IIS Express", DetectionConfidence::Confirmed);
        AddFramework(hints, L"ASP.NET (IIS)", DetectionConfidence::Likely);
    } else if (lowerName == L"w3wp.exe") {
        SetRuntime(hints, L".NET", L"executable: IIS worker process (w3wp.exe)", DetectionConfidence::Likely);
        AddFramework(hints, L"ASP.NET (IIS)", DetectionConfidence::Likely);
    } else if (lowerName == L"java.exe" || lowerName == L"javaw.exe" || lowerName == L"java") {
        SetRuntime(hints, L"Java", L"executable: java", DetectionConfidence::Confirmed);
    } else if (lowerName == L"php.exe" || lowerName == L"php-cgi.exe" || lowerName == L"php") {
        SetRuntime(hints, L"PHP", L"executable: php", DetectionConfidence::Confirmed);
    } else if (lowerName == L"ruby.exe" || lowerName == L"ruby") {
        SetRuntime(hints, L"Ruby", L"executable: ruby", DetectionConfidence::Confirmed);
    } else if (lowerName == L"rails.exe") {
        SetRuntime(hints, L"Ruby", L"executable: rails", DetectionConfidence::Confirmed);
        AddFramework(hints, L"Ruby on Rails", DetectionConfidence::Confirmed);
    } else if (lowerName == L"go.exe" || lowerName == L"go") {
        SetRuntime(hints, L"Go", L"executable: go", DetectionConfidence::Confirmed);
    } else if (lowerName == L"air.exe") {
        SetRuntime(hints, L"Go", L"executable: Air live-reload", DetectionConfidence::Confirmed);
    } else if (lowerName == L"cargo.exe" || lowerName == L"rustc.exe" || lowerName == L"rust.exe") {
        SetRuntime(hints, L"Rust", L"executable: Cargo/Rust toolchain", DetectionConfidence::Confirmed);
    } else if (lowerName == L"postgres.exe") {
        SetRuntime(hints, L"PostgreSQL", L"executable: postgres.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"mysqld.exe") {
        SetRuntime(hints, L"MySQL", L"executable: mysqld.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"mariadbd.exe") {
        SetRuntime(hints, L"MariaDB", L"executable: mariadbd.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"redis-server.exe") {
        SetRuntime(hints, L"Redis", L"executable: redis-server.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"valkey-server.exe") {
        SetRuntime(hints, L"Valkey", L"executable: valkey-server.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"mongod.exe") {
        SetRuntime(hints, L"MongoDB", L"executable: mongod.exe", DetectionConfidence::Confirmed);
    } else if (lowerName == L"ollama.exe" || lowerName == L"ollama app.exe" ||
               lowerName == L"ollama_llama_server.exe") {
        SetRuntime(hints, L"Ollama", L"executable: " + lowerName, DetectionConfidence::Confirmed);
    } else if (lowerName == L"nginx.exe" || lowerName == L"caddy.exe" ||
               lowerName == L"httpd.exe" || lowerName == L"apache.exe" || lowerName == L"apache2.exe" ||
               lowerName == L"lighttpd.exe") {
        SetRuntime(hints, L"Web server", L"executable: " + lowerName, DetectionConfidence::Confirmed);
        AddFramework(hints, L"Static web server", DetectionConfidence::Confirmed);
    } else if (lowerName == L"code.exe" || lowerName == L"code - insiders.exe" ||
               lowerName.find(L"language_server") != std::wstring::npos ||
               lowerName == L"codelldb.exe") {
        SetRuntime(hints, L"IDE / language server", L"executable: " + lowerName, DetectionConfidence::Likely);
    } else if (lowerName == L"chrome.exe" || lowerName == L"msedge.exe" ||
               lowerName == L"msedgewebview2.exe" || lowerName == L"firefox.exe" ||
               lowerName == L"brave.exe" || lowerName == L"opera.exe") {
        SetRuntime(hints, L"Browser", L"executable: " + lowerName, DetectionConfidence::Confirmed);
    } else if (lowerName == L"docker.exe" || lowerName == L"docker-proxy.exe" ||
               lowerName == L"com.docker.backend.exe") {
        SetRuntime(hints, L"Docker", L"executable: " + lowerName, DetectionConfidence::Likely);
    } else if (lowerName == L"svchost.exe" || lowerName == L"services.exe" ||
               lowerName == L"lsass.exe" || lowerName == L"spoolsv.exe" ||
               lowerName == L"wininit.exe" || lowerName == L"dwm.exe" ||
               lowerName == L"msmpeng.exe" || lowerName == L"searchindexer.exe" ||
               lowerName == L"smss.exe" || lowerName == L"csrss.exe" ||
               lowerName == L"winlogon.exe" || lowerName == L"fontdrvhost.exe" ||
               lowerName == L"sihost.exe" || lowerName == L"taskhostw.exe" ||
               lowerName == L"runtimebroker.exe" || lowerName == L"securityhealthservice.exe" ||
               lowerName == L"securityhealthsystray.exe") {
        SetRuntime(hints, L"Windows system service", L"Windows system executable: " + lowerName,
                   DetectionConfidence::Likely);
    }

    // Build-output path evidence. This avoids claiming a bare compiled binary
    // is a framework while still recognizing common Cargo/Go development trees.
    if (lowerImagePath.find(L"\\target\\debug\\") != std::wstring::npos ||
        lowerImagePath.find(L"\\target\\release\\") != std::wstring::npos ||
        lowerImagePath.find(L"/target/debug/") != std::wstring::npos ||
        lowerImagePath.find(L"/target/release/") != std::wstring::npos) {
        SetRuntime(hints, L"Rust", L"image path under Cargo target directory", DetectionConfidence::Likely);
    }
    if (lowerImagePath.find(L"\\go-build") != std::wstring::npos ||
        lowerImagePath.find(L"/go-build") != std::wstring::npos ||
        lowerImagePath.find(L"\\temp\\go-build") != std::wstring::npos) {
        SetRuntime(hints, L"Go", L"image path under Go build cache", DetectionConfidence::Likely);
    }
}

void SetCandidatePath(RuntimeHints& hints, const std::wstring& token) {
    if (hints.projectPathCandidate.empty()) {
        hints.projectPathCandidate = TrimBounded(token, kMaxPathCandidateChars);
    }
}

void SetScriptName(RuntimeHints& hints, const std::wstring& value) {
    if (hints.scriptName.empty()) hints.scriptName = TrimBounded(value, kMaxScriptNameChars);
}

bool IsScriptLikeToken(const std::wstring& lowerBase) {
    static const wchar_t* const kExts[] = {
        L".js", L".mjs", L".cjs", L".ts", L".py", L".rb", L".php",
        L".go", L".rs", L".jar", L".dll", L".csproj"
    };
    for (const wchar_t* ext : kExts) {
        if (EndsWith(lowerBase, ext)) return true;
    }
    return false;
}

void DetectTokens(RuntimeHints& hints, const std::vector<std::wstring>& tokens) {
    const bool nodeFamily = hints.runtime == L"Node.js" || hints.runtime == L"Bun" || hints.runtime == L"Deno";
    const bool pythonFamily = hints.runtime == L"Python";
    const bool javaFamily = hints.runtime == L"Java";
    const bool dotnetFamily = hints.runtime == L".NET";
    const bool rubyFamily = hints.runtime == L"Ruby";
    const bool phpFamily = hints.runtime == L"PHP";

    for (size_t i = 1; i < tokens.size(); ++i) {
        const std::wstring lower = Lower(tokens[i]);
        const std::wstring base = Lower(BaseName(tokens[i]));

        if (lower == L"--cwd" || lower == L"--dir" || lower == L"--directory" || lower == L"--prefix") {
            if (i + 1 < tokens.size() && LooksLikePath(tokens[i + 1])) {
                hints.workingDirectoryCandidate = TrimBounded(tokens[i + 1], kMaxPathCandidateChars);
            }
            ++i;
            continue;
        }
        if (dotnetFamily && lower == L"--project" && i + 1 < tokens.size()) {
            SetCandidatePath(hints, tokens[i + 1]);
            if (LooksLikePath(tokens[i + 1])) SetScriptName(hints, BaseName(tokens[i + 1]));
            ++i;
            continue;
        }

        // Python module entry points.
        if (pythonFamily && lower == L"-m" && i + 1 < tokens.size()) {
            const std::wstring module = Lower(tokens[i + 1]);
            SetScriptName(hints, tokens[i + 1]);
            if (module == L"http.server") AddFramework(hints, L"Python HTTP Server", DetectionConfidence::Confirmed);
            else if (module == L"uvicorn") AddFramework(hints, L"Uvicorn", DetectionConfidence::Confirmed);
            else if (module == L"gunicorn") AddFramework(hints, L"Gunicorn", DetectionConfidence::Confirmed);
            else if (module == L"flask") AddFramework(hints, L"Flask", DetectionConfidence::Confirmed);
            else if (module == L"django") AddFramework(hints, L"Django", DetectionConfidence::Confirmed);
            else if (module == L"streamlit") AddFramework(hints, L"Streamlit", DetectionConfidence::Confirmed);
            else if (module == L"gradio") AddFramework(hints, L"Gradio", DetectionConfidence::Confirmed);
            ++i;
            continue;
        }

        if (base == L"manage.py") {
            SetScriptName(hints, L"manage.py");
            SetCandidatePath(hints, tokens[i]);
            AddFramework(hints, L"Django", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"django-admin" || base == L"django-admin.exe" || base == L"django-admin.py") {
            AddFramework(hints, L"Django", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"uvicorn" || base == L"uvicorn.exe") {
            AddFramework(hints, L"Uvicorn", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"gunicorn" || base == L"gunicorn.exe") {
            AddFramework(hints, L"Gunicorn", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"flask" || base == L"flask.exe") {
            AddFramework(hints, L"Flask", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"fastapi" || base == L"fastapi.exe") {
            AddFramework(hints, L"FastAPI", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"streamlit" || base == L"streamlit.exe") {
            AddFramework(hints, L"Streamlit", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"gradio" || base == L"gradio.exe") {
            AddFramework(hints, L"Gradio", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"nest" || base == L"nest.js" || base == L"nest.exe" || base == L"nest.cmd") {
            AddFramework(hints, L"NestJS", DetectionConfidence::Confirmed);
            continue;
        }
        if (base == L"ng" || base == L"ng.js" || base == L"ng.cmd") {
            AddFramework(hints, L"Angular", DetectionConfidence::Confirmed);
            continue;
        }

        if (nodeFamily) {
            if (base == L"next" || base == L"next.js" || base == L"next.exe" || base == L"next.cmd" ||
                lower.find(L"next-server") != std::wstring::npos ||
                lower.find(L"\\next\\dist\\") != std::wstring::npos ||
                lower.find(L"/next/dist/") != std::wstring::npos) {
                AddFramework(hints, L"Next.js", DetectionConfidence::Confirmed);
            }
            if (base == L"vite" || base == L"vite.js" || base == L"vite.exe" || base == L"vite.cmd" ||
                lower.find(L"\\vite\\bin\\") != std::wstring::npos ||
                lower.find(L"/vite/bin/") != std::wstring::npos) {
                AddFramework(hints, L"Vite", DetectionConfidence::Confirmed);
            }
            if (base == L"nuxt" || base == L"nuxt.js" || base == L"nuxi" || base == L"nuxi.js" ||
                lower.find(L"\\nuxt\\") != std::wstring::npos || lower.find(L"/nuxt/") != std::wstring::npos) {
                AddFramework(hints, L"Nuxt", DetectionConfidence::Confirmed);
            }
            if (base == L"astro" || base == L"astro.js" || base == L"astro.exe" ||
                lower.find(L"\\astro\\") != std::wstring::npos || lower.find(L"/astro/") != std::wstring::npos) {
                AddFramework(hints, L"Astro", DetectionConfidence::Confirmed);
            }
            if (lower.find(L"@angular/cli") != std::wstring::npos ||
                lower.find(L"@angular\\cli") != std::wstring::npos) {
                AddFramework(hints, L"Angular", DetectionConfidence::Confirmed);
            }
            if (lower.find(L"@sveltejs/kit") != std::wstring::npos ||
                lower.find(L"@sveltejs\\kit") != std::wstring::npos ||
                base == L"svelte-kit" || base == L"svelte-kit.js") {
                AddFramework(hints, L"SvelteKit", DetectionConfidence::Confirmed);
            }
            if (lower.find(L"@nestjs/cli") != std::wstring::npos ||
                lower.find(L"@nestjs\\cli") != std::wstring::npos) {
                AddFramework(hints, L"NestJS", DetectionConfidence::Confirmed);
            }
            if (lower.find(L"\\express\\") != std::wstring::npos || lower.find(L"/express/") != std::wstring::npos) {
                AddFramework(hints, L"Express", DetectionConfidence::Likely);
            }
        }

        if (javaFamily) {
            if (lower.find(L"spring-boot") != std::wstring::npos ||
                lower.find(L"springframework") != std::wstring::npos ||
                lower.find(L"org.springframework") != std::wstring::npos) {
                AddFramework(hints, L"Spring Boot", DetectionConfidence::Likely);
            }
            if (lower == L"-jar" && i + 1 < tokens.size()) {
                const std::wstring jar = Lower(tokens[i + 1]);
                if (!IsRuntimeInstallPath(jar)) {
                    SetScriptName(hints, BaseName(tokens[i + 1]));
                    SetCandidatePath(hints, tokens[i + 1]);
                }
                ++i;
                continue;
            }
        }

        if (dotnetFamily) {
            if (lower.find(L"microsoft.aspnetcore") != std::wstring::npos ||
                lower.find(L"aspnetcore") != std::wstring::npos) {
                AddFramework(hints, L"ASP.NET Core", DetectionConfidence::Confirmed);
            }
        }

        if (phpFamily && lower == L"-s") {
            AddFramework(hints, L"PHP development server", DetectionConfidence::Confirmed);
            continue;
        }
        if (rubyFamily) {
            if (base == L"rails" || base == L"rails.exe" || lower == L"server" && hints.frameworks.size() > 0) {
                AddFramework(hints, L"Ruby on Rails", DetectionConfidence::Confirmed);
                continue;
            }
        }

        if (LooksLikePath(tokens[i])) {
            const std::wstring lowerFull = Lower(tokens[i]);
            if (IsRuntimeInstallPath(lowerFull)) continue;
            if (IsScriptLikeToken(base)) {
                SetScriptName(hints, BaseName(tokens[i]));
                SetCandidatePath(hints, tokens[i]);
            } else if (!EndsWith(lower, L".exe") && hints.projectPathCandidate.empty()) {
                SetCandidatePath(hints, tokens[i]);
            }
            continue;
        }

        // Relative script/file token such as "app.py" or "server.js".
        if (IsScriptLikeToken(base)) {
            SetScriptName(hints, BaseName(tokens[i]));
            SetCandidatePath(hints, tokens[i]);
            continue;
        }
        if (hints.projectPathCandidate.empty() && !lower.empty() && lower[0] != L'-' &&
            tokens[i].find(L':') == std::wstring::npos && IsScriptLikeToken(lower)) {
            SetCandidatePath(hints, tokens[i]);
        }
    }
}

} // namespace

RuntimeHints ExtractRuntimeHints(const std::wstring& commandLine,
                                 const std::wstring& processName,
                                 const std::wstring& imagePath) {
    RuntimeHints hints;
    bool truncated = false;
    std::vector<std::wstring> tokens = commandLine.empty()
        ? std::vector<std::wstring>{}
        : TokenizeBounded(commandLine, truncated);

    std::wstring nameSource = processName;
    if (nameSource.empty() && !tokens.empty()) nameSource = BaseName(tokens[0]);
    const std::wstring lowerName = Lower(nameSource);
    const std::wstring lowerImagePath = Lower(imagePath);
    DetectExecutable(hints, lowerName, lowerImagePath);

    if (commandLine.empty() && imagePath.empty()) return hints;
    hints.hasCommandLine = !commandLine.empty();
    hints.commandLineTruncated = truncated;

    if (!commandLine.empty()) {
        // Some process names are generic launchers (npm/npx/yarn/pnpm).
        if (hints.runtime.empty() && !tokens.empty()) {
            const std::wstring first = Lower(BaseName(tokens[0]));
            if (first == L"npm.cmd" || first == L"npm.exe" || first == L"npm" ||
                first == L"npx.cmd" || first == L"npx.exe" || first == L"npx" ||
                first == L"pnpm.cmd" || first == L"pnpm.exe" || first == L"pnpm" ||
                first == L"yarn.cmd" || first == L"yarn.exe" || first == L"yarn") {
                SetRuntime(hints, L"Node.js", L"Node package manager launcher", DetectionConfidence::Confirmed);
            }
        }
        DetectTokens(hints, tokens);
    }
    return hints;
}

DetectionConfidence FrameworkEvidenceConfidence(const RuntimeHints& hints,
                                                const std::wstring& framework) {
    DetectionConfidence best = DetectionConfidence::Unknown;
    const std::wstring label = L"framework:" + framework;
    for (const auto& ev : hints.evidence) {
        if (EqualsIgnoreCase(ev.label, label)) {
            if (static_cast<int>(ev.confidence) < static_cast<int>(best)) best = ev.confidence;
        }
    }
    return best;
}

std::vector<std::wstring> FrameworksFromDependencyName(const std::wstring& dependencyName) {
    const std::wstring lower = Lower(dependencyName);
    std::vector<std::wstring> result;
    if (lower == L"next") result.push_back(L"Next.js");
    else if (lower == L"vite") result.push_back(L"Vite");
    else if (lower == L"nuxt" || lower == L"nuxt3") result.push_back(L"Nuxt");
    else if (lower == L"astro") result.push_back(L"Astro");
    else if (lower == L"@angular/core" || lower == L"@angular/cli") result.push_back(L"Angular");
    else if (lower == L"@sveltejs/kit") result.push_back(L"SvelteKit");
    else if (lower == L"express") result.push_back(L"Express");
    else if (lower == L"@nestjs/core" || lower == L"@nestjs/cli") result.push_back(L"NestJS");
    else if (lower == L"fastapi") result.push_back(L"FastAPI");
    else if (lower == L"flask") result.push_back(L"Flask");
    else if (lower == L"django") result.push_back(L"Django");
    else if (lower == L"uvicorn") result.push_back(L"Uvicorn");
    else if (lower == L"streamlit") result.push_back(L"Streamlit");
    else if (lower == L"gradio") result.push_back(L"Gradio");
    return result;
}

} // namespace PortPeekCore
