#include "core/api_docs.h"
#include "core/json_object.h"

#include <algorithm>
#include <cwctype>

namespace PortPeekCore {

namespace {

std::wstring Lower(const std::wstring& s) { return ToLowerCopy(s); }

bool Contains(const std::wstring& haystack, const wchar_t* needle) {
    return haystack.find(needle) != std::wstring::npos;
}

std::wstring Trim(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::wstring DecodeBasicEntities(std::wstring value) {
    struct Pair { const wchar_t* from; const wchar_t* to; };
    static const Pair kPairs[] = {
        { L"&amp;", L"&" }, { L"&lt;", L"<" }, { L"&gt;", L">" },
        { L"&quot;", L"\"" }, { L"&#39;", L"'" }, { L"&apos;", L"'" }
    };
    for (const auto& p : kPairs) {
        size_t pos = 0;
        while ((pos = value.find(p.from, pos)) != std::wstring::npos) {
            value.replace(pos, wcslen(p.from), p.to);
            pos += wcslen(p.to);
        }
    }
    return value;
}

bool IsOpenApiVersion(std::wstring_view value) {
    if (value.size() < 7 || value.substr(0, 3) != L"\"3." || value.back() != L'"') return false;
    value.remove_prefix(3);
    value.remove_suffix(1);
    const auto dot = value.find(L'.');
    return dot != 0 && dot != std::wstring_view::npos && dot + 1 < value.size() &&
           value.substr(0, dot).find_first_not_of(L"0123456789") == std::wstring_view::npos &&
           value.substr(dot + 1).find_first_not_of(L"0123456789") == std::wstring_view::npos;
}

std::wstring LowerFramework(const ClassificationResult& classification, const std::wstring& frameworkLabel) {
    if (!frameworkLabel.empty()) return Lower(frameworkLabel);
    if (!classification.frameworkLabel.empty()) return Lower(classification.frameworkLabel);
    return L"";
}

} // namespace

std::vector<DocumentationCandidate> SelectDocumentationCandidates(
    const ClassificationResult& classification,
    const std::wstring& frameworkLabel,
    size_t maxCandidates) {
    std::vector<DocumentationCandidate> result;
    if (maxCandidates == 0) return result;
    if (!classification.webCapable) return result;
    // Databases, caches, IDE helpers and other non-web services never get
    // documentation candidates even if the port happens to be a common one.
    if (classification.primary == ServiceCategory::Database ||
        classification.primary == ServiceCategory::CacheOrMessageBroker ||
        classification.primary == ServiceCategory::IdeOrLanguageServer ||
        classification.primary == ServiceCategory::BrowserHelper ||
        classification.primary == ServiceCategory::WindowsSystemService) {
        return result;
    }

    const std::wstring fw = LowerFramework(classification, frameworkLabel);
    auto add = [&](const wchar_t* path, DocumentationKind kind) {
        if (result.size() >= maxCandidates) return;
        for (const auto& existing : result) {
            if (existing.path == path) return;
        }
        result.push_back({ path, kind });
    };

    // Framework/evidence-specific matrix. Paths are bounded and never inferred
    // from the open socket alone.
    if (fw.find(L"fastapi") != std::wstring::npos || fw.find(L"uvicorn") != std::wstring::npos) {
        add(L"/openapi.json", DocumentationKind::OpenApiJson);
        add(L"/docs", DocumentationKind::InteractiveUi);
        add(L"/redoc", DocumentationKind::InteractiveUi);
        add(L"/swagger.json", DocumentationKind::OpenApiJson);
    } else if (fw.find(L"spring") != std::wstring::npos) {
        add(L"/v3/api-docs", DocumentationKind::OpenApiJson);
        add(L"/swagger-ui/index.html", DocumentationKind::InteractiveUi);
        add(L"/swagger-ui", DocumentationKind::InteractiveUi);
        add(L"/swagger.json", DocumentationKind::OpenApiJson);
    } else if (fw.find(L"asp.net") != std::wstring::npos || fw.find(L"aspnet") != std::wstring::npos) {
        add(L"/swagger/index.html", DocumentationKind::InteractiveUi);
        add(L"/swagger", DocumentationKind::InteractiveUi);
        add(L"/swagger/v1/swagger.json", DocumentationKind::OpenApiJson);
        add(L"/openapi.json", DocumentationKind::OpenApiJson);
    } else if (fw.find(L"nest") != std::wstring::npos || fw.find(L"express") != std::wstring::npos) {
        add(L"/openapi.json", DocumentationKind::OpenApiJson);
        add(L"/docs", DocumentationKind::InteractiveUi);
        add(L"/swagger.json", DocumentationKind::OpenApiJson);
        add(L"/swagger-ui/index.html", DocumentationKind::InteractiveUi);
    } else if (fw.find(L"flask") != std::wstring::npos || fw.find(L"django") != std::wstring::npos ||
               fw.find(L"rails") != std::wstring::npos || fw.find(L"php") != std::wstring::npos) {
        add(L"/swagger.json", DocumentationKind::OpenApiJson);
        add(L"/docs", DocumentationKind::InteractiveUi);
        add(L"/swagger-ui/index.html", DocumentationKind::InteractiveUi);
        add(L"/openapi.json", DocumentationKind::OpenApiJson);
    } else if (fw.find(L"streamlit") != std::wstring::npos || fw.find(L"gradio") != std::wstring::npos ||
               fw.find(L"next.js") != std::wstring::npos || fw.find(L"nuxt") != std::wstring::npos ||
               fw.find(L"vite") != std::wstring::npos || fw.find(L"astro") != std::wstring::npos ||
               fw.find(L"angular") != std::wstring::npos || fw.find(L"sveltekit") != std::wstring::npos ||
               fw.find(L"static") != std::wstring::npos) {
        // Front-end frameworks do not imply an API definition route.
        if (classification.primary != ServiceCategory::ApiServer) return result;
    }

    // Evidence-supported generic API fallback (bounded). Only API/development
    // web servers with webCapable evidence reach this point.
    if (classification.primary == ServiceCategory::ApiServer ||
        classification.primary == ServiceCategory::WebDevServer ||
        classification.primary == ServiceCategory::LocalAiService) {
        add(L"/openapi.json", DocumentationKind::OpenApiJson);
        add(L"/docs", DocumentationKind::InteractiveUi);
        add(L"/swagger.json", DocumentationKind::OpenApiJson);
        add(L"/swagger-ui/index.html", DocumentationKind::InteractiveUi);
        add(L"/redoc", DocumentationKind::InteractiveUi);
        add(L"/swagger", DocumentationKind::InteractiveUi);
        add(L"/swagger-ui", DocumentationKind::InteractiveUi);
        add(L"/swagger/index.html", DocumentationKind::InteractiveUi);
        add(L"/v3/api-docs", DocumentationKind::OpenApiJson);
    }
    return result;
}

bool VerifyOpenApiJsonContent(const std::wstring& body, std::wstring& outDetail) {
    bool openApi = false, swagger = false, paths = false;
    int matchingFields = 0;
    const bool valid = body.size() <= 32768 && JsonObjectReader(body).Read([&](auto key, auto value) {
        if (key == L"openapi") { openApi = IsOpenApiVersion(value); ++matchingFields; }
        if (key == L"swagger") { swagger = value == L"\"2.0\""; ++matchingFields; }
        if (key == L"paths") { paths = value.front() == L'{'; ++matchingFields; }
    });
    if (!valid || matchingFields != 2 || !(openApi || swagger) || !paths) {
        outDetail = L"Expected valid JSON with a top-level OpenAPI/Swagger version and paths object";
        return false;
    }
    outDetail = openApi ? L"verified OpenAPI JSON definition" : L"verified Swagger JSON definition";
    return true;
}

bool VerifyInteractiveDocsHtml(const std::wstring& body, std::wstring& outDetail) {
    const std::wstring lower = Lower(body);
    const bool script = Contains(lower, L"<script");
    const bool swaggerMarker = script && Contains(lower, L"swagger-ui") &&
        (Contains(lower, L"swaggeruibundle(") || Contains(lower, L"swagger-ui-bundle.js") ||
         Contains(lower, L"swagger-initializer.js"));
    const bool redocMarker = script && (Contains(lower, L"<redoc ") || Contains(lower, L"redoc.init(")) &&
        Contains(lower, L"redoc.standalone.js");
    if (!swaggerMarker && !redocMarker) {
        outDetail = L"generic HTML/SPA page (no interactive API documentation markers)";
        return false;
    }
    if (Contains(lower, L"<html") && !Contains(lower, L"<script") && !Contains(lower, L"<redoc")) {
        outDetail = L"documentation markup lacks interactive assets";
        return false;
    }
    outDetail = redocMarker ? L"verified ReDoc interactive documentation" : L"verified Swagger UI documentation";
    return true;
}

bool VerifyDocumentationContent(const std::wstring& body,
                                const DocumentationCandidate& candidate,
                                std::wstring& outDetail) {
    if (body.empty()) {
        outDetail = L"empty response body";
        return false;
    }
    if (candidate.expectedKind == DocumentationKind::OpenApiJson) {
        return VerifyOpenApiJsonContent(body, outDetail);
    }
    return VerifyInteractiveDocsHtml(body, outDetail);
}

std::wstring ExtractHtmlTitle(const std::wstring& body) {
    const std::wstring lower = Lower(body);
    size_t start = lower.find(L"<title");
    if (start == std::wstring::npos) return L"";
    size_t tagClose = body.find(L'>', start);
    if (tagClose == std::wstring::npos) return L"";
    size_t end = lower.find(L"</title>", tagClose + 1);
    if (end == std::wstring::npos || end <= tagClose + 1) return L"";
    std::wstring title = Trim(DecodeBasicEntities(body.substr(tagClose + 1, end - tagClose - 1)));
    if (title.size() > 200) title.resize(200);
    return title;
}

std::wstring ExtractServerHeaderValue(const std::wstring& rawResponse) {
    const std::wstring lower = Lower(rawResponse);
    size_t pos = lower.find(L"\nserver:");
    size_t offset = 8;
    if (pos == std::wstring::npos) {
        if (lower.rfind(L"server:", 0) == 0) {
            pos = 0;
            offset = 7;
        } else {
            return L"";
        }
    }
    size_t begin = pos + offset;
    while (begin < rawResponse.size() && (rawResponse[begin] == L' ' || rawResponse[begin] == L'\t')) ++begin;
    size_t end = rawResponse.find_first_of(L"\r\n", begin);
    if (end == std::wstring::npos) end = rawResponse.size();
    std::wstring value = Trim(rawResponse.substr(begin, end - begin));
    if (value.size() > 160) value.resize(160);
    return value;
}

} // namespace PortPeekCore
