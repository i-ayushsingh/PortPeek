#pragma once

// Deterministic service classification (Phase 3). Classification is
// evidence-based and independent from stop authorization: a web/dev label can
// never authorize termination. Port numbers are weak hints only.

#include "core/alias_store.h"
#include "core/endpoint_model.h"
#include "core/process_model.h"
#include "core/project_metadata.h"
#include "core/runtime_detection.h"

#include <string>
#include <vector>

namespace PortPeekCore {

enum class ServiceCategory {
    WebDevServer,
    ApiServer,
    StaticFileServer,
    Database,
    CacheOrMessageBroker,
    LocalAiService,
    IdeOrLanguageServer,
    DevelopmentUtility,
    BrowserHelper,
    WindowsSystemService,
    BackgroundApplication,
    UnknownService
};

inline const wchar_t* ServiceCategoryLabel(ServiceCategory category) {
    switch (category) {
    case ServiceCategory::WebDevServer: return L"Web development server";
    case ServiceCategory::ApiServer: return L"API server";
    case ServiceCategory::StaticFileServer: return L"Static file server";
    case ServiceCategory::Database: return L"Database";
    case ServiceCategory::CacheOrMessageBroker: return L"Cache or message broker";
    case ServiceCategory::LocalAiService: return L"Local AI service";
    case ServiceCategory::IdeOrLanguageServer: return L"IDE or language server";
    case ServiceCategory::DevelopmentUtility: return L"Development utility";
    case ServiceCategory::BrowserHelper: return L"Browser helper";
    case ServiceCategory::WindowsSystemService: return L"Windows system service";
    case ServiceCategory::BackgroundApplication: return L"Background application";
    default: return L"Unknown service";
    }
}

struct ClassificationInput {
    ProcessIdentity process;
    TransportProtocol transport = TransportProtocol::Tcp;
    std::uint16_t port = 0;
    bool processAccessible = true;
    RuntimeHints runtime;
    ProjectResolution project;
    bool hasAlias = false;
    AliasEntry alias;
};

struct ClassificationResult {
    ServiceCategory primary = ServiceCategory::UnknownService;
    std::vector<ServiceCategory> categories;
    DetectionConfidence confidence = DetectionConfidence::Unknown;
    std::vector<DetectionEvidence> evidence;
    std::wstring runtimeLabel;
    std::wstring frameworkLabel;
    bool webCapable = false;      // evidence supports HTTP(S) serving; UDP is never web
    bool devServer = false;       // safe for legacy "active dev" projection/filtering
    bool httpProbeEligible = false; // explicit user verification may probe; never background
};

ClassificationResult ClassifyService(const ClassificationInput& input);

} // namespace PortPeekCore
