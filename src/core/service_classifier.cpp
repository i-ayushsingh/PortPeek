#include "core/service_classifier.h"

#include <algorithm>

namespace PortPeekCore {

namespace {

void AddCategory(ClassificationResult& result, ServiceCategory category) {
    if (std::find(result.categories.begin(), result.categories.end(), category) == result.categories.end()) {
        result.categories.push_back(category);
    }
}

void AddEvidence(ClassificationResult& result, std::wstring label, DetectionConfidence confidence) {
    if (label.empty()) return;
    for (const auto& existing : result.evidence) {
        if (EqualsIgnoreCase(existing.label, label)) return;
    }
    result.evidence.push_back({ std::move(label), confidence });
}

bool IsNodeRuntime(const std::wstring& runtime) {
    return runtime == L"node.js" || runtime == L"bun" || runtime == L"deno";
}

bool IsPythonRuntime(const std::wstring& runtime) {
    return runtime == L"python";
}

bool IsDotNetRuntime(const std::wstring& runtime) {
    return runtime == L".net";
}

bool IsJavaRuntime(const std::wstring& runtime) {
    return runtime == L"java";
}

bool IsPhpRuntime(const std::wstring& runtime) {
    return runtime == L"php";
}

bool IsRubyRuntime(const std::wstring& runtime) {
    return runtime == L"ruby";
}

// Project manifest frameworks are only relevant to a compatible runtime
// ecosystem. A Node package.json in a monorepo ancestor must never classify an
// unrelated Python/Java process as Next.js.
bool FrameworkEcosystemMatches(const std::wstring& runtime, const std::wstring& framework) {
    const std::wstring fw = ToLowerCopy(framework);
    if (fw == L"next.js" || fw == L"vite" || fw == L"nuxt" || fw == L"astro" ||
        fw == L"angular" || fw == L"sveltekit" || fw == L"express" || fw == L"nestjs") {
        return IsNodeRuntime(runtime);
    }
    if (fw == L"fastapi" || fw == L"uvicorn" || fw == L"gunicorn" || fw == L"flask" ||
        fw == L"django" || fw == L"streamlit" || fw == L"gradio" ||
        fw == L"python http server") {
        return IsPythonRuntime(runtime);
    }
    if (fw == L"asp.net core" || fw == L"asp.net (iis)") return IsDotNetRuntime(runtime);
    if (fw == L"spring boot") return IsJavaRuntime(runtime);
    if (fw == L"php development server") return IsPhpRuntime(runtime);
    if (fw == L"ruby on rails") return IsRubyRuntime(runtime);
    if (fw == L"static web server") return true;
    return true;
}

struct FrameworkMatch {
    std::wstring label;
    bool runtimeHas = false;
    bool projectHas = false;
    DetectionConfidence runtimeConfidence = DetectionConfidence::Unknown;
    DetectionConfidence confidence = DetectionConfidence::Unknown;
};

FrameworkMatch MatchFramework(const ClassificationInput& input, const std::wstring& name, const std::wstring& runtimeLower) {
    FrameworkMatch match;
    match.label = name;
    for (const auto& fw : input.runtime.frameworks) {
        if (EqualsIgnoreCase(fw, name)) {
            match.runtimeHas = true;
            match.runtimeConfidence = FrameworkEvidenceConfidence(input.runtime, fw);
            break;
        }
    }
    if (FrameworkEcosystemMatches(runtimeLower, name)) {
        for (const auto& fw : input.project.frameworks) {
            if (EqualsIgnoreCase(fw, name)) {
                match.projectHas = true;
                break;
            }
        }
    }
    if (match.runtimeHas && match.projectHas) {
        match.confidence = match.runtimeConfidence == DetectionConfidence::Confirmed
            ? DetectionConfidence::Confirmed : DetectionConfidence::Likely;
    } else if (match.runtimeHas) {
        match.confidence = match.runtimeConfidence == DetectionConfidence::Unknown
            ? DetectionConfidence::Likely : match.runtimeConfidence;
    } else if (match.projectHas) {
        match.confidence = DetectionConfidence::Likely;
    }
    return match;
}

FrameworkMatch BestFrameworkMatch(const ClassificationInput& input,
                                  const std::wstring& runtimeLower,
                                  std::initializer_list<const wchar_t*> names) {
    FrameworkMatch best;
    int bestRank = -1;
    for (const wchar_t* name : names) {
        FrameworkMatch candidate = MatchFramework(input, name, runtimeLower);
        if (!candidate.runtimeHas && !candidate.projectHas) continue;
        int confidenceScore = 0;
        if (candidate.confidence == DetectionConfidence::Confirmed) confidenceScore = 30;
        else if (candidate.confidence == DetectionConfidence::Likely) confidenceScore = 20;
        const int rank = confidenceScore +
                         (candidate.runtimeHas ? 3 : 0) +
                         (candidate.projectHas ? 2 : 0);
        if (rank > bestRank) {
            bestRank = rank;
            best = candidate;
        }
    }
    return best;
}

bool IsWeakPortHint(std::uint16_t port) {
    static const std::uint16_t kHints[] = {
        3000, 3001, 4200, 5000, 5173, 5432, 6379, 7860, 8000, 8080, 8443, 8501, 9000, 11434, 27017, 3306
    };
    for (auto p : kHints) if (p == port) return true;
    return false;
}

} // namespace

ClassificationResult ClassifyService(const ClassificationInput& input) {
    ClassificationResult result;
    result.runtimeLabel = input.runtime.runtime;
    if (!input.runtime.frameworks.empty()) result.frameworkLabel = input.runtime.frameworks.front();

    for (const auto& ev : input.runtime.evidence) AddEvidence(result, ev.label, ev.confidence);
    if (input.project.fromWorkspaceMetadata) {
        AddEvidence(result, L"project metadata: " + input.project.manifestKind, DetectionConfidence::Confirmed);
    }
    if (input.hasAlias && input.alias.source != AliasSourceKind::ExampleDefault) {
        AddEvidence(result, L"explicit alias (" + std::wstring(AliasSourceLabel(input.alias.source)) + L")",
                    input.alias.source == AliasSourceKind::Workspace ? DetectionConfidence::Confirmed
                                                                     : DetectionConfidence::Likely);
    }

    const std::wstring runtime = ToLowerCopy(input.runtime.runtime);
    const bool tcp = input.transport == TransportProtocol::Tcp;
    const bool accessible = input.processAccessible && input.process.HasStableIdentity();

    auto markWeb = [&](ServiceCategory primary, bool dev, DetectionConfidence confidence) {
        result.primary = primary;
        AddCategory(result, primary);
        result.confidence = confidence;
        result.webCapable = tcp;
        result.devServer = tcp && dev;
        result.httpProbeEligible = tcp;
    };

    if (input.process.pid == 0 || input.process.pid == 4 || runtime == L"windows system service") {
        AddCategory(result, ServiceCategory::WindowsSystemService);
        result.primary = ServiceCategory::WindowsSystemService;
        result.confidence = runtime == L"windows system service" ? DetectionConfidence::Likely
                                                                  : DetectionConfidence::Unknown;
    } else if (runtime == L"browser") {
        AddCategory(result, ServiceCategory::BrowserHelper);
        result.primary = ServiceCategory::BrowserHelper;
        result.confidence = DetectionConfidence::Confirmed;
    } else if (runtime == L"ide / language server") {
        AddCategory(result, ServiceCategory::IdeOrLanguageServer);
        result.primary = ServiceCategory::IdeOrLanguageServer;
        result.confidence = DetectionConfidence::Likely;
    } else if (runtime == L"postgresql" || runtime == L"mysql" || runtime == L"mariadb" ||
               runtime == L"mongodb") {
        AddCategory(result, ServiceCategory::Database);
        result.primary = ServiceCategory::Database;
        result.confidence = DetectionConfidence::Confirmed;
    } else if (runtime == L"redis" || runtime == L"valkey") {
        AddCategory(result, ServiceCategory::CacheOrMessageBroker);
        result.primary = ServiceCategory::CacheOrMessageBroker;
        result.confidence = DetectionConfidence::Confirmed;
    } else if (runtime == L"ollama") {
        AddCategory(result, ServiceCategory::LocalAiService);
        AddCategory(result, ServiceCategory::ApiServer);
        markWeb(ServiceCategory::LocalAiService, true, DetectionConfidence::Confirmed);
        result.frameworkLabel = result.frameworkLabel.empty() ? L"Ollama API" : result.frameworkLabel;
    } else if (runtime == L"docker") {
        AddCategory(result, ServiceCategory::DevelopmentUtility);
        result.primary = ServiceCategory::DevelopmentUtility;
        result.confidence = DetectionConfidence::Likely;
    } else if (!accessible && runtime.empty()) {
        AddCategory(result, ServiceCategory::UnknownService);
        result.primary = ServiceCategory::UnknownService;
        result.confidence = DetectionConfidence::Unknown;
    } else {
        // Framework/front-end development servers.
        FrameworkMatch frontend = BestFrameworkMatch(input, runtime,
            { L"Next.js", L"Vite", L"Nuxt", L"Astro", L"Angular", L"SvelteKit" });
        // API / application servers.
        FrameworkMatch api = BestFrameworkMatch(input, runtime,
            { L"FastAPI", L"Uvicorn", L"Gunicorn", L"Flask", L"Django",
              L"Express", L"NestJS", L"ASP.NET Core", L"ASP.NET (IIS)",
              L"Spring Boot", L"PHP development server", L"Ruby on Rails" });
        FrameworkMatch ui = BestFrameworkMatch(input, runtime, { L"Streamlit", L"Gradio" });
        FrameworkMatch pythonHttp = BestFrameworkMatch(input, runtime, { L"Python HTTP Server" });
        FrameworkMatch staticServer = BestFrameworkMatch(input, runtime, { L"Static web server" });

        if (frontend.confidence != DetectionConfidence::Unknown) {
            markWeb(ServiceCategory::WebDevServer, true, frontend.confidence);
            result.frameworkLabel = frontend.label;
            AddEvidence(result, L"development web framework evidence", frontend.confidence);
        } else if (api.confidence != DetectionConfidence::Unknown) {
            const bool isAspNet = api.label == L"ASP.NET Core" || api.label == L"ASP.NET (IIS)";
            const bool isSpring = api.label == L"Spring Boot";
            markWeb(isAspNet || isSpring ? ServiceCategory::WebDevServer : ServiceCategory::ApiServer,
                    true, api.confidence);
            if (isAspNet) AddCategory(result, ServiceCategory::ApiServer);
            if (isSpring) AddCategory(result, ServiceCategory::ApiServer);
            result.frameworkLabel = api.label;
            AddEvidence(result, L"API/server framework evidence", api.confidence);
        } else if (ui.confidence != DetectionConfidence::Unknown) {
            const bool gradio = ui.label == L"Gradio";
            markWeb(gradio ? ServiceCategory::LocalAiService : ServiceCategory::WebDevServer, true, ui.confidence);
            if (gradio) AddCategory(result, ServiceCategory::WebDevServer);
            result.frameworkLabel = gradio ? L"Gradio" : L"Streamlit";
            AddEvidence(result, L"local data-app framework evidence", ui.confidence);
        } else if (pythonHttp.confidence != DetectionConfidence::Unknown) {
            markWeb(ServiceCategory::StaticFileServer, true, pythonHttp.confidence);
            result.frameworkLabel = L"Python HTTP Server";
        } else if (staticServer.confidence != DetectionConfidence::Unknown) {
            markWeb(ServiceCategory::StaticFileServer, true, staticServer.confidence);
            result.frameworkLabel = L"Static web server";
        } else {
            const bool node = IsNodeRuntime(runtime);
            const bool python = IsPythonRuntime(runtime);
            const bool dotnet = IsDotNetRuntime(runtime);
            const bool java = IsJavaRuntime(runtime);
            const bool php = IsPhpRuntime(runtime);
            const bool ruby = IsRubyRuntime(runtime);
            const bool go = runtime == L"go";
            const bool rust = runtime == L"rust";
            const bool devRuntime = node || python || dotnet || java || php || ruby || go || rust;

            if (devRuntime) {
                AddCategory(result, ServiceCategory::DevelopmentUtility);
                result.primary = ServiceCategory::DevelopmentUtility;
                result.confidence = DetectionConfidence::Likely;
                // A recognized runtime without web-framework evidence is not a
                // web app. Explicit user verification may probe it on demand,
                // but no browser/dev action is offered until HTTP is verified.
                result.webCapable = false;
                result.devServer = false;
                result.httpProbeEligible = tcp;
                AddEvidence(result, L"development runtime without web-framework evidence",
                            DetectionConfidence::Likely);
            } else if (!accessible) {
                AddCategory(result, ServiceCategory::UnknownService);
                result.primary = ServiceCategory::UnknownService;
                result.confidence = DetectionConfidence::Unknown;
            } else {
                AddCategory(result, ServiceCategory::BackgroundApplication);
                result.primary = ServiceCategory::BackgroundApplication;
                result.confidence = DetectionConfidence::Unknown;
            }
        }
    }

    if (input.transport == TransportProtocol::Udp) {
        // UDP has no verified web-serving semantics. Preserve service identity
        // (database/cache/etc.) but never offer web/dev classification.
        result.webCapable = false;
        result.devServer = false;
        result.httpProbeEligible = false;
        AddEvidence(result, L"UDP local binding (not an established connection)", DetectionConfidence::Confirmed);
    }

    if (IsWeakPortHint(input.port)) {
        AddEvidence(result, L"common port " + std::to_wstring(input.port) + L" (weak hint only)",
                    DetectionConfidence::Unknown);
    }
    if (result.primary == ServiceCategory::UnknownService) {
        AddEvidence(result, L"insufficient evidence for a specific service category",
                    DetectionConfidence::Unknown);
    }
    if (result.categories.empty()) AddCategory(result, result.primary);
    return result;
}

} // namespace PortPeekCore
