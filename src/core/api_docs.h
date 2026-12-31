#pragma once

// Pure API documentation candidate selection and content verification.
// A 2xx response alone is never treated as verified documentation.

#include "core/discovery_model.h"
#include "core/service_classifier.h"

#include <string>
#include <vector>

namespace PortPeekCore {

struct DocumentationCandidate {
    std::wstring path;
    DocumentationKind expectedKind = DocumentationKind::InteractiveUi;
};

// Returns at most maxCandidates framework-evidence-supported candidates.
std::vector<DocumentationCandidate> SelectDocumentationCandidates(
    const ClassificationResult& classification,
    const std::wstring& frameworkLabel,
    size_t maxCandidates = 9);

// Verifies machine-readable OpenAPI/Swagger definitions using bounded content
// checks (JSON object containing a recognized top-level version/field and a
// paths/components/swagger object shape).
bool VerifyOpenApiJsonContent(const std::wstring& body, std::wstring& outDetail);

// Verifies interactive documentation HTML by requiring Swagger UI, ReDoc or
// similar documentation markers. Generic HTML/SPA fallback is rejected.
bool VerifyInteractiveDocsHtml(const std::wstring& body, std::wstring& outDetail);

// Verifies arbitrary content against a candidate kind.
bool VerifyDocumentationContent(const std::wstring& body,
                                const DocumentationCandidate& candidate,
                                std::wstring& outDetail);

std::wstring ExtractHtmlTitle(const std::wstring& body);
std::wstring ExtractServerHeaderValue(const std::wstring& rawResponse);

} // namespace PortPeekCore
