#include "ui/flyout_presenter.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <sstream>

using PortPeekCore::ActionCategory;
using PortPeekCore::ActionCategoryLabel;
using PortPeekCore::ActionDefinition;
using PortPeekCore::ActionId;
using PortPeekCore::BuildGlobalCommands;
using PortPeekCore::BuildServiceActions;
using PortPeekCore::DocumentationKind;
using PortPeekCore::ObservedService;
using PortPeekCore::OwnershipStatus;
using PortPeekCore::PanelId;
using PortPeekCore::ParseSearchQuery;
using PortPeekCore::PinMatchInput;
using PortPeekCore::PinStore;
using PortPeekCore::ProtocolVerification;
using PortPeekCore::SearchableCommand;
using PortPeekCore::SearchableService;
using PortPeekCore::SearchCommands;
using PortPeekCore::SearchServices;
using PortPeekCore::ServiceActionCapabilities;
using PortPeekCore::ServiceCategory;
using PortPeekCore::ServiceCategoryLabel;
using PortPeekCore::StopStatus;
using PortPeekCore::ThemePreference;
using PortPeekCore::TransportProtocol;
using PortPeekCore::UiIconId;

namespace PortPeekUi {

namespace {

std::wstring FormatBytesHuman(uint64_t bytes) {
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        wchar_t buf[64]{};
        swprintf_s(buf, L"%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
        return buf;
    }
    if (bytes >= 1024ULL * 1024ULL) {
        wchar_t buf[64]{};
        swprintf_s(buf, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        return buf;
    }
    if (bytes >= 1024ULL) {
        return std::to_wstring(bytes / 1024ULL) + L" KB";
    }
    return std::to_wstring(bytes) + L" B";
}

std::wstring FormatUptimeHuman(uint64_t secs) {
    if (secs >= 86400) {
        return std::to_wstring(secs / 86400) + L"d " + std::to_wstring((secs % 86400) / 3600) + L"h";
    }
    if (secs >= 3600) {
        return std::to_wstring(secs / 3600) + L"h " + std::to_wstring((secs % 3600) / 60) + L"m";
    }
    if (secs >= 60) {
        return std::to_wstring(secs / 60) + L"m " + std::to_wstring(secs % 60) + L"s";
    }
    return std::to_wstring(secs) + L"s";
}

const ObservedService* FindObs(const PortPeekCore::DiscoverySnapshot* snapshot, const std::wstring& key) {
    if (!snapshot || key.empty()) return nullptr;
    return snapshot->FindService(key);
}

int FindPortIndexByKey(const std::vector<ListeningPort>& ports, const std::wstring& key) {
    if (key.empty()) return -1;
    for (size_t i = 0; i < ports.size(); ++i) {
        if (ports[i].serviceKey == key) return static_cast<int>(i);
    }
    return -1;
}

std::wstring BuildServiceTitle(const ListeningPort& p, const ObservedService* obs = nullptr) {
    if (!p.customAlias.empty()) return p.customAlias;
    if (!p.projectName.empty()) return p.projectName;
    if (!p.framework.empty()) return p.framework;
    if (obs) {
        const auto disp = PortPeekCore::FormatObservationDisplayText(*obs);
        if (!disp.title.empty()) return disp.title;
    }
    if (!p.processName.empty() && !PortPeekCore::EqualsIgnoreCase(p.processName, L"Unknown process")) {
        return p.processName;
    }
    if (p.pid == 0) return L"Unidentified endpoint";
    return L"Restricted process";
}

std::wstring BuildServiceSubtitle(const ListeningPort& p, const ObservedService* obs) {
    if (obs && !p.isDevServer && p.framework.empty()) {
        const auto disp = PortPeekCore::FormatObservationDisplayText(*obs);
        if (!disp.subtitle.empty()) return disp.subtitle;
    }
    std::wstring parts;
    auto add = [&](const std::wstring& s) {
        if (s.empty()) return;
        if (!parts.empty()) parts += L" \u00B7 ";
        parts += s;
    };
    if (!p.framework.empty()) add(p.framework);
    else if (obs && !obs->classification.runtimeLabel.empty()) add(obs->classification.runtimeLabel);
    if (!p.processName.empty() && !PortPeekCore::EqualsIgnoreCase(p.processName, L"Unknown process")) {
        add(p.processName);
    } else if (obs && !obs->process.snapshotExeName.empty()) {
        add(obs->process.snapshotExeName);
    } else if (p.pid > 0) {
        add(L"PID " + std::to_wstring(p.pid));
    }
    if (p.isOrphaned) add(L"possible orphan (inferred)");
    if (obs && obs->endpoint.transport == TransportProtocol::Udp) add(L"UDP");
    if (obs && obs->protocol.stale) add(L"stale");
    if (parts.empty()) {
        parts = (obs && obs->endpoint.transport == TransportProtocol::Udp) ? L"UDP" : L"TCP";
        if (obs) parts += L" \u00B7 " + std::wstring(PortPeekCore::AddressFamilyLabel(obs->endpoint.addressFamily));
    }
    return parts;
}

PortPeekCore::UiIconId IconForBackgroundCategory(PortPeekCore::BackgroundCategory cat) {
    switch (cat) {
    case PortPeekCore::BackgroundCategory::WindowsServices:             return PortPeekCore::UiIconId::Layers;
    case PortPeekCore::BackgroundCategory::DevelopmentTools:            return PortPeekCore::UiIconId::Code;
    case PortPeekCore::BackgroundCategory::Browsers:                    return PortPeekCore::UiIconId::Browser;
    case PortPeekCore::BackgroundCategory::DatabasesAndCaches:          return PortPeekCore::UiIconId::Network;
    case PortPeekCore::BackgroundCategory::NetworkDiscovery:            return PortPeekCore::UiIconId::Network;
    case PortPeekCore::BackgroundCategory::VirtualizationAndContainers: return PortPeekCore::UiIconId::Layers;
    case PortPeekCore::BackgroundCategory::BackgroundApplications:      return PortPeekCore::UiIconId::Process;
    case PortPeekCore::BackgroundCategory::LimitedAccessProcesses:      return PortPeekCore::UiIconId::Info;
    case PortPeekCore::BackgroundCategory::UnidentifiedEndpoints:
    default:                                                            return PortPeekCore::UiIconId::Info;
    }
}

bool MatchesBackgroundQuery(const PortPeekCore::GroupedBackgroundEntry& g, const std::wstring& queryLower) {
    if (queryLower.empty()) return true;
    // All whitespace-separated tokens must match.
    size_t pos = 0;
    while (pos < queryLower.size()) {
        while (pos < queryLower.size() && std::iswspace(queryLower[pos])) ++pos;
        if (pos >= queryLower.size()) break;
        size_t end = pos;
        while (end < queryLower.size() && !std::iswspace(queryLower[end])) ++end;
        const std::wstring tok = queryLower.substr(pos, end - pos);
        if (g.searchTextLower.find(tok) == std::wstring::npos) return false;
        pos = end;
    }
    return true;
}

bool IsRetryForceEligible(const PortPeekCore::StopBatchResult& result) {
    for (const auto& entry : result.results) {
        if (entry.status == StopStatus::GracefulShutdownUnsupported ||
            entry.status == StopStatus::TimedOut ||
            entry.status == StopStatus::Cancelled ||
            entry.status == StopStatus::PartiallyCompleted) {
            return true;
        }
    }
    return false;
}

std::wstring CategoryFilterKeywords(ServiceCategory cat) {
    switch (cat) {
    case ServiceCategory::WebDevServer:          return L"web dev server development";
    case ServiceCategory::ApiServer:             return L"api server backend rest";
    case ServiceCategory::StaticFileServer:      return L"static files server";
    case ServiceCategory::Database:              return L"database db sql postgres mysql mongo";
    case ServiceCategory::CacheOrMessageBroker:  return L"cache broker redis valkey queue";
    case ServiceCategory::LocalAiService:        return L"ai llm ollama local";
    case ServiceCategory::IdeOrLanguageServer:   return L"ide editor language lsp";
    case ServiceCategory::DevelopmentUtility:    return L"utility tool dev";
    case ServiceCategory::BrowserHelper:         return L"browser helper";
    case ServiceCategory::WindowsSystemService:  return L"windows system os service";
    case ServiceCategory::BackgroundApplication: return L"background app";
    default:                                     return L"unknown other";
    }
}

bool IsBackgroundCategory(const ListeningPort& p) {
    if (p.isDevServer) return false;
    return p.category == ServiceCategory::IdeOrLanguageServer ||
           p.category == ServiceCategory::DevelopmentUtility ||
           p.category == ServiceCategory::WindowsSystemService ||
           p.category == ServiceCategory::BackgroundApplication ||
           p.category == ServiceCategory::BrowserHelper ||
           p.category == ServiceCategory::UnknownService;
}

bool IsOtherForegroundCategory(const ListeningPort& p) {
    if (p.isDevServer) return false;
    return p.category == ServiceCategory::Database ||
           p.category == ServiceCategory::CacheOrMessageBroker ||
           p.category == ServiceCategory::LocalAiService ||
           p.category == ServiceCategory::ApiServer ||
           p.category == ServiceCategory::StaticFileServer;
}

float EstimateWrappedHeight(D2DRenderer* renderer, const std::wstring& text, TextRole role, float maxWidth, float minH, float padV) {
    if (text.empty()) return minH;
    if (renderer) {
        D2D1_SIZE_F sz = renderer->MeasureText(text, role, std::max(40.0f, maxWidth), 2000.0f, true);
        return std::max(minH, std::ceil(sz.height) + padV);
    }
    const size_t charsPerLine = static_cast<size_t>(std::max(18.0f, maxWidth / 6.8f));
    size_t lines = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        if (nl == std::wstring::npos) nl = text.size();
        const size_t seg = nl - pos;
        lines += std::max<size_t>(1, (seg + charsPerLine - 1) / charsPerLine);
        if (nl == text.size()) break;
        pos = nl + 1;
    }
    return std::max(minH, static_cast<float>(lines) * 18.0f + padV);
}

SceneCommand CommandForGlobalAction(ActionId id) {
    switch (id) {
    case ActionId::CmdRefresh:            return SceneCommand::Refresh;
    case ActionId::CmdFreePortFinder:     return SceneCommand::NavFreePortFinder;
    case ActionId::CmdPortWatches:        return SceneCommand::NavPortWatches;
    case ActionId::CmdRecentHistory:      return SceneCommand::NavRecentHistory;
    case ActionId::CmdDeveloperTools:     return SceneCommand::NavDeveloperTools;
    case ActionId::CmdToolchainRadar:     return SceneCommand::NavToolchainRadar;
    case ActionId::CmdBackgroundServices: return SceneCommand::NavBackground;
    case ActionId::CmdPortAliases:        return SceneCommand::NavPortAliases;
    case ActionId::CmdEpheSessions:       return SceneCommand::NavEpheSessions;
    case ActionId::CmdPreferences:        return SceneCommand::NavPreferences;
    case ActionId::CmdShortcuts:          return SceneCommand::NavShortcutsSettings;
    case ActionId::CmdExclusions:         return SceneCommand::NavExclusionsSettings;
    case ActionId::CmdExportSettings:     return SceneCommand::ExportSettingsJson;
    case ActionId::CmdImportSettings:     return SceneCommand::ImportSettingsJson;
    case ActionId::CmdResetSettings:      return SceneCommand::NavSettingsResetConfirm;
    case ActionId::OpenMobileCanvas:      return SceneCommand::OpenMobileCanvas;
    case ActionId::CmdCopyAllMarkdown:    return SceneCommand::CopyAllMarkdown;
    case ActionId::CmdStopAllReview:      return SceneCommand::RequestStopAllDev;
    case ActionId::CmdThemeSystem:        return SceneCommand::SetThemeSystem;
    case ActionId::CmdThemeDark:          return SceneCommand::SetThemeDark;
    case ActionId::CmdThemeLight:         return SceneCommand::SetThemeLight;
    case ActionId::CmdThemeOled:          return SceneCommand::SetThemeOled;
    case ActionId::CmdExit:               return SceneCommand::ExitApp;
    default:                              return SceneCommand::ExecuteGlobalCommand;
    }
}

void AppendHeaderButtons(SceneModel& scene, bool isRoot, bool showRefresh, bool showSettings) {
    const float w = scene.widthDip;
    const float pad = Metrics::OuterPad;
    const float hdrTop = 6.0f;
    const float hdrCy = hdrTop + Metrics::HeaderHeight * 0.5f;
    const float btnSz = 28.0f;

    scene.header.isRoot = isRoot;
    scene.header.showRefresh = showRefresh;
    scene.header.showSettings = showSettings;
    scene.header.buttons.clear();

    if (!isRoot) {
        SceneNode back;
        back.kind = NodeKind::HeaderIconButton;
        back.command = SceneCommand::Back;
        back.icon = UiIconId::Back;
        back.isFixed = true;
        back.focusable = true;
        back.rect = { pad - 4.0f, hdrCy - btnSz * 0.5f, pad - 4.0f + btnSz, hdrCy + btnSz * 0.5f };
        back.tooltip = L"Back (Esc)";
        back.accessibleName = L"Back";
        scene.header.buttons.push_back(back);
    }

    float rightX = w - pad + 4.0f;
    if (showSettings) {
        SceneNode sBtn;
        sBtn.kind = NodeKind::HeaderIconButton;
        sBtn.command = SceneCommand::OpenSettings;
        sBtn.icon = UiIconId::Settings;
        sBtn.isFixed = true;
        sBtn.focusable = true;
        sBtn.rect = { rightX - btnSz, hdrCy - btnSz * 0.5f, rightX, hdrCy + btnSz * 0.5f };
        sBtn.tooltip = L"Preferences";
        sBtn.accessibleName = L"Preferences";
        scene.header.buttons.push_back(sBtn);
        rightX -= (btnSz + 4.0f);
    }
    if (showRefresh) {
        SceneNode rBtn;
        rBtn.kind = NodeKind::HeaderIconButton;
        rBtn.command = SceneCommand::Refresh;
        rBtn.icon = UiIconId::Refresh;
        rBtn.isFixed = true;
        rBtn.focusable = true;
        rBtn.rect = { rightX - btnSz, hdrCy - btnSz * 0.5f, rightX, hdrCy + btnSz * 0.5f };
        rBtn.tooltip = L"Refresh services (F5)";
        rBtn.accessibleName = L"Refresh services";
        scene.header.buttons.push_back(rBtn);
    }
}

void SetupFooter(SceneModel& scene, const std::wstring& leftLbl, const std::wstring& leftKey, SceneCommand leftCmd, bool leftEn,
                 const std::wstring& rightLbl, const std::wstring& rightKey, SceneCommand rightCmd, bool rightEn) {
    scene.footer.visible = (!leftLbl.empty() || !rightLbl.empty());
    scene.footer.leftLabel = leftLbl;
    scene.footer.leftShortcut = leftKey;
    scene.footer.leftCommand = leftCmd;
    scene.footer.leftEnabled = leftEn;
    scene.footer.rightLabel = rightLbl;
    scene.footer.rightShortcut = rightKey;
    scene.footer.rightCommand = rightCmd;
    scene.footer.rightEnabled = rightEn;
}

} // namespace

// ----------------------------------------------------------------------------
// Public Helpers
// ----------------------------------------------------------------------------

PinMatchInput MakePinInput(const ListeningPort& p, const ObservedService* obs) {
    PinMatchInput in;
    in.serviceKey = p.serviceKey;
    in.displayName = BuildServiceTitle(p, obs);
    in.customAlias = p.customAlias;
    in.projectFolder = p.projectFolder;
    in.processName = p.processName;
    in.framework = p.framework;
    in.port = p.port;
    in.transport = obs ? obs->endpoint.transport : TransportProtocol::Tcp;
    return in;
}

void ClassifyStatusDisplay(
    const ListeningPort& p,
    const ObservedService* obs,
    StatusTone& outTone,
    std::wstring& outExplanation) {
    if (obs) {
        const auto st = obs->protocol.status;
        if (obs->protocol.certificateVerificationFailed) {
            outTone = StatusTone::Error;
            outExplanation = L"TLS certificate verification failed (untrusted)";
            return;
        }
        if (obs->protocol.stale) {
            outTone = StatusTone::Warning;
            outExplanation = L"Previous HTTP verification expired; refresh to re-verify";
            return;
        }
        if (st == ProtocolVerification::HttpConfirmed || st == ProtocolVerification::HttpsConfirmed) {
            outTone = StatusTone::VerifiedHttp;
            outExplanation = (st == ProtocolVerification::HttpsConfirmed ? L"HTTPS verified" : L"HTTP verified");
            if (obs->protocol.statusCode > 0) outExplanation += L" (" + std::to_wstring(obs->protocol.statusCode) + L")";
            if (obs->protocol.responseMs >= 0.0) outExplanation += L" \u00B7 " + std::to_wstring(static_cast<int>(obs->protocol.responseMs + 0.5)) + L" ms";
            return;
        }
        if (st == ProtocolVerification::Timeout || st == ProtocolVerification::ConnectionRefused ||
            st == ProtocolVerification::ServiceUnavailable) {
            outTone = StatusTone::Error;
            outExplanation = PortPeekCore::ProtocolVerificationLabel(st);
            return;
        }
        // Reserve amber warning triangles for actionable problems only.
        // Protected/restricted OS services and unidentified sockets get neutral status.
        if (obs->ownership == OwnershipStatus::Inaccessible || obs->ownership == OwnershipStatus::ProcessExited ||
            obs->ownership == OwnershipStatus::Unavailable) {
            outTone = StatusTone::Inactive;
            outExplanation = PortPeekCore::IdentityConfidenceLabel(obs->process.identityConfidence);
            return;
        }
        if (p.isOrphaned) {
            outTone = StatusTone::Warning;
            outExplanation = L"Listening socket; possible orphan (inferred heuristic, not a confirmed conflict)";
            return;
        }
    }
    if (p.verificationLabel.rfind(L"HTTP confirmed", 0) == 0 ||
        p.verificationLabel.rfind(L"HTTPS confirmed", 0) == 0) {
        outTone = StatusTone::VerifiedHttp;
        outExplanation = p.verificationLabel;
        return;
    }
    if (p.isOrphaned) {
        outTone = StatusTone::Warning;
        outExplanation = L"Listening socket; possible orphan (inferred heuristic)";
        return;
    }
    outTone = StatusTone::Observed;
    outExplanation = L"Listening socket observed (HTTP not yet verified)";
}

ServiceActionCapabilities BuildActionCaps(
    const ListeningPort& p,
    const ObservedService* obs,
    bool isPinned,
    bool discoveryError) {
    ServiceActionCapabilities c;
    c.serviceKey = p.serviceKey;
    c.port = p.port;
    c.pid = p.pid;
    c.isUdp = obs ? (obs->endpoint.transport == TransportProtocol::Udp) : false;
    c.isDatabase = (p.category == ServiceCategory::Database || p.category == ServiceCategory::CacheOrMessageBroker);
    c.isWindowsSystem = (p.category == ServiceCategory::WindowsSystemService);
    c.hasWebUrl = !p.webUrl.empty();
    c.canVerifyHttp = p.canVerify;
    c.hasVerifiedDocs = !p.swaggerUrl.empty();
    c.hasLanUrl = !p.lanUrl.empty();
    c.hasExecutablePath = !p.processIdentity.imagePath.empty();
    c.hasProjectFolder = !p.projectFolder.empty();
    c.hasStableIdentity = p.processIdentity.HasStableIdentity();
    c.isPinned = isPinned;
    c.discoveryError = discoveryError;
    return c;
}

std::vector<SearchableService> BuildSearchableServices(
    const std::vector<ListeningPort>& ports,
    const PortPeekCore::DiscoverySnapshot* snapshot,
    const PinStore& pins) {
    std::vector<SearchableService> out;
    out.reserve(ports.size());
    for (const auto& p : ports) {
        const ObservedService* obs = FindObs(snapshot, p.serviceKey);
        SearchableService s;
        s.serviceKey = p.serviceKey;
        s.displayName = BuildServiceTitle(p, obs);
        s.projectName = p.projectName;
        s.customAlias = p.customAlias;
        s.processName = (obs && !obs->process.snapshotExeName.empty() && p.processName.empty())
            ? obs->process.snapshotExeName : p.processName;
        s.runtime = obs ? obs->classification.runtimeLabel : L"";
        s.framework = p.framework;
        s.pageTitle = p.pageTitle;
        s.protocol = p.protocol;
        s.transport = obs ? PortPeekCore::TransportLabel(obs->endpoint.transport) : L"tcp";
        s.category = CategoryFilterKeywords(p.category);
        if (obs) {
            s.category += L" " + obs->searchFields.serviceNames + L" " + obs->searchFields.publisher;
        }
        s.bindingAddress = p.bindingLabel;
        s.verificationStatus = p.verificationLabel;
        s.port = p.port;
        s.pid = p.pid;
        s.isDevServer = p.isDevServer;
        s.isPinned = pins.IsPinned(MakePinInput(p, obs));
        StatusTone tone = StatusTone::Observed;
        std::wstring unused;
        ClassifyStatusDisplay(p, obs, tone, unused);
        s.isVerifiedHttp = (tone == StatusTone::VerifiedHttp);
        out.push_back(std::move(s));
    }
    return out;
}

// ----------------------------------------------------------------------------
// Scene Builder
// ----------------------------------------------------------------------------

SceneModel BuildFlyoutScene(const FlyoutViewState& state, D2DRenderer* measureRenderer) {
    SceneModel scene;
    scene.widthDip = Metrics::FlyoutWidth;
    // Omit short horizontal bottom indicator bar to avoid resize-handle look.
    scene.pointerSide = PortPeekCore::PointerSide::None;
    scene.pointerOffsetDip = 0.0f;
    scene.hasFeedback = state.hasFeedback;
    scene.feedbackTone = state.feedbackTone;
    scene.feedbackText = state.feedbackText;
    scene.feedbackOpacity = state.feedbackOpacity;
    scene.hasTooltip = state.hasTooltip;
    scene.tooltipText = state.tooltipText;
    scene.tooltipAnchorRect = state.tooltipAnchorRect;
    scene.focusedIndex = state.focusedIndex;
    scene.showFocusRing = state.showFocusRing;

    const DensityMetrics density = GetDensityMetrics(state.prefs.density);
    const float w = scene.widthDip;
    const float pad = density.outerPad;
    const float innerL = pad - 4.0f;
    const float innerR = w - pad + 4.0f;
    const float innerW = innerR - innerL;

    float y = 6.0f + Metrics::HeaderHeight + 4.0f;
    scene.headerBottomDip = y;

    auto addDivider = [&]() {
        SceneNode d;
        d.kind = NodeKind::Divider;
        d.rect = { pad, y + 4.0f, w - pad, y + 5.0f };
        y += 9.0f;
        scene.nodes.push_back(std::move(d));
    };

    auto addSection = [&](const std::wstring& title, const std::wstring& rightCount = L"") {
        SceneNode s;
        s.kind = NodeKind::SectionHeader;
        s.title = title;
        s.rightText = rightCount;
        s.rect = { innerL, y, innerR, y + density.sectionHeight };
        s.accessibleName = title + (rightCount.empty() ? L"" : L" (" + rightCount + L")");
        y += density.sectionHeight + 2.0f;
        scene.nodes.push_back(std::move(s));
    };

    auto addBanner = [&](UiIconId icon, StatusTone tone, const std::wstring& title, const std::wstring& sub = L"") {
        const float textW = innerW - 50.0f;
        float h = 42.0f;
        if (!sub.empty()) {
            h = 26.0f + EstimateWrappedHeight(measureRenderer, sub, TextRole::Secondary, textW, 20.0f, 10.0f);
        } else {
            h = EstimateWrappedHeight(measureRenderer, title, TextRole::Body, textW, 38.0f, 14.0f);
        }
        SceneNode b;
        b.kind = NodeKind::StateBanner;
        b.icon = icon;
        b.statusTone = tone;
        b.title = title;
        b.subtitle = sub;
        b.wordWrap = true;
        b.rect = { innerL + 4.0f, y, innerR - 4.0f, y + h };
        b.accessibleName = sub.empty() ? title : (title + L". " + sub);
        y += h + 8.0f;
        scene.nodes.push_back(std::move(b));
    };

    auto addAction = [&](SceneCommand cmd, UiIconId icon, const std::wstring& title, const std::wstring& subtitle = L"",
                         const std::wstring& rightText = L"", const std::wstring& shortcut = L"",
                         bool chevron = false, bool destructive = false, bool enabled = true, bool middleEllip = false) -> SceneNode& {
        const float h = subtitle.empty() ? density.actionRowHeight : (density.actionRowHeight + 10.0f);
        SceneNode n;
        n.kind = NodeKind::ActionRow;
        n.command = cmd;
        n.icon = icon;
        n.title = title;
        n.subtitle = subtitle;
        n.rightText = rightText;
        n.shortcut = shortcut;
        n.hasChevron = chevron;
        n.isDestructive = destructive;
        n.enabled = enabled;
        n.focusable = enabled;
        n.middleEllipsis = middleEllip;
        n.rect = { innerL, y, innerR, y + h };
        n.tooltip = subtitle.empty() ? title : (title + L"\n" + subtitle);
        n.accessibleName = title;
        n.accessibleDescription = subtitle;
        y += h + 2.0f;
        scene.nodes.push_back(std::move(n));
        return scene.nodes.back();
    };

    auto addMeta = [&](const std::wstring& label, const std::wstring& value, bool mono = false,
                       StatusTone tone = StatusTone::None, bool middleEllip = false,
                       const std::wstring& copyVal = L"") {
        SceneNode m;
        m.kind = NodeKind::MetadataRow;
        m.title = label;
        m.rightText = value;
        m.useMonoValue = mono;
        m.statusTone = tone;
        m.middleEllipsis = middleEllip;
        m.tooltip = copyVal.empty() ? value : (value + L"\nClick to copy");
        if (!copyVal.empty()) {
            m.command = SceneCommand::CopyMetaValue;
            m.extraData = copyVal;
            m.focusable = true;
            m.enabled = true;
        }
        m.rect = { innerL, y, innerR, y + density.metaRowHeight };
        m.accessibleName = label + L": " + value;
        y += density.metaRowHeight + 1.0f;
        scene.nodes.push_back(std::move(m));
    };

    auto addServiceRow = [&](size_t portIdx, bool isPinned) {
        const auto& p = state.ports[portIdx];
        const ObservedService* obs = FindObs(state.snapshot, p.serviceKey);
        StatusTone tone = StatusTone::Observed;
        std::wstring statusExplain;
        ClassifyStatusDisplay(p, obs, tone, statusExplain);

        SceneNode row;
        row.kind = NodeKind::ServiceRow;
        row.command = (!p.webUrl.empty() && state.discoveryError.empty()) ? SceneCommand::OpenService : SceneCommand::OpenServiceDetails;
        row.portIndex = portIdx;
        row.serviceKey = p.serviceKey;
        row.isSelected = (!state.selectedServiceKey.empty() && state.selectedServiceKey == p.serviceKey);
        row.isPinned = isPinned;
        row.focusable = true;
        row.enabled = true;
        row.statusTone = tone;
        row.title = BuildServiceTitle(p, obs);
        row.subtitle = BuildServiceSubtitle(p, obs);
        row.rightText = L":" + std::to_wstring(p.port);
        row.hasMoreButton = true;
        row.rect = { innerL, y, innerR, y + density.serviceRowHeight };
        const float moreSz = 26.0f;
        const float moreCy = y + density.serviceRowHeight * 0.5f;
        row.secondaryRect = { innerR - 6.0f - moreSz, moreCy - moreSz * 0.5f, innerR - 6.0f, moreCy + moreSz * 0.5f };
        row.tooltip = row.title + L" (:" + std::to_wstring(p.port) + L")\n" + statusExplain + L"\n" + p.bindingLabel;
        row.accessibleName = row.title + L", port " + std::to_wstring(p.port);
        row.accessibleDescription = statusExplain + L", " + row.subtitle;
        y += density.serviceRowHeight + 2.0f;
        scene.nodes.push_back(std::move(row));
    };

    // Build evidence-based grouped background inventory from authoritative snapshot when available.
    std::vector<PortPeekCore::GroupedBackgroundEntry> allBgGroups;
    size_t bgCategoryCounts[9]{};
    size_t bgCategoryBindings[9]{};
    size_t totalBgBindings = 0;
    if (state.snapshot) {
        allBgGroups = PortPeekCore::BuildGroupedBackgroundEntries(state.snapshot->services, false);
        for (const auto& g : allBgGroups) {
            const size_t ci = static_cast<size_t>(g.category);
            if (ci < 9) {
                ++bgCategoryCounts[ci];
                bgCategoryBindings[ci] += g.serviceKeys.size();
            }
            totalBgBindings += g.serviceKeys.size();
        }
    }

    auto addGroupedRow = [&](const PortPeekCore::GroupedBackgroundEntry& g) {
        const bool multi = g.serviceKeys.size() > 1;
        const bool expanded = multi && (state.expandedGroupKeys.count(g.groupKey) > 0);
        const int firstIdx = !g.serviceKeys.empty() ? FindPortIndexByKey(state.ports, g.serviceKeys.front()) : -1;

        SceneNode row;
        row.kind = NodeKind::ServiceRow;
        row.command = multi ? SceneCommand::ToggleGroupExpand : SceneCommand::OpenServiceDetails;
        row.extraData = g.groupKey;
        row.portIndex = (firstIdx >= 0) ? static_cast<size_t>(firstIdx) : static_cast<size_t>(-1);
        row.serviceKey = !g.serviceKeys.empty() ? g.serviceKeys.front() : L"";
        row.isSelected = (!state.selectedServiceKey.empty() &&
                          std::find(g.serviceKeys.begin(), g.serviceKeys.end(), state.selectedServiceKey) != g.serviceKeys.end());
        row.isExpanded = expanded;
        row.hasChevron = multi;
        row.hasMoreButton = !multi && firstIdx >= 0;
        row.focusable = true;
        row.enabled = true;
        row.statusTone = g.hasActionableWarning ? StatusTone::Warning
                       : (g.isUnidentified || g.isRestricted ? StatusTone::Inactive : StatusTone::Observed);
        row.title = g.title;
        row.subtitle = g.subtitle;
        row.rightText = L":" + std::to_wstring(g.port);
        row.rect = { innerL, y, innerR, y + density.serviceRowHeight };
        const float moreSz = 26.0f;
        const float moreCy = y + density.serviceRowHeight * 0.5f;
        row.secondaryRect = { innerR - 6.0f - moreSz, moreCy - moreSz * 0.5f, innerR - 6.0f, moreCy + moreSz * 0.5f };
        row.tooltip = g.title + L" (:" + std::to_wstring(g.port) + L")\n" +
                      PortPeekCore::IdentityConfidenceLabel(g.confidence) +
                      (multi ? (L"\n" + std::to_wstring(g.serviceKeys.size()) + L" bindings \u2014 click to expand") : L"");
        row.accessibleName = g.title + L", port " + std::to_wstring(g.port);
        row.accessibleDescription = g.subtitle;
        y += density.serviceRowHeight + 2.0f;
        scene.nodes.push_back(std::move(row));

        if (expanded) {
            for (size_t bi = 0; bi < g.serviceKeys.size(); ++bi) {
                const auto& sk = g.serviceKeys[bi];
                const int bIdx = FindPortIndexByKey(state.ports, sk);
                const std::wstring bLbl = bi < g.bindingLabels.size() ? g.bindingLabels[bi] : sk;
                auto& sub = addAction(SceneCommand::OpenServiceDetails, UiIconId::Network,
                                      bLbl, g.pid > 0 ? (L"PID " + std::to_wstring(g.pid)) : L"Owner unavailable",
                                      L"", L"", true, false, bIdx >= 0);
                sub.rect.left += 22.0f;
                sub.serviceKey = sk;
                sub.portIndex = (bIdx >= 0) ? static_cast<size_t>(bIdx) : static_cast<size_t>(-1);
                sub.isSelected = (!state.selectedServiceKey.empty() && state.selectedServiceKey == sk);
            }
        }
    };

    // Categorize indices once for Main / Background views.
    std::vector<size_t> devIdx, otherIdx, bgIdeIdx, bgWinIdx, bgInternalIdx;
    for (size_t i = 0; i < state.ports.size(); ++i) {
        const auto& p = state.ports[i];
        if (p.isDevServer) devIdx.push_back(i);
        else if (IsOtherForegroundCategory(p)) otherIdx.push_back(i);
        else {
            if (p.category == ServiceCategory::IdeOrLanguageServer || p.category == ServiceCategory::DevelopmentUtility)
                bgIdeIdx.push_back(i);
            else if (p.category == ServiceCategory::WindowsSystemService)
                bgWinIdx.push_back(i);
            else
                bgInternalIdx.push_back(i);
        }
    }
    const size_t totalBg = bgIdeIdx.size() + bgWinIdx.size() + bgInternalIdx.size();

    // ------------------------------------------------------------------------
    // Panel Builders
    // ------------------------------------------------------------------------
    switch (state.panel) {
    case PanelId::Main: {
        scene.header.title = L"PortPeek";
        scene.header.isRefreshing = state.isRefreshing;
        AppendHeaderButtons(scene, true, true, true);

        // Search bar (fixed above scroll area)
        scene.hasSearchBar = true;
        scene.searchRect = { pad, y, w - pad, y + Metrics::SearchHeight };
        scene.searchFocused = state.searchFocused;
        scene.searchEmpty = state.searchQuery.empty();
        y += Metrics::SearchHeight + 10.0f;
        scene.searchBottomDip = y;
        scene.scrollTopDip = y;

        const auto parsed = ParseSearchQuery(state.searchQuery);
        scene.searchCommandMode = parsed.isCommandMode;

        // Error / partial / stale banners
        if (!state.discoveryError.empty()) {
            addBanner(UiIconId::Error, StatusTone::Error, L"Discovery failed", state.discoveryError);
        } else if (state.discoveryPartial) {
            addBanner(UiIconId::Warning, StatusTone::Warning, L"Partial observation",
                      L"Some Windows socket tables could not be read. Showing available bindings.");
        }
        if (!state.selectionNotice.empty()) {
            addBanner(UiIconId::Info, StatusTone::Observed, state.selectionNotice);
        }
        if (state.tunnelStatus.isRunning) {
            std::wstring tunSub = !state.tunnelStatus.publicUrl.empty()
                ? state.tunnelStatus.publicUrl
                : state.tunnelStatus.statusDetail;
            auto& tunRow = addAction(
                SceneCommand::NavPublicTunnel, UiIconId::Tunnel,
                L"Public tunnel active (:" + std::to_wstring(state.tunnelStatus.port) + L")",
                tunSub, L"Manage", L"", true, false, true, true);
            tunRow.statusTone = (state.tunnelStatus.lifecycle == PortPeekCore::TunnelLifecycleState::Running)
                ? StatusTone::Warning : StatusTone::Observed;
        }

        if (parsed.isCommandMode) {
            addSection(L"Commands");
            const bool hasWeb = std::any_of(state.ports.begin(), state.ports.end(), [](const ListeningPort& p) { return !p.webUrl.empty(); });
            const auto cmds = BuildGlobalCommands(hasWeb, !devIdx.empty(),
                                                  PortPeekCore::FormatShortcutBinding(state.prefs.canvasShortcut));
            std::vector<SearchableCommand> searchable;
            searchable.reserve(cmds.size());
            for (const auto& c : cmds) {
                searchable.push_back({ c.stableId, c.label, c.disabledReason, c.searchTerms });
            }
            const auto hits = SearchCommands(searchable, parsed.commandText);
            if (hits.empty()) {
                addBanner(UiIconId::Search, StatusTone::Inactive, L"No matching commands",
                          L"Try > refresh, > preferences, > radar, or > theme");
            } else {
                for (const auto& h : hits) {
                    const auto& c = cmds[h.index];
                    auto& n = addAction(CommandForGlobalAction(c.id), c.icon, c.label,
                                        c.enabled ? L"" : c.disabledReason, L"", c.shortcut,
                                        false, c.isDestructive, c.enabled);
                    n.actionId = c.id;
                }
            }
            SetupFooter(scene, L"Run command", L"Enter", SceneCommand::None, !hits.empty(),
                        L"Back", L"Esc", SceneCommand::ClearSearch, true);
        } else if (!parsed.IsEmpty()) {
            const auto searchable = BuildSearchableServices(state.ports, state.snapshot, state.pins);
            const auto rawHits = SearchServices(searchable, parsed);
            std::vector<PortPeekCore::ScoredServiceMatch> hits;
            size_t hiddenByRule = 0;
            for (const auto& h : rawHits) {
                const auto& p = state.ports[h.index];
                const ObservedService* obs = FindObs(state.snapshot, p.serviceKey);
                const bool isUdp = (obs && obs->endpoint.transport == TransportProtocol::Udp);
                if (!state.prefs.showUdpBindings && isUdp) continue;
                if (PortPeekCore::IsExcludedFromPresentation(state.prefs.exclusions, p.processName, p.port)) {
                    ++hiddenByRule;
                    continue;
                }
                hits.push_back(h);
            }
            addSection(L"Search results", std::to_wstring(hits.size()));
            if (hits.empty()) {
                addBanner(UiIconId::Search, StatusTone::Inactive,
                          L"No services matching \"" + state.searchQuery + L"\"",
                          hiddenByRule > 0
                              ? (std::to_wstring(hiddenByRule) + L" match(es) hidden by exclusions. Manage in Preferences \u2192 Discovery \u2192 Exclusions.")
                              : L"Try a port (port:3000), process (process:node), framework, or type > for commands.");
            } else {
                for (const auto& h : hits) {
                    addServiceRow(h.index, searchable[h.index].isPinned);
                }
            }
            // Numeric port search secondary action: check exact typed port availability directly.
            {
                std::wstring trimmed = state.searchQuery;
                while (!trimmed.empty() && std::iswspace(trimmed.front())) trimmed.erase(trimmed.begin());
                while (!trimmed.empty() && std::iswspace(trimmed.back())) trimmed.pop_back();
                if (!trimmed.empty() && trimmed.front() == L':') trimmed.erase(trimmed.begin());
                bool allDigits = !trimmed.empty() && trimmed.size() <= 5;
                for (wchar_t ch : trimmed) { if (!std::iswdigit(ch)) { allDigits = false; break; } }
                if (allDigits) {
                    const int portVal = _wtoi(trimmed.c_str());
                    if (portVal >= 1 && portVal <= 65535) {
                        addDivider();
                        auto& chk = addAction(SceneCommand::CheckFreePortAction, UiIconId::Search,
                                              L"Check port :" + std::to_wstring(portVal) + L" availability",
                                              L"Verify local TCP bind availability now", L"Check");
                        chk.extraData = std::to_wstring(portVal);
                        chk.useMonoValue = true;
                    }
                }
            }
            const int selIdx = FindPortIndexByKey(state.ports, state.selectedServiceKey);
            if (selIdx >= 0) {
                const bool hasWeb = !state.ports[selIdx].webUrl.empty();
                SetupFooter(scene, hasWeb ? L"Open" : L"Details", hasWeb ? L"Enter" : L"Ctrl I",
                            hasWeb ? SceneCommand::OpenService : SceneCommand::OpenServiceDetails, true,
                            L"Actions", L"Ctrl K", SceneCommand::OpenServiceContextMenu, true);
            } else {
                SetupFooter(scene, L"Clear search", L"Esc", SceneCommand::ClearSearch, true,
                            L"Commands", L">", SceneCommand::None, false);
            }
        } else {
            // Normal main view: Pinned, Development, Other, Background (collapsed), Developer Tools.
            std::vector<size_t> pinnedActive;
            std::vector<size_t> unpinnedDev;
            std::vector<size_t> unpinnedOther;
            std::vector<bool> pinMatched(state.pins.Records().size(), false);
            size_t excludedCount = 0;

            for (size_t i = 0; i < state.ports.size(); ++i) {
                const auto& p = state.ports[i];
                const ObservedService* obs = FindObs(state.snapshot, p.serviceKey);
                const bool isUdp = (obs && obs->endpoint.transport == TransportProtocol::Udp);
                if (!state.prefs.showUdpBindings && isUdp) continue;
                if (PortPeekCore::IsExcludedFromPresentation(state.prefs.exclusions, p.processName, p.port)) {
                    ++excludedCount;
                    continue;
                }
                const int m = state.pins.FindMatchIndex(MakePinInput(p, obs));
                if (m >= 0) {
                    pinnedActive.push_back(i);
                    pinMatched[static_cast<size_t>(m)] = true;
                } else if (p.isDevServer) {
                    unpinnedDev.push_back(i);
                } else if (IsOtherForegroundCategory(p)) {
                    unpinnedOther.push_back(i);
                }
            }

            // Apply configured SortOrder cleanly to foreground sections.
            auto sortIndices = [&](std::vector<size_t>& vec) {
                if (state.prefs.sortOrder == PortPeekCore::ServiceSortOrder::DefaultGrouping) return;
                std::sort(vec.begin(), vec.end(), [&](size_t a, size_t b) {
                    const auto& pa = state.ports[a];
                    const auto& pb = state.ports[b];
                    if (state.prefs.sortOrder == PortPeekCore::ServiceSortOrder::PortNumber) {
                        if (pa.port != pb.port) return pa.port < pb.port;
                        return pa.serviceKey < pb.serviceKey;
                    }
                    if (state.prefs.sortOrder == PortPeekCore::ServiceSortOrder::ProjectName) {
                        auto low = [](std::wstring s) {
                            std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                            return s;
                        };
                        const std::wstring ta = low(BuildServiceTitle(pa, FindObs(state.snapshot, pa.serviceKey)));
                        const std::wstring tb = low(BuildServiceTitle(pb, FindObs(state.snapshot, pb.serviceKey)));
                        if (ta != tb) return ta < tb;
                        return pa.port < pb.port;
                    }
                    if (state.prefs.sortOrder == PortPeekCore::ServiceSortOrder::RecentlyObserved) {
                        const uint64_t cta = pa.processIdentity.creationTime;
                        const uint64_t ctb = pb.processIdentity.creationTime;
                        if (cta != ctb) return cta > ctb; // Newest first
                        return pa.port < pb.port;
                    }
                    return false;
                });
            };
            sortIndices(pinnedActive);
            sortIndices(unpinnedDev);
            sortIndices(unpinnedOther);

            // Pinned section (active + unavailable placeholders)
            const bool hasUnavailablePins = std::any_of(pinMatched.begin(), pinMatched.end(), [](bool b) { return !b; });
            if (!pinnedActive.empty() || hasUnavailablePins) {
                addSection(L"Pinned", std::to_wstring(pinnedActive.size()));
                for (size_t idx : pinnedActive) {
                    addServiceRow(idx, true);
                }
                for (size_t pi = 0; pi < state.pins.Records().size(); ++pi) {
                    if (pinMatched[pi]) continue;
                    const auto& rec = state.pins.Records()[pi];
                    SceneNode off;
                    off.kind = NodeKind::ServiceRow;
                    off.command = SceneCommand::TogglePinService;
                    off.extraData = rec.pinId;
                    off.title = rec.displayName.empty() ? (L"Port :" + std::to_wstring(rec.port)) : rec.displayName;
                    off.subtitle = L"Unavailable \u00B7 " + (rec.processName.empty() ? L"not running" : rec.processName);
                    off.rightText = L":" + std::to_wstring(rec.port);
                    off.statusTone = StatusTone::Inactive;
                    off.isPinned = true;
                    off.enabled = true;
                    off.focusable = true;
                    off.rect = { innerL, y, innerR, y + density.serviceRowHeight };
                    off.tooltip = L"Pinned service is not currently listening on :" + std::to_wstring(rec.port) + L". Click to unpin.";
                    off.accessibleName = off.title + L", unavailable pinned service";
                    y += density.serviceRowHeight + 2.0f;
                    scene.nodes.push_back(std::move(off));
                }
            }

            // Development section — omit redundant zero count when empty.
            if (!unpinnedDev.empty() || pinnedActive.empty()) {
                addSection(L"Development", unpinnedDev.empty() ? L"" : std::to_wstring(unpinnedDev.size()));
                if (state.discoveryGeneration == 0 && state.ports.empty()) {
                    addBanner(UiIconId::Refresh, StatusTone::Observed,
                              L"Discovering local services…",
                              L"Reading Windows TCP and UDP bindings.");
                } else if (unpinnedDev.empty()) {
                    addBanner(UiIconId::Info, StatusTone::Inactive,
                              L"No development servers",
                              L"Start a local server to see it here.");
                } else {
                    for (size_t idx : unpinnedDev) {
                        addServiceRow(idx, false);
                    }
                }
            }

            // Other services (databases, caches, local AI, non-dev APIs)
            if (!unpinnedOther.empty()) {
                addSection(L"Other services", std::to_wstring(unpinnedOther.size()));
                for (size_t idx : unpinnedOther) {
                    addServiceRow(idx, false);
                }
            }

            addDivider();

            // Background services — hidden when user disables Show background services
            if (state.prefs.showBackgroundServices) {
                const size_t bgDisplayCount = state.snapshot ? allBgGroups.size() : totalBg;
                const std::wstring bgCountText = (state.snapshot && totalBgBindings > allBgGroups.size())
                    ? (std::to_wstring(allBgGroups.size()) + L" \u00B7 " + std::to_wstring(totalBgBindings) + L" bindings")
                    : std::to_wstring(bgDisplayCount);
                auto& bg = addAction(SceneCommand::ToggleBackgroundExpand, UiIconId::Process,
                                     L"Background services", L"",
                                     bgCountText, L"", true);
                bg.isExpanded = state.backgroundExpanded;
                bg.tooltip = state.snapshot
                    ? (std::to_wstring(allBgGroups.size()) + L" grouped services across " + std::to_wstring(totalBgBindings) + L" raw bindings")
                    : (std::to_wstring(totalBg) + L" background listeners");
                bg.accessibleName = L"Background services, " + bgCountText + (state.backgroundExpanded ? L", expanded" : L", collapsed");
                if (state.backgroundExpanded) {
                    if (state.snapshot) {
                        for (int ci = 0; ci < 9; ++ci) {
                            if (bgCategoryCounts[ci] == 0) continue;
                            const auto cat = static_cast<PortPeekCore::BackgroundCategory>(ci);
                            const std::wstring cntStr = (bgCategoryBindings[ci] > bgCategoryCounts[ci])
                                ? (std::to_wstring(bgCategoryCounts[ci]) + L" / " + std::to_wstring(bgCategoryBindings[ci]))
                                : std::to_wstring(bgCategoryCounts[ci]);
                            auto& cn = addAction(SceneCommand::NavBackgroundCategory, IconForBackgroundCategory(cat),
                                                 PortPeekCore::BackgroundCategoryLabel(cat), L"", cntStr, L"", true);
                            cn.rect.left += 14.0f;
                            cn.extraData = std::to_wstring(ci);
                            cn.tooltip = std::wstring(PortPeekCore::BackgroundCategoryDescription(cat)) +
                                         L"\n" + std::to_wstring(bgCategoryCounts[ci]) + L" groups, " +
                                         std::to_wstring(bgCategoryBindings[ci]) + L" bindings";
                        }
                    } else {
                        auto& ide = addAction(SceneCommand::NavSysIde, UiIconId::Code,
                                              L"IDE & language services", L"", std::to_wstring(bgIdeIdx.size()), L"", true);
                        ide.rect.left += 14.0f;
                        auto& win = addAction(SceneCommand::NavSysWin, UiIconId::Layers,
                                              L"Windows services", L"", std::to_wstring(bgWinIdx.size()), L"", true);
                        win.rect.left += 14.0f;
                        auto& intl = addAction(SceneCommand::NavSysInternal, UiIconId::Process,
                                               L"Background & unknown", L"", std::to_wstring(bgInternalIdx.size()), L"", true);
                        intl.rect.left += 14.0f;
                    }
                }
            }
            if (excludedCount > 0) {
                addAction(SceneCommand::NavExclusionsSettings, UiIconId::Info,
                          std::to_wstring(excludedCount) + (excludedCount == 1 ? L" service hidden by exclusions" : L" services hidden by exclusions"),
                          L"Presentation only \u2014 click to manage or restore", L"Manage", L"", true);
            }

            // Compact Developer Tools entry
            addAction(SceneCommand::NavDeveloperTools, UiIconId::DevTools,
                      L"Developer tools", L"",
                      state.radarScan.totalCollisions > 0
                          ? (std::to_wstring(state.radarScan.totalCollisions) + (state.radarScan.totalCollisions == 1 ? L" PATH note" : L" PATH notes"))
                          : L"",
                      L"", true);

            // Dynamic footer driven by selected service
            const int selIdx = FindPortIndexByKey(state.ports, state.selectedServiceKey);
            if (selIdx >= 0) {
                const auto& sel = state.ports[selIdx];
                const bool hasWeb = !sel.webUrl.empty() && state.discoveryError.empty();
                SetupFooter(scene,
                            hasWeb ? L"Open" : L"Details",
                            hasWeb ? L"Enter" : L"Ctrl I",
                            hasWeb ? SceneCommand::OpenService : SceneCommand::OpenServiceDetails,
                            true,
                            L"Actions", L"Ctrl K",
                            SceneCommand::OpenServiceContextMenu, true);
            } else if (!devIdx.empty()) {
                SetupFooter(scene, L"Refresh", L"F5", SceneCommand::Refresh, true,
                            L"Tools", L"", SceneCommand::NavDeveloperTools, true);
            } else {
                SetupFooter(scene, L"Refresh", L"F5", SceneCommand::Refresh, true,
                            L"Preferences", L"", SceneCommand::NavPreferences, true);
            }
        }
        break;
    }

    case PanelId::BackgroundServices: {
        scene.header.title = state.hasBackgroundCategoryFilter
            ? PortPeekCore::BackgroundCategoryLabel(state.activeBackgroundCategory)
            : L"Background services";
        AppendHeaderButtons(scene, false, true, false);

        // Local search bar inside background inventory (preserves query across details navigation)
        scene.hasSearchBar = true;
        scene.searchRect = { pad, y, w - pad, y + Metrics::SearchHeight };
        scene.searchFocused = state.searchFocused;
        scene.searchEmpty = state.backgroundSearchQuery.empty();
        scene.searchPlaceholder = L"Filter by name, exe, PID, service, port";
        scene.searchText = state.backgroundSearchQuery;
        y += Metrics::SearchHeight + 10.0f;
        scene.searchBottomDip = y;
        scene.scrollTopDip = y;

        const std::wstring qLower = PortPeekCore::ToLowerCopy(state.backgroundSearchQuery);

        if (state.snapshot && !allBgGroups.empty()) {
            if (!state.hasBackgroundCategoryFilter && qLower.empty()) {
                // Evidence-based categories (hide empty) with truthful group & binding counts.
                addSection(L"Categories",
                           std::to_wstring(allBgGroups.size()) + L" groups \u00B7 " + std::to_wstring(totalBgBindings) + L" bindings");
                for (int ci = 0; ci < 9; ++ci) {
                    if (bgCategoryCounts[ci] == 0) continue;
                    const auto cat = static_cast<PortPeekCore::BackgroundCategory>(ci);
                    const std::wstring sub = PortPeekCore::BackgroundCategoryDescription(cat);
                    const std::wstring cntStr = (bgCategoryBindings[ci] > bgCategoryCounts[ci])
                        ? (std::to_wstring(bgCategoryCounts[ci]) + L" / " + std::to_wstring(bgCategoryBindings[ci]))
                        : std::to_wstring(bgCategoryCounts[ci]);
                    auto& cn = addAction(SceneCommand::NavBackgroundCategory, IconForBackgroundCategory(cat),
                                         PortPeekCore::BackgroundCategoryLabel(cat), sub, cntStr, L"", true);
                    cn.extraData = std::to_wstring(ci);
                    cn.tooltip = std::wstring(PortPeekCore::BackgroundCategoryLabel(cat)) + L"\n" +
                                 std::to_wstring(bgCategoryCounts[ci]) + L" grouped entries across " +
                                 std::to_wstring(bgCategoryBindings[ci]) + L" raw bindings";
                }
                SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
            } else {
                // Filtered grouped rows (expandable into individual bindings).
                std::vector<const PortPeekCore::GroupedBackgroundEntry*> matched;
                size_t matchedBindings = 0;
                for (const auto& g : allBgGroups) {
                    if (state.hasBackgroundCategoryFilter && g.category != state.activeBackgroundCategory) continue;
                    if (!MatchesBackgroundQuery(g, qLower)) continue;
                    matched.push_back(&g);
                    matchedBindings += g.serviceKeys.size();
                }
                const std::wstring countStr = (matchedBindings > matched.size())
                    ? (std::to_wstring(matched.size()) + (matched.size() == 1 ? L" group \u00B7 " : L" groups \u00B7 ") +
                       std::to_wstring(matchedBindings) + L" bindings")
                    : std::to_wstring(matched.size());
                addSection(qLower.empty() ? L"Grouped endpoints" : L"Matching endpoints", countStr);
                if (matched.empty()) {
                    addBanner(UiIconId::Search, StatusTone::Inactive,
                              L"No matching background services",
                              L"Try an executable name, Windows service, PID, publisher or port.");
                } else {
                    for (const auto* g : matched) {
                        addGroupedRow(*g);
                    }
                }
                SetupFooter(scene, L"Details", L"Ctrl I", SceneCommand::OpenServiceDetails, !matched.empty(),
                            L"Actions", L"Ctrl K", SceneCommand::OpenServiceContextMenu, !matched.empty());
            }
        } else {
            addAction(SceneCommand::NavSysIde, UiIconId::Code, L"IDE & language services", L"Editors, LSP servers and dev helpers",
                      std::to_wstring(bgIdeIdx.size()), L"", true);
            addAction(SceneCommand::NavSysWin, UiIconId::Layers, L"Windows services", L"System daemons and OS listeners",
                      std::to_wstring(bgWinIdx.size()), L"", true);
            addAction(SceneCommand::NavSysInternal, UiIconId::Process, L"Background & unknown", L"Unclassified and background apps",
                      std::to_wstring(bgInternalIdx.size()), L"", true);
            SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        }
        break;
    }

    case PanelId::SysIdeTools:
    case PanelId::SysWinServices:
    case PanelId::SysInternal: {
        const std::vector<size_t>* list = &bgInternalIdx;
        if (state.panel == PanelId::SysIdeTools) { scene.header.title = L"IDE & language services"; list = &bgIdeIdx; }
        else if (state.panel == PanelId::SysWinServices) { scene.header.title = L"Windows services"; list = &bgWinIdx; }
        else { scene.header.title = L"Background & unknown"; list = &bgInternalIdx; }
        AppendHeaderButtons(scene, false, true, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (list->empty()) {
            addBanner(UiIconId::Info, StatusTone::Inactive, L"No listeners in this category");
        } else if (state.snapshot) {
            std::vector<ObservedService> subObs;
            subObs.reserve(list->size());
            for (size_t idx : *list) {
                if (const auto* obs = FindObs(state.snapshot, state.ports[idx].serviceKey)) subObs.push_back(*obs);
            }
            const auto grouped = PortPeekCore::BuildGroupedBackgroundEntries(subObs, false);
            for (const auto& g : grouped) addGroupedRow(g);
        } else {
            for (size_t idx : *list) {
                addServiceRow(idx, false);
            }
        }
        SetupFooter(scene, L"Details", L"Ctrl I", SceneCommand::OpenServiceDetails, !list->empty(),
                    L"Actions", L"Ctrl K", SceneCommand::OpenServiceContextMenu, !list->empty());
        break;
    }

    case PanelId::ServiceDetails: {
        scene.header.title = L"Service details";
        AppendHeaderButtons(scene, false, true, false);
        scene.scrollTopDip = scene.headerBottomDip;
        const int idx = FindPortIndexByKey(state.ports, state.detailsServiceKey);
        if (idx < 0) {
            addBanner(UiIconId::Info, StatusTone::Inactive, L"Service no longer available",
                      L"This listener exited or changed owner since it was selected.");
            SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
            break;
        }
        const auto& p = state.ports[idx];
        const ObservedService* obs = FindObs(state.snapshot, p.serviceKey);
        StatusTone tone = StatusTone::Observed;
        std::wstring statusExplain;
        ClassifyStatusDisplay(p, obs, tone, statusExplain);

        const std::wstring exeDisplay = (!p.processName.empty() && !PortPeekCore::EqualsIgnoreCase(p.processName, L"Unknown process"))
            ? p.processName
            : ((obs && !obs->process.snapshotExeName.empty()) ? obs->process.snapshotExeName : L"Unavailable");

        // 1. OVERVIEW
        addSection(L"Overview");
        addMeta(L"Friendly name", BuildServiceTitle(p, obs), false, StatusTone::None, false, BuildServiceTitle(p, obs));
        addMeta(L"Executable", exeDisplay, true, StatusTone::None, false, exeDisplay == L"Unavailable" ? L"" : exeDisplay);
        addMeta(L"Classification", obs
            ? PortPeekCore::BackgroundCategoryLabel(PortPeekCore::ClassifyBackgroundCategory(*obs))
            : ServiceCategoryLabel(p.category));
        if (obs) {
            addMeta(L"Confidence", PortPeekCore::IdentityConfidenceLabel(obs->process.identityConfidence), false,
                    obs->process.identityConfidence == PortPeekCore::IdentityConfidence::Verified ? StatusTone::VerifiedHttp : StatusTone::None);
            addMeta(L"Access status", PortPeekCore::OwnershipStatusLabel(obs->ownership));
        }
        const bool showHttpStatus = !obs || obs->classification.webCapable ||
            obs->protocol.status != ProtocolVerification::Unverified;
        if (showHttpStatus) {
            addMeta(L"HTTP status", statusExplain, false, tone);
        }

        // 2. PROCESS
        addDivider();
        addSection(L"Process");
        addMeta(L"PID", p.pid > 0 ? std::to_wstring(p.pid) : L"Unavailable", p.pid > 0, StatusTone::None, false,
                p.pid > 0 ? std::to_wstring(p.pid) : L"");
        if (obs && obs->process.parentAvailable && obs->process.parentPid > 0) {
            std::wstring pp = std::to_wstring(obs->process.parentPid);
            if (!obs->process.parentName.empty()) pp += L" (" + obs->process.parentName + L")";
            addMeta(L"Parent process", pp, true);
        }
        if (obs && obs->process.ageAvailable) {
            addMeta(L"Running duration", FormatUptimeHuman(obs->process.processAgeSeconds), true);
        }
        if (!p.processIdentity.imagePath.empty()) {
            addMeta(L"Executable path", p.processIdentity.imagePath, true, StatusTone::None, true, p.processIdentity.imagePath);
            auto& rev = addAction(SceneCommand::RevealToolchainBinary, UiIconId::Folder,
                                  L"Reveal executable in Explorer", L"", L"", L"", false, false, true);
            rev.extraData = p.processIdentity.imagePath;
        }
        if (obs && obs->process.exeMetadata.available) {
            const auto& md = obs->process.exeMetadata;
            if (!md.productName.empty()) addMeta(L"Product", md.productName);
            if (!md.companyName.empty()) addMeta(L"Company", md.companyName);
            const std::wstring ver = !md.productVersion.empty() ? md.productVersion : md.fileVersion;
            if (!ver.empty()) addMeta(L"Version", ver, true);
        }
        if (!p.projectFolder.empty()) {
            addMeta(L"Workspace", p.projectFolder, true, StatusTone::None, true, p.projectFolder);
        }

        // 3. NETWORK
        addDivider();
        addSection(L"Network");
        const auto transport = obs ? obs->endpoint.transport : TransportProtocol::Tcp;
        addMeta(L"Port", L":" + std::to_wstring(p.port), true, StatusTone::None, false, std::to_wstring(p.port));
        addMeta(L"Transport", obs ? PortPeekCore::BindingTypeLabel(obs->endpoint.bindingType) : L"TCP listener");
        if (obs) {
            addMeta(L"Address family", PortPeekCore::AddressFamilyLabel(obs->endpoint.addressFamily));
        }
        const std::wstring localAddr = (obs && !obs->endpoint.address.empty()) ? obs->endpoint.address : p.bindingLabel;
        addMeta(L"Binding address", localAddr, true, StatusTone::None, false, localAddr);
        addMeta(L"Binding scope", obs ? PortPeekCore::BindingScopeLabel(obs->endpoint.Scope()) : L"Unknown");
        addMeta(L"LAN eligibility", obs ? PortPeekCore::LanEligibilityLabel(obs->lan.eligibility) : (p.lanUrl.empty() ? L"Loopback-only" : L"Candidate available"));
        if (const wchar_t* hint = PortPeekCore::WeakProtocolHint(transport, p.port); hint && *hint) {
            addMeta(L"Port hint", hint);
        }

        // 4. WINDOWS SERVICES (only when SCM-associated)
        if (obs && !obs->process.windowsServices.empty()) {
            addDivider();
            addSection(L"Windows services", std::to_wstring(obs->process.windowsServices.size()));
            if (obs->process.windowsServices.size() > 1) {
                addBanner(UiIconId::Info, StatusTone::Observed,
                          L"Shared service host",
                          L"Multiple Windows services share this PID. PortPeek cannot attribute a single binding to one service.");
            }
            for (const auto& svc : obs->process.windowsServices) {
                const std::wstring label = !svc.displayName.empty() ? svc.displayName : svc.serviceName;
                addMeta(svc.serviceName, label, false, StatusTone::None, false, svc.serviceName);
                auto descIt = state.serviceDescriptions.find(svc.serviceName);
                if (descIt != state.serviceDescriptions.end() && !descIt->second.empty()) {
                    SceneNode dt;
                    dt.kind = NodeKind::TextBlock;
                    dt.title = descIt->second;
                    dt.wordWrap = true;
                    const float th = EstimateWrappedHeight(measureRenderer, descIt->second, TextRole::Secondary, innerW - 16.0f, 22.0f, 6.0f);
                    dt.rect = { innerL + 6.0f, y, innerR - 6.0f, y + th };
                    y += th + 4.0f;
                    scene.nodes.push_back(std::move(dt));
                }
            }
        }

        // 5. RESOURCES
        const bool hasMem = (obs && obs->process.resources.memoryAvailable) || p.memoryMb > 0;
        const bool hasCpu = obs && obs->process.resources.cpuAvailable;
        const bool hasThreads = obs && obs->process.threadCountAvailable && obs->process.threadCount > 0;
        if (hasMem || hasCpu || hasThreads) {
            addDivider();
            addSection(L"Resources");
            if (obs && obs->process.resources.memoryAvailable) {
                addMeta(L"Working set", FormatBytesHuman(obs->process.resources.workingSetBytes), true);
                addMeta(L"Private memory", FormatBytesHuman(obs->process.resources.privateBytes), true);
            } else if (p.memoryMb > 0) {
                addMeta(L"Memory", std::to_wstring(p.memoryMb) + L" MB", true);
            }
            if (hasCpu) {
                wchar_t cpuBuf[32]{};
                swprintf_s(cpuBuf, L"%.1f%%", obs->process.resources.cpuPercent);
                addMeta(L"CPU", cpuBuf, true);
            }
            if (hasThreads) {
                addMeta(L"Threads", std::to_wstring(obs->process.threadCount), true);
            }
        }

        // 6. IDENTIFICATION EVIDENCE
        if (obs) {
            addDivider();
            addSection(L"Identification");
            std::wstring evidence;
            if (obs->ownership == OwnershipStatus::Verified) evidence += L"Process info query; ";
            if (!obs->process.snapshotExeName.empty()) evidence += L"Windows process list; ";
            if (!obs->process.windowsServices.empty()) evidence += L"Windows service list; ";
            if (obs->process.exeMetadata.available) evidence += L"Executable metadata; ";
            if (obs->process.packagedApp.available) evidence += L"Packaged app identity; ";
            if (evidence.empty()) evidence = L"Socket table only";
            else if (evidence.size() >= 2 && evidence.substr(evidence.size() - 2) == L"; ") evidence.resize(evidence.size() - 2);
            addMeta(L"Evidence", evidence);
            if (!obs->process.accessStatusReason.empty()) {
                addMeta(L"Access note", obs->process.accessStatusReason);
            }
            if (!p.processIdentity.HasStableIdentity()) {
                addMeta(L"Stop safety", L"Read-only (no verified creation time)");
            }
        }

        if (p.canVerify) {
            addDivider();
            addAction(SceneCommand::VerifyService, UiIconId::Refresh,
                      L"Verify HTTP(S) & sample resources",
                      L"Explicit local check \u2014 never run automatically", L"", L"", false, false, true).portIndex = static_cast<size_t>(idx);
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true,
                    L"Actions", L"Ctrl K", SceneCommand::OpenServiceContextMenu, true);
        break;
    }

    case PanelId::ContextualActions: {
        const int idx = FindPortIndexByKey(state.ports, state.contextServiceKey);
        if (idx < 0) {
            scene.header.title = L"Actions";
            AppendHeaderButtons(scene, false, false, false);
            scene.scrollTopDip = scene.headerBottomDip;
            addBanner(UiIconId::Warning, StatusTone::Warning, L"Service no longer running",
                      L"Refresh the list before running an action.");
            SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
            break;
        }
        const auto& p = state.ports[idx];
        const ObservedService* obs = FindObs(state.snapshot, p.serviceKey);
        scene.header.title = BuildServiceTitle(p) + L"  :" + std::to_wstring(p.port);
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        const bool isPinned = state.pins.IsPinned(MakePinInput(p, obs));
        const auto caps = BuildActionCaps(p, obs, isPinned, !state.discoveryError.empty());
        const auto actions = BuildServiceActions(caps);

        ActionCategory lastCat = ActionCategory::Open;
        bool firstCat = true;
        for (const auto& act : actions) {
            if (firstCat || act.category != lastCat) {
                if (!firstCat) addDivider();
                addSection(ActionCategoryLabel(act.category));
                lastCat = act.category;
                firstCat = false;
            }
            auto& n = addAction(SceneCommand::ExecuteActionId, act.icon, act.label,
                                act.enabled ? L"" : act.disabledReason,
                                L"", act.shortcut, false, act.isDestructive, act.enabled);
            n.actionId = act.id;
            n.portIndex = static_cast<size_t>(idx);
            n.serviceKey = p.serviceKey;
            n.disabledReason = act.disabledReason;
        }
        SetupFooter(scene, L"Run action", L"Enter", SceneCommand::None, true,
                    L"Close", L"Esc", SceneCommand::Back, true);
        break;
    }

    case PanelId::DeveloperTools: {
        scene.header.title = L"Developer tools";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        addSection(L"Utilities");
        addAction(SceneCommand::OpenMobileCanvas, UiIconId::Device,
                  L"Floating Mobile Canvas", L"Preview local web service in mobile frame", L"", L"Win+Alt+M", false, false, true);
        addAction(SceneCommand::NavFreePortFinder, UiIconId::Search,
                  L"Free Port Finder", L"Check local TCP availability and nearby ports", L"", L"", true);
        addAction(SceneCommand::NavPortWatches, UiIconId::Info,
                  L"Port Watches", L"Notify on occupied, available, or owner change",
                  state.watches.empty() ? L"" : std::to_wstring(state.watches.size()), L"", true);
        addAction(SceneCommand::NavRecentHistory, UiIconId::Layers,
                  L"Recent Services", state.prefs.historyEnabled ? L"Opt-in local dev service history" : L"Disabled by default",
                  L"", L"", true);
        addAction(SceneCommand::NavToolchainRadar, UiIconId::Layers,
                  L"Toolchain & PATH Radar", L"Inspect resolved binaries and PATH order",
                  state.radarScan.totalCollisions > 0
                      ? (std::to_wstring(state.radarScan.totalCollisions) + (state.radarScan.totalCollisions == 1 ? L" shadowed" : L" shadowed"))
                      : (state.radarScan.totalToolsFound > 0 ? (std::to_wstring(state.radarScan.totalToolsFound) + L" found") : L""),
                  L"", true);
        addAction(SceneCommand::NavTestOnPhone, UiIconId::QrCode,
                  L"Test on Phone (LAN QR)", L"Generate QR code for LAN-bound web servers", L"", L"", true);
        addAction(SceneCommand::NavPublicTunnel, UiIconId::Tunnel,
                  L"Public Tunnel", L"Share via Cloudflare or copy CLI command",
                  state.tunnelStatus.isRunning ? L"Active" : L"", L"", true);
        addAction(SceneCommand::NavPortAliases, UiIconId::Pin,
                  L"Port Aliases (.portpeek)", L"View workspace, user and example labels", L"", L"", true);
        addAction(SceneCommand::NavEpheSessions, UiIconId::Device,
                  L"Ephe Sessions",
                  state.epheSessions.empty() ? L"Discover optional Ephe desktop sessions" : (std::to_wstring(state.epheSessions.size()) + L" session(s)"),
                  L"", L"", true);

        addDivider();
        addSection(L"Workspace & export");
        bool hasFolders = false;
        for (size_t idx : devIdx) {
            const auto& p = state.ports[idx];
            if (p.projectFolder.empty()) continue;
            hasFolders = true;
            auto& vs = addAction(SceneCommand::OpenInVsCode, UiIconId::Code,
                                 L"Open " + BuildServiceTitle(p) + L" in VS Code", p.projectFolder, L"", L"", false, false, true, true);
            vs.targetFolder = p.projectFolder;
            auto& tm = addAction(SceneCommand::OpenInTerminal, UiIconId::Terminal,
                                 L"Open " + BuildServiceTitle(p) + L" in Terminal", p.projectFolder, L"", L"", false, false, true, true);
            tm.targetFolder = p.projectFolder;
        }
        (void)hasFolders;
        addAction(SceneCommand::CopyAllMarkdown, UiIconId::Copy,
                  L"Copy all dev ports as Markdown", L"Formatted summary to clipboard", L"", L"", false, false, !devIdx.empty());

        addDivider();
        addSection(L"Process control");
        addAction(SceneCommand::NavStopProcess, UiIconId::Stop,
                  L"Stop Process / Free Port…", L"Safe identity-validated review workflow", L"", L"", true, true);
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::BrowserPicker: {
        scene.header.title = L"Open :" + std::to_wstring(state.browserPickerPort) + L" with…";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addAction(SceneCommand::OpenWithBrowser, UiIconId::Browser, L"System default browser", L"Use Windows default handler");
        for (const auto& b : state.installedBrowsers) {
            auto& n = addAction(SceneCommand::OpenWithBrowser, UiIconId::OpenExternal, b.name, b.exePath, L"", L"", false, false, true, true);
            n.extraData = b.exePath;
        }
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::BrowserSettings: {
        scene.header.title = L"Browser selection";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        auto& d = addAction(SceneCommand::SetBrowserModeDefault, UiIconId::Browser, L"System default browser");
        d.isChecked = (state.browserMode == ConfigManager::BrowserMode::SystemDefault);
        auto& a = addAction(SceneCommand::SetBrowserModeAlwaysAsk, UiIconId::OpenExternal, L"Always ask (browser picker)");
        a.isChecked = (state.browserMode == ConfigManager::BrowserMode::AlwaysAsk);
        addDivider();
        addSection(L"Installed browsers");
        for (const auto& b : state.installedBrowsers) {
            auto& n = addAction(SceneCommand::SetBrowserModeCustom, UiIconId::Browser, b.name, b.exePath, L"", L"", false, false, true, true);
            n.isChecked = (state.browserMode == ConfigManager::BrowserMode::CustomBrowser && state.customBrowserPath == b.exePath);
            n.extraData = b.exePath;
            n.targetFolder = b.name;
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::SelectPhonePort: {
        scene.header.title = L"Test on phone";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addSection(L"Select a LAN-eligible service");
        int count = 0;
        for (size_t i = 0; i < state.ports.size(); ++i) {
            const auto& p = state.ports[i];
            if (p.lanUrl.empty()) continue;
            auto& n = addAction(SceneCommand::SelectPhonePort, UiIconId::QrCode,
                                BuildServiceTitle(p) + L" (:" + std::to_wstring(p.port) + L")",
                                p.lanUrl, L"", L"", true);
            n.portIndex = i;
            n.extraData = p.lanUrl;
            ++count;
        }
        if (count == 0) {
            addBanner(UiIconId::Info, StatusTone::Inactive, L"No LAN-eligible servers",
                      L"Loopback-only bindings (127.0.0.1 / ::1) cannot be reached from a phone. Bind to 0.0.0.0 or a LAN interface.");
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::TestOnPhone: {
        scene.header.title = state.phoneTargetPort > 0
            ? (L"Test on phone  :" + std::to_wstring(state.phoneTargetPort))
            : L"Test on phone";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        const auto& eval = state.lanEvaluation;
        const bool hasEval = !eval.headline.empty();

        if (!state.phoneTargetName.empty()) {
            addMeta(L"Service", state.phoneTargetName + (state.phoneTargetPort > 0 ? (L" (:" + std::to_wstring(state.phoneTargetPort) + L")") : L""), false);
        }

        if (hasEval && eval.status == PortPeekCore::LanShareStatus::LocalhostOnly) {
            addBanner(UiIconId::Info, StatusTone::Observed,
                      eval.headline, eval.detail);
            if (eval.guidance.recognized && !eval.guidance.exampleCommand.empty()) {
                addDivider();
                addSection(eval.guidance.frameworkName + L" LAN example");
                auto& copyCmd = addAction(SceneCommand::CopyLanBindCommand, UiIconId::Copy,
                                          L"Copy example command", eval.guidance.exampleCommand,
                                          L"", L"", false, false, true, true);
                copyCmd.extraData = eval.guidance.exampleCommand;
                addBanner(UiIconId::Info, StatusTone::Inactive,
                          L"Manual change required",
                          eval.guidance.note + L" PortPeek never modifies your server configuration.");
            }
        } else if (hasEval && (eval.status == PortPeekCore::LanShareStatus::NetworkUnavailable ||
                               eval.status == PortPeekCore::LanShareStatus::InterfaceUnavailable)) {
            addBanner(UiIconId::Network, StatusTone::Warning,
                      eval.headline, eval.detail);
        } else if (state.phoneTargetLanUrl.empty()) {
            addBanner(UiIconId::Info, StatusTone::Observed,
                      L"This server is only available on this computer.",
                      L"Loopback-only bindings cannot be reached from a phone. Bind to 0.0.0.0 to expose it on your local network.");
        } else {
            if (hasEval && !eval.selectedAdapterLabel.empty()) {
                addMeta(L"Interface", eval.selectedAdapterLabel, false);
            }
            auto& copy = addAction(SceneCommand::CopyLanUrl, UiIconId::Copy,
                                   L"Copy LAN URL", state.phoneTargetLanUrl, L"", L"", false, false, true, true);
            copy.extraData = state.phoneTargetLanUrl;
            y += 6.0f;

            if (state.qrMatrix.size > 0) {
                const float qrCardSz = 224.0f;
                const float qrLeft = (w - qrCardSz) * 0.5f;
                SceneNode qrNode;
                qrNode.kind = NodeKind::QrBlock;
                qrNode.rect = { qrLeft, y, qrLeft + qrCardSz, y + qrCardSz };
                qrNode.accessibleName = L"QR code for " + state.phoneTargetLanUrl;
                scene.qrMatrix = state.qrMatrix;
                scene.qrRect = qrNode.rect;
                y += qrCardSz + 10.0f;
                scene.nodes.push_back(std::move(qrNode));
            }

            if (hasEval && eval.eligibleCandidates.size() > 1) {
                addDivider();
                addSection(L"Network interfaces", std::to_wstring(eval.eligibleCandidates.size()));
                for (const auto& cand : eval.eligibleCandidates) {
                    const std::wstring kindLbl = PortPeekCore::LanInterfaceKindLabel(cand.kind);
                    std::wstring label = kindLbl;
                    if (!cand.adapterName.empty() && _wcsicmp(cand.adapterName.c_str(), kindLbl.c_str()) != 0) {
                        label += L" \u00B7 " + cand.adapterName;
                    }
                    auto& ifaceRow = addAction(SceneCommand::SelectLanInterface, UiIconId::Network,
                                               label, cand.address, L"", L"", false, false, true, true);
                    ifaceRow.isChecked = (cand.address == eval.selectedAddress);
                    ifaceRow.extraData = cand.address;
                }
            }

            addBanner(UiIconId::Info, eval.hasHttpsNotice ? StatusTone::Warning : StatusTone::Observed,
                      eval.hasHttpsNotice ? L"HTTPS certificate notice \u2014 reachability not verified"
                                          : L"Candidate URL \u2014 reachability not verified",
                      hasEval ? eval.detail
                              : L"Connect your phone to the same Wi-Fi/LAN. Windows Firewall must allow inbound traffic on this port.");
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true,
                    state.phoneTargetLanUrl.empty() ? L"" : L"Copy URL", L"",
                    state.phoneTargetLanUrl.empty() ? SceneCommand::None : SceneCommand::CopyLanUrl,
                    !state.phoneTargetLanUrl.empty());
        break;
    }

    case PanelId::PublicTunnel: {
        scene.header.title = L"Public tunnel";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        const int selIdx = FindPortIndexByKey(state.ports, state.selectedServiceKey);
        const ListeningPort* target = (selIdx >= 0) ? &state.ports[selIdx] : nullptr;
        PortPeekCore::TunnelDestinationResult destRes;
        bool hasValidTarget = false;
        std::wstring targetBlockReason;
        std::wstring targetLabel;

        if (target) {
            targetLabel = BuildServiceTitle(*target);
            const PortPeekCore::ObservedService* targetObs = state.snapshot ? state.snapshot->FindService(target->serviceKey) : nullptr;
            const bool isUdp = (!target->listeners.empty() && PortPeekCore::EqualsIgnoreCase(target->listeners.front().protocol, L"udp"));
            const bool isDb = (target->category == PortPeekCore::ServiceCategory::Database ||
                               target->category == PortPeekCore::ServiceCategory::CacheOrMessageBroker);
            const bool isSys = (target->category == PortPeekCore::ServiceCategory::WindowsSystemService);
            const bool hasWeb = !target->webUrl.empty();
            const uint32_t ownerPid = target->processIdentity.pid ? target->processIdentity.pid : target->pid;
            const uint64_t ownerCt = target->processIdentity.creationTime;

            const auto elig = PortPeekCore::EvaluateTunnelEligibility(target->port, isUdp, isDb, isSys, hasWeb);
            if (!elig.eligible) {
                targetBlockReason = elig.reason;
            } else if (ownerPid == 0 || ownerCt == 0) {
                targetBlockReason = L"Verified process identity (PID and creation time) is unavailable.";
            } else if (target->listeners.empty()) {
                targetBlockReason = L"No verified binding address is available for this service.";
            } else {
                const auto& ep = target->listeners.front();
                const bool isIpv6 = PortPeekCore::EqualsIgnoreCase(ep.addressFamily, L"ipv6") || (ep.address.find(L':') != std::wstring::npos);
                destRes = PortPeekCore::ResolveTunnelDestination(
                    target->protocol == L"https", isUdp, isIpv6, ep.address, ep.scopeId, ep.port);
                if (!destRes.valid) {
                    targetBlockReason = destRes.reason;
                } else {
                    hasValidTarget = true;
                }
            }
            (void)targetObs;
        } else {
            targetBlockReason = L"Select a specific local web service first. Port-only public tunneling is disabled.";
        }

        const auto& ts = state.tunnelStatus;
        if (ts.lifecycle == PortPeekCore::TunnelLifecycleState::Starting ||
            ts.lifecycle == PortPeekCore::TunnelLifecycleState::WaitingForUrl ||
            ts.lifecycle == PortPeekCore::TunnelLifecycleState::Stopping) {
            addBanner(UiIconId::Tunnel, StatusTone::Observed,
                      std::wstring(PortPeekCore::TunnelStateLabel(ts.lifecycle)) + L" (:" + std::to_wstring(ts.port) + L")",
                      ts.statusDetail.empty() ? L"Waiting for provider to assign a public URL\u2026" : ts.statusDetail);
            addMeta(L"Provider", ts.provider.empty() ? L"Cloudflare Quick Tunnel" : ts.provider, false);
            addMeta(L"Local target", ts.localDestination, true);
            addDivider();
            addAction(SceneCommand::StopActiveTunnel, UiIconId::Stop,
                      L"Cancel tunnel", L"Stops the PortPeek-owned provider process", L"", L"", false, true);
        } else if (ts.lifecycle == PortPeekCore::TunnelLifecycleState::Running) {
            const uint64_t secs = ts.elapsedMs / 1000;
            const std::wstring elapsed = std::to_wstring(secs / 60) + L":" + (secs % 60 < 10 ? L"0" : L"") + std::to_wstring(secs % 60);
            addBanner(UiIconId::Tunnel, StatusTone::Warning,
                      L"Public tunnel running on :" + std::to_wstring(ts.port),
                      ts.connectionReportedByProvider
                          ? L"Provider reports connection established. External reachability is not independently verified."
                          : L"Public URL assigned. Waiting for provider connection confirmation.");
            addMeta(L"Local target", ts.localDestination, true);
            addMeta(L"Elapsed", elapsed, true);
            addDivider();
            auto& copyUrl = addAction(SceneCommand::CopyTunnelPublicUrl, UiIconId::Copy,
                                      L"Copy public URL", ts.publicUrl, L"", L"", false, false, !ts.publicUrl.empty(), true);
            copyUrl.extraData = ts.publicUrl;
            auto& openUrl = addAction(SceneCommand::OpenTunnelPublicUrl, UiIconId::OpenExternal,
                                      L"Open public URL in browser", ts.publicUrl, L"", L"", false, false, !ts.publicUrl.empty(), true);
            openUrl.extraData = ts.publicUrl;
            addAction(SceneCommand::StopActiveTunnel, UiIconId::Stop,
                      L"Stop tunnel", L"Stops only the PortPeek-owned tunnel session", L"", L"", false, true);
        } else {
            if (ts.lifecycle == PortPeekCore::TunnelLifecycleState::Failed && !ts.errorMessage.empty()) {
                addBanner(UiIconId::Error, StatusTone::Error, L"Tunnel failed", ts.errorMessage);
            } else if (ts.lifecycle == PortPeekCore::TunnelLifecycleState::Stopped) {
                addBanner(UiIconId::Check, StatusTone::Observed, L"Tunnel stopped", L"The managed public tunnel is no longer active.");
            }
            addBanner(UiIconId::Warning, StatusTone::Warning,
                      L"Public exposure notice",
                      L"Starting a tunnel exposes the exact approved local endpoint publicly. Nothing starts until you confirm below.");
            if (hasValidTarget && target) {
                addMeta(L"Selected service", targetLabel + L" (:" + std::to_wstring(target->port) + L")", false);
                addMeta(L"Exact target", destRes.destinationUrl, true);
                if (destRes.isWildcard) {
                    addMeta(L"Binding", target->listeners.front().address + L" (wildcard)", false);
                }
                addMeta(L"Provider", ts.providerInstalled ? L"Cloudflare Quick Tunnel (cloudflared)" : L"cloudflared not installed", false);
                addDivider();
                if (ts.providerInstalled) {
                    auto& start = addAction(SceneCommand::StartCloudflareTunnel, UiIconId::Tunnel,
                                            L"Start Cloudflare Quick Tunnel",
                                            L"Confirm exposure of " + destRes.destinationUrl, L"", L"", false, false, true);
                    start.serviceKey = target->serviceKey;
                    start.extraData = destRes.destinationUrl;
                } else {
                    addBanner(UiIconId::Info, StatusTone::Inactive,
                              L"cloudflared not found on trusted PATH",
                              L"Install cloudflared for managed quick tunnels. PortPeek never silently runs npx or downloads packages.");
                }

                addDivider();
                addSection(L"Manual CLI commands");
                const std::wstring cfCmd = TunnelManager::GetCloudflareCliCommandForDestination(destRes.destinationUrl);
                auto& cf = addAction(SceneCommand::CopyTunnelCliCommand, UiIconId::Copy,
                                     L"Copy Cloudflare command", cfCmd, L"", L"", false, false, true, true);
                cf.extraData = cfCmd;

                const std::wstring ltCmd = TunnelManager::GetLocaltunnelCliCommand(target->port);
                auto& lt = addAction(SceneCommand::CopyTunnelCliCommand, UiIconId::Copy,
                                     L"Copy Localtunnel command (manual only)", ltCmd, L"", L"", false, false, true, true);
                lt.extraData = ltCmd;
            } else {
                addBanner(UiIconId::Info, StatusTone::Inactive,
                          L"No verified tunnel target selected", targetBlockReason);
            }
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::ToolchainRadar: {
        scene.header.title = state.toolsLoading ? L"Toolchain Radar (scanning\u2026)" : L"Toolchain & PATH Radar";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (state.radarScan.totalCollisions > 0) {
            addBanner(UiIconId::Warning, StatusTone::Warning,
                      std::to_wstring(state.radarScan.totalCollisions) + L" shadowed Store alias(es)",
                      L"A Windows Store execution alias precedes another installation in PATH.");
        } else {
            addBanner(UiIconId::Check, StatusTone::VerifiedHttp,
                      state.radarScan.summaryText.empty() ? L"Passive PATH scan" : state.radarScan.summaryText,
                      L"Metadata-only scan; CLI version commands are not executed automatically. Multiple installs are not automatically conflicts.");
        }
        const auto& pd = state.radarScan.pathDiagnostics;
        if (pd.duplicateEntries > 0 || pd.missingDirs > 0) {
            addMeta(L"PATH entries",
                    L"Machine " + std::to_wstring(pd.machineEntries) +
                    L" \u00B7 User " + std::to_wstring(pd.userEntries) +
                    L" \u00B7 Dup " + std::to_wstring(pd.duplicateEntries) +
                    L" \u00B7 Missing " + std::to_wstring(pd.missingDirs), true);
        }
        addAction(SceneCommand::CopyRadarAudit, UiIconId::Copy, L"Copy audit report (Markdown)");
        addAction(SceneCommand::OpenEnvVariables, UiIconId::Settings, L"Open Environment Variables");
        if (!state.radarScan.tools.empty()) {
            for (const auto& t : state.radarScan.tools) {
                if (t.isInstalled && !t.activePath.empty()) {
                    auto& cp = addAction(SceneCommand::CopyRadarPath, UiIconId::Copy,
                                         L"Copy active " + t.name + L" path", t.activePath, L"", L"", false, false, true, true);
                    cp.extraData = t.activePath;
                    break;
                }
            }
        }
        addDivider();
        addSection(L"Toolchains", std::to_wstring(state.radarScan.totalToolsFound) + L" found");
        for (const auto& tool : state.radarScan.tools) {
            if (tool.isInstalled) {
                std::wstring rightTxt;
                StatusTone tone = StatusTone::Observed;
                if (tool.status == ToolchainRadar::ToolResolutionStatus::Shadowed) {
                    rightTxt = L"Shadowed";
                    tone = StatusTone::Warning;
                } else if (tool.status == ToolchainRadar::ToolResolutionStatus::StoreAlias) {
                    rightTxt = L"Store alias";
                    tone = StatusTone::Observed;
                } else if (tool.hasMultipleInstalls) {
                    rightTxt = std::to_wstring(tool.allPaths.size()) + L" installs";
                    tone = StatusTone::Observed;
                }
                const std::wstring title = tool.name +
                    (tool.activeVersion.empty() ? L"" : (L" \u00B7 " + tool.activeVersion));
                auto& n = addAction(SceneCommand::RevealToolchainBinary,
                                    UiIconId::DevTools,
                                    title, tool.activePath, rightTxt, L"",
                                    false, false, true, true);
                n.extraData = tool.activePath;
                n.statusTone = tone;
                n.tooltip = tool.name + L"\nActive: " + tool.activePath +
                            (tool.pathScope.empty() ? L"" : (L"\nScope: " + tool.pathScope)) +
                            (tool.additionalPaths.empty() ? L"" : (L"\nAdditional: " + std::to_wstring(tool.additionalPaths.size()) + L" path(s)")) +
                            (tool.warningMessage.empty() ? L"" : (L"\n" + tool.warningMessage));
            } else {
                addAction(SceneCommand::None, UiIconId::Info, tool.name,
                          L"Not found in PATH (" + tool.primaryBinary + L")", L"", L"", false, false, false);
            }
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::PortAliases: {
        scene.header.title = L"Port aliases";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addAction(SceneCommand::AddAliasPrompt, UiIconId::Pin, L"Add alias\u2026",
                  L"Create a custom port label for this workspace or computer");
        addAction(SceneCommand::ReloadAliases, UiIconId::Refresh, L"Reload alias configuration");
        if (!state.userAliasConfigPath.empty()) {
            auto& openCfg = addAction(SceneCommand::OpenAliasConfigLocation, UiIconId::Folder,
                                      L"Open user config location", state.userAliasConfigPath, L"", L"", false, false, true, true);
            openCfg.extraData = state.userAliasConfigPath;
        }
        if (!state.aliasDiagnostics.empty()) {
            addBanner(UiIconId::Warning, StatusTone::Warning,
                      std::to_wstring(state.aliasDiagnostics.size()) + L" configuration diagnostic(s)",
                      state.aliasDiagnostics.front().message);
        }

        std::vector<PortPeekCore::AliasEntry> activeEntries;
        std::vector<PortPeekCore::AliasEntry> exampleEntries;
        for (const auto& a : state.aliases) {
            if (a.source == PortPeekCore::AliasSourceKind::ExampleDefault) exampleEntries.push_back(a);
            else activeEntries.push_back(a);
        }

        addDivider();
        addSection(L"Active aliases", std::to_wstring(activeEntries.size()));
        if (activeEntries.empty()) {
            addBanner(UiIconId::Info, StatusTone::Inactive,
                      L"No custom aliases configured",
                      L"Add portpeek.json or .portpeek in your project or user profile. Labels only.");
        } else {
            for (const auto& a : activeEntries) {
                const std::wstring scopeLbl = PortPeekCore::AliasSourceLabel(a.source);
                auto& row = addAction(SceneCommand::EditAliasEntry, UiIconId::Pin,
                                      L":" + std::to_wstring(a.port) + L"  " + a.alias,
                                      a.originPath.empty() ? scopeLbl : a.originPath,
                                      scopeLbl, L"", true, false, true, true);
                row.extraData = std::to_wstring(a.port);
                row.targetFolder = a.workspacePath;
                row.badgeText = a.alias;
                row.tooltip = L"Click to edit or remove alias for :" + std::to_wstring(a.port) + L" (" + scopeLbl + L")";
            }
        }

        if (!exampleEntries.empty()) {
            addDivider();
            addSection(L"Built-in examples", std::to_wstring(exampleEntries.size()));
            for (const auto& a : exampleEntries) {
                addAction(SceneCommand::None, UiIconId::Info,
                          L":" + std::to_wstring(a.port) + L"  " + a.alias,
                          L"", L"Example", L"", false, false, false);
            }
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true,
                    L"Add alias", L"", SceneCommand::AddAliasPrompt, true);
        break;
    }

    case PanelId::AliasEditor: {
        scene.header.title = state.aliasEditorIsEdit ? L"Edit alias" : L"Add alias";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        if (!state.aliasEditorError.empty()) {
            addBanner(UiIconId::Warning, StatusTone::Warning, L"Cannot save alias", state.aliasEditorError);
        }

        addMeta(L"Port", state.aliasEditorPortText.empty() ? L"(enter 1–65535)" : state.aliasEditorPortText, true);
        addMeta(L"Alias", state.aliasEditorNameText.empty() ? L"(enter label)" : state.aliasEditorNameText, false);
        addDivider();
        addSection(L"Scope");
        {
            SceneNode seg;
            seg.kind = NodeKind::SegmentedControl;
            seg.segments = { L"This workspace", L"This computer" };
            seg.activeSegment = state.aliasEditorScopeWorkspace ? 0 : 1;
            seg.command = SceneCommand::SetAliasScopeWorkspace;
            seg.rect = { pad, y, w - pad, y + 32.0f };
            seg.focusable = true;
            seg.accessibleName = L"Alias scope";
            y += 38.0f;
            scene.nodes.push_back(std::move(seg));
        }
        if (state.aliasEditorScopeWorkspace) {
            addMeta(L"Workspace",
                    state.aliasEditorWorkspaceFolder.empty() ? L"No workspace folder detected" : state.aliasEditorWorkspaceFolder,
                    true);
        }
        addBanner(UiIconId::Info, StatusTone::Inactive,
                  L"Display label only",
                  L"Aliases update search and display names without changing process identity or permissions.");
        addDivider();
        addAction(SceneCommand::SaveAliasEditor, UiIconId::Check, L"Save alias",
                  L"Press Enter to save atomically", L"Enter", L"", false, false, true);
        if (state.aliasEditorIsEdit) {
            auto& rem = addAction(SceneCommand::RemoveAliasEntry, UiIconId::Stop, L"Remove alias",
                                  L"Restore fallback service name", L"", L"", false, true, true);
            rem.extraData = state.aliasEditorPortText;
            rem.targetFolder = state.aliasEditorScopeWorkspace ? state.aliasEditorWorkspaceFolder : L"";
        }
        SetupFooter(scene, L"Save", L"Enter", SceneCommand::SaveAliasEditor, true,
                    L"Cancel", L"Esc", SceneCommand::CancelAliasEditor, true);
        break;
    }

    case PanelId::EpheSessions: {
        scene.header.title = state.epheSessions.empty() ? L"Ephe sessions" : (L"Ephe sessions (" + std::to_wstring(state.epheSessions.size()) + L")");
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (state.toolsLoading) {
            addBanner(UiIconId::Device, StatusTone::Observed,
                      L"Checking for Ephe sessions\u2026",
                      L"Validating local session manifests asynchronously.");
        } else if (state.epheSessions.empty()) {
            std::wstring headline = L"Ephe is not installed";
            std::wstring detail = L"Ephe is an optional local integration. PortPeek works normally without it.";
            StatusTone tone = StatusTone::Inactive;
            switch (state.epheReport.status) {
            case EpheIntegrationStatus::InstalledInactive:
                headline = L"No active Ephe sessions";
                detail = L"Ephe is installed. Launch a new session below when you want to use it.";
                break;
            case EpheIntegrationStatus::StaleOnly:
                headline = L"Only stale session manifests found";
                detail = state.epheReport.detail;
                break;
            case EpheIntegrationStatus::MalformedManifest:
                headline = L"Ignored malformed manifest(s)";
                detail = state.epheReport.detail;
                tone = StatusTone::Warning;
                break;
            case EpheIntegrationStatus::UnsupportedProtocol:
                headline = L"Unsupported Ephe protocol version";
                detail = state.epheReport.detail;
                tone = StatusTone::Warning;
                break;
            default:
                break;
            }
            addBanner(UiIconId::Device, tone, headline, detail);
        } else {
            addSection(L"Active sessions", std::to_wstring(state.epheSessions.size()));
            for (const auto& sess : state.epheSessions) {
                std::wstring sub = sess.applicationName;
                if (sess.connectedDevices > 0) sub += L" \u00B7 " + std::to_wstring(sess.connectedDevices) + L" device(s)";
                auto& n = addAction(SceneCommand::OpenEpheSession, UiIconId::Device,
                                    sess.sessionName, sub, L":" + std::to_wstring(sess.port), L"", true);
                n.extraData = sess.GetLaunchUrl();
                n.useMonoValue = true;
            }
        }
        addDivider();
        addAction(SceneCommand::LaunchNewEpheSession, UiIconId::OpenExternal, L"Launch new Ephe session",
                  state.epheReport.epheInstalled ? L"Opens a new session window" : L"Available when Ephe is installed",
                  L"", L"", false, false, state.epheReport.epheInstalled || !state.epheSessions.empty());
        addAction(SceneCommand::OpenAllEpheSessions, UiIconId::Browser, L"Open all sessions", L"", L"", L"", false, false, !state.epheSessions.empty());
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::FreePortFinder: {
        scene.header.title = L"Free Port Finder";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        const auto& req = state.freePortResult.requested;
        addAction(SceneCommand::OpenFreePortInput, UiIconId::Search,
                  req.port > 0 ? (L"Check another port (current :" + std::to_wstring(req.port) + L")\u2026")
                               : L"Enter port number (1\u201365535)\u2026",
                  L"Keyboard entry, paste, and Enter to verify", L"Check", L"", true);
        addDivider();

        if (req.port > 0) {
            addMeta(L"Requested port", std::to_wstring(req.port), true);
            addMeta(L"Binding", req.bindingAddress, true);
            if (req.status == PortPeekCore::PortAvailability::AvailableAtCheckTime) {
                addBanner(UiIconId::Check, StatusTone::VerifiedHttp,
                          L"Port :" + std::to_wstring(req.port) + L" is available now",
                          req.detail);
                auto& cp = addAction(SceneCommand::CopyPortNumber, UiIconId::Copy,
                                     L"Copy port " + std::to_wstring(req.port),
                                     L"Time-sensitive check; not reserved");
                cp.extraData = std::to_wstring(req.port);
            } else {
                addBanner(UiIconId::Warning, StatusTone::Warning,
                          PortPeekCore::PortAvailabilityLabel(req.status),
                          req.detail);
                for (const auto& lp : state.ports) {
                    if (lp.port == req.port) {
                        auto& insp = addAction(SceneCommand::InspectFreePortOwner, UiIconId::Info,
                                               L"Inspect owner on :" + std::to_wstring(req.port),
                                               BuildServiceTitle(lp), L"Details", L"", true);
                        insp.serviceKey = lp.serviceKey;
                        insp.extraData = std::to_wstring(req.port);
                        break;
                    }
                }
                auto& cpReq = addAction(SceneCommand::CopyPortNumber, UiIconId::Copy,
                                        L"Copy requested port " + std::to_wstring(req.port));
                cpReq.extraData = std::to_wstring(req.port);
                if (!state.freePortResult.alternatives.empty()) {
                    addDivider();
                    addSection(L"Available alternatives", std::to_wstring(state.freePortResult.alternatives.size()));
                    for (const auto& alt : state.freePortResult.alternatives) {
                        auto& row = addAction(SceneCommand::CopyPortNumber, UiIconId::Copy,
                                              L":" + std::to_wstring(alt.port),
                                              L"Available at time of check", L"Copy", L"", false, false, true);
                        row.extraData = std::to_wstring(alt.port);
                        row.useMonoValue = true;
                    }
                }
            }
        } else {
            addBanner(UiIconId::Search, StatusTone::Inactive,
                      L"Check a local TCP port",
                      L"Enter a port number (1\u201365535) above or search a number from the main flyout.");
        }
        SetupFooter(scene, L"Check port", L"Enter", SceneCommand::OpenFreePortInput, true,
                    L"Back", L"Esc", SceneCommand::Back, true);
        break;
    }

    case PanelId::PortWatches: {
        scene.header.title = L"Port watches";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addAction(SceneCommand::OpenCreateWatchDialog, UiIconId::Info,
                  L"Create port watch\u2026",
                  L"Choose port, TCP/UDP, event type, and one-time or persistent", L"Add", L"", true);
        addDivider();
        if (state.watches.empty()) {
            addBanner(UiIconId::Info, StatusTone::Inactive,
                      L"No active port watches",
                      L"Add a watch above or choose Watch This Port from any service menu.");
        } else {
            addSection(L"Configured watches", std::to_wstring(state.watches.size()));
            for (const auto& wRule : state.watches) {
                std::wstring protoPort = (wRule.isUdp ? L"UDP :" : L"TCP :") + std::to_wstring(wRule.port);
                std::wstring obsState;
                if (wRule.expired) obsState = L"Expired";
                else if (wRule.paused) obsState = L"Paused";
                else if (wRule.hasBaseline) obsState = wRule.lastObservedOccupied ? L"Currently occupied" : L"No listener";
                else obsState = L"Waiting for refresh";

                std::wstring title = protoPort + L" \u00B7 " + obsState;
                std::wstring sub = PortPeekCore::WatchEventLabel(wRule.event);
                sub += wRule.oneTime ? L" \u00B7 One-time" : L" \u00B7 Persistent";

                auto& row = addAction(SceneCommand::TogglePortWatchPause, UiIconId::Info,
                                      title, sub, wRule.expired ? L"Done" : (wRule.paused ? L"Resume" : L"Pause"),
                                      L"", false, false, !wRule.expired);
                row.extraData = std::to_wstring(wRule.id);
                row.statusTone = wRule.expired ? StatusTone::Inactive : (wRule.paused ? StatusTone::Observed : StatusTone::VerifiedHttp);
                auto& rem = addAction(SceneCommand::RemovePortWatch, UiIconId::Close,
                                      L"Remove " + protoPort + L" watch", L"", L"Remove", L"", false, true, true);
                rem.extraData = std::to_wstring(wRule.id);
            }
        }
        addDivider();
        addBanner(UiIconId::Info, StatusTone::Inactive,
                  L"Uses regular refresh cycle",
                  L"Notifications may be delayed until the next refresh and never terminate processes.");
        SetupFooter(scene, L"Add watch", L"", SceneCommand::OpenCreateWatchDialog, true,
                    L"Back", L"Esc", SceneCommand::Back, true);
        break;
    }

    case PanelId::RecentHistory: {
        scene.header.title = L"Recent services";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (!state.prefs.historyEnabled) {
            addBanner(UiIconId::Layers, StatusTone::Inactive,
                      L"History is disabled",
                      L"Development history is opt-in and stores only project name, port, runtime, and timestamp.");
            addAction(SceneCommand::ToggleHistoryEnabled, UiIconId::Check, L"Enable local history",
                      L"Retains up to " + std::to_wstring(state.prefs.historyMaxEntries) + L" services for " +
                      std::to_wstring(state.prefs.historyMaxAgeDays) + L" days");
        } else if (state.historyEntries.empty()) {
            addBanner(UiIconId::Layers, StatusTone::Inactive,
                      L"No recent dev services yet",
                      L"Eligible development servers observed during discovery will appear here.");
        } else {
            addSection(L"Previously observed", std::to_wstring(state.historyEntries.size()));
            for (const auto& h : state.historyEntries) {
                bool activeNow = false;
                for (const auto& p : state.ports) {
                    if (p.port == h.port && p.isDevServer) { activeNow = true; break; }
                }
                auto& row = addAction(SceneCommand::RemoveHistoryEntry, UiIconId::Layers,
                                      h.friendlyName,
                                      h.runtimeOrFramework.empty() ? (L":" + std::to_wstring(h.port)) : h.runtimeOrFramework,
                                      activeNow ? L"Active" : (L":" + std::to_wstring(h.port)), L"", false, false, true);
                row.extraData = h.associationKey + L"|" + std::to_wstring(h.port);
                row.statusTone = activeNow ? StatusTone::VerifiedHttp : StatusTone::Observed;
                row.tooltip = L"Click to remove from history. History never authorizes actions.";
            }
            addDivider();
            addAction(SceneCommand::ClearDevHistory, UiIconId::Stop, L"Clear all history",
                      L"Deletes saved recent-service entries", L"", L"", false, true);
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::EditorPicker: {
        scene.header.title = L"Open with editor";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (state.installedEditors.empty()) {
            addBanner(UiIconId::Code, StatusTone::Inactive,
                      L"No supported editors found",
                      L"Install VS Code, Cursor, Antigravity, Visual Studio, or Zed to open projects directly.");
        } else {
            addSection(L"Detected editors", std::to_wstring(state.installedEditors.size()));
            for (const auto& ed : state.installedEditors) {
                auto& row = addAction(SceneCommand::LaunchWithEditor, UiIconId::Code,
                                      ed.name, ed.exePath, L"", L"", false, false, true, true);
                row.extraData = ed.exePath;
                row.targetFolder = state.editorTargetFolder;
                row.badgeText = ed.id;
                row.isChecked = (!state.prefs.preferredEditorId.empty() && state.prefs.preferredEditorId == ed.id);
            }
        }
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::Preferences: {
        scene.header.title = L"Preferences";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;

        addSection(L"Categories");
        addAction(SceneCommand::NavPreferencesAppearance, UiIconId::Settings, L"Appearance",
                  std::wstring(PortPeekCore::ThemeModeExLabel(state.prefs.theme)) + L" \u00B7 " +
                  PortPeekCore::DensityModeLabel(state.prefs.density), L"", L"", true);
        addAction(SceneCommand::NavPreferencesDiscovery, UiIconId::Layers, L"Discovery",
                  std::wstring(PortPeekCore::RefreshPresetLabel(state.prefs.refreshPreset)) + L" \u00B7 " +
                  PortPeekCore::SortOrderLabel(state.prefs.sortOrder), L"", L"", true);
        addAction(SceneCommand::NavPreferencesNotifications, UiIconId::Info, L"Notifications",
                  state.prefs.quietMode ? L"Quiet mode on" : L"Alerts, sound & cooldown", L"", L"", true);
        addAction(SceneCommand::NavShortcutsSettings, UiIconId::Keyboard, L"Keyboard shortcuts",
                  PortPeekCore::FormatShortcutBinding(state.prefs.flyoutShortcut), L"", L"", true);
        addAction(SceneCommand::NavPreferencesAdvanced, UiIconId::DevTools, L"Advanced",
                  L"History, import/export, reset & diagnostics", L"", L"", true);

        addDivider();
        addSection(L"General");
        auto addToggle = [&](SceneCommand cmd, UiIconId icon, const std::wstring& title, bool on, float pos) {
            SceneNode t;
            t.kind = NodeKind::ToggleRow;
            t.command = cmd;
            t.icon = icon;
            t.title = title;
            t.isChecked = on;
            t.togglePos = pos;
            t.focusable = true;
            t.rect = { innerL, y, innerR, y + density.actionRowHeight };
            t.accessibleName = title;
            y += density.actionRowHeight + 2.0f;
            scene.nodes.push_back(std::move(t));
        };
        addToggle(SceneCommand::ToggleAutoStart, UiIconId::Restart, L"Start with Windows", state.autoStartEnabled, state.toggleAutoStartPos);

        std::wstring bLabel = L"System default";
        if (state.browserMode == ConfigManager::BrowserMode::AlwaysAsk) bLabel = L"Always ask";
        else if (state.browserMode == ConfigManager::BrowserMode::CustomBrowser && !state.customBrowserName.empty())
            bLabel = state.customBrowserName;
        addAction(SceneCommand::NavBrowserSettings, UiIconId::Browser, L"Default browser", L"", bLabel, L"", true);

        addSection(L"Tray positioning");
        {
            SceneNode seg;
            seg.kind = NodeKind::SegmentedControl;
            seg.segments = { L"Auto", L"Follow icon", L"Remember" };
            seg.activeSegment = static_cast<int>(state.anchorMode);
            seg.command = SceneCommand::SetAnchorAuto;
            seg.focusable = true;
            seg.rect = { innerL + 4.0f, y, innerR - 4.0f, y + 32.0f };
            seg.accessibleName = L"Tray positioning mode";
            y += 38.0f;
            scene.nodes.push_back(std::move(seg));
        }

        addDivider();
        addAction(SceneCommand::ExitApp, UiIconId::Close, L"Exit PortPeek", L"Stops background discovery and removes tray icon", L"", L"", false, true);
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::PreferencesAppearance: {
        scene.header.title = L"Appearance";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addSection(L"Theme");
        auto themeRow = [&](SceneCommand cmd, const std::wstring& lbl, PortPeekCore::ThemeModeEx m) {
            auto& r = addAction(cmd, UiIconId::Settings, lbl);
            r.isChecked = (state.prefs.theme == m);
        };
        themeRow(SceneCommand::SetThemeSystem, L"Follow Windows", PortPeekCore::ThemeModeEx::FollowWindows);
        themeRow(SceneCommand::SetThemeLight, L"Light", PortPeekCore::ThemeModeEx::Light);
        themeRow(SceneCommand::SetThemeDark, L"Dark", PortPeekCore::ThemeModeEx::Dark);
        themeRow(SceneCommand::SetThemeOled, L"OLED Black", PortPeekCore::ThemeModeEx::OledBlack);

        addDivider();
        addSection(L"Density & motion");
        {
            SceneNode seg;
            seg.kind = NodeKind::SegmentedControl;
            seg.segments = { L"Comfortable", L"Compact" };
            seg.activeSegment = static_cast<int>(state.prefs.density);
            seg.command = SceneCommand::SetDensityComfortable;
            seg.focusable = true;
            seg.rect = { innerL + 4.0f, y, innerR - 4.0f, y + 32.0f };
            seg.accessibleName = L"Layout density";
            y += 38.0f;
            scene.nodes.push_back(std::move(seg));
        }
        {
            SceneNode t;
            t.kind = NodeKind::ToggleRow;
            t.command = SceneCommand::ToggleAnimations;
            t.icon = UiIconId::Refresh;
            t.title = L"Subtle animations";
            t.isChecked = state.prefs.animationsEnabled;
            t.togglePos = state.prefs.animationsEnabled ? 1.0f : 0.0f;
            t.focusable = true;
            t.rect = { innerL, y, innerR, y + density.actionRowHeight };
            y += density.actionRowHeight + 4.0f;
            scene.nodes.push_back(std::move(t));
        }

        addDivider();
        addSection(L"Accent color");
        const PortPeekCore::AccentPreset accents[] = {
            PortPeekCore::AccentPreset::Default,
            PortPeekCore::AccentPreset::WindowsAccent,
            PortPeekCore::AccentPreset::Blue,
            PortPeekCore::AccentPreset::Green,
            PortPeekCore::AccentPreset::Purple,
            PortPeekCore::AccentPreset::Orange
        };
        for (auto a : accents) {
            auto& r = addAction(SceneCommand::SetAccentPreset, UiIconId::None, PortPeekCore::AccentPresetLabel(a));
            r.isChecked = (state.prefs.accent == a);
            r.extraData = std::to_wstring(static_cast<int>(a));
            r.hasColorSwatch = true;
            r.swatchRgb = PortPeekCore::AccentPresetRgb(a, state.prefs.customAccentRgb);
        }
        {
            auto& c = addAction(SceneCommand::PickCustomAccent, UiIconId::None,
                                L"Custom color\u2026",
                                L"Pick any RGB accent color with contrast check");
            c.isChecked = (state.prefs.accent == PortPeekCore::AccentPreset::Custom);
            c.hasColorSwatch = true;
            c.swatchRgb = state.prefs.customAccentRgb & 0xFFFFFF;
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::PreferencesDiscovery: {
        scene.header.title = L"Discovery";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addSection(L"Refresh cadence");
        auto rf = [&](PortPeekCore::RefreshPreset rp, const std::wstring& desc) {
            auto& r = addAction(SceneCommand::SetRefreshPreset, UiIconId::Refresh, PortPeekCore::RefreshPresetLabel(rp), desc);
            r.isChecked = (state.prefs.refreshPreset == rp);
            r.extraData = std::to_wstring(static_cast<int>(rp));
        };
        rf(PortPeekCore::RefreshPreset::Efficient, L"15 s visible \u00B7 60 s hidden");
        rf(PortPeekCore::RefreshPreset::Balanced, L"5 s visible \u00B7 30 s hidden");
        rf(PortPeekCore::RefreshPreset::Responsive, L"3 s visible \u00B7 15 s hidden");

        addDivider();
        addSection(L"Visibility");
        auto tog = [&](SceneCommand cmd, const std::wstring& lbl, bool on) {
            SceneNode t;
            t.kind = NodeKind::ToggleRow;
            t.command = cmd;
            t.icon = UiIconId::Layers;
            t.title = lbl;
            t.isChecked = on;
            t.togglePos = on ? 1.0f : 0.0f;
            t.focusable = true;
            t.rect = { innerL, y, innerR, y + density.actionRowHeight };
            y += density.actionRowHeight + 2.0f;
            scene.nodes.push_back(std::move(t));
        };
        tog(SceneCommand::ToggleShowBackground, L"Show background services", state.prefs.showBackgroundServices);
        tog(SceneCommand::ToggleShowUdp, L"Show UDP bindings", state.prefs.showUdpBindings);

        addDivider();
        addSection(L"Sort order");
        const PortPeekCore::ServiceSortOrder sorts[] = {
            PortPeekCore::ServiceSortOrder::DefaultGrouping,
            PortPeekCore::ServiceSortOrder::PortNumber,
            PortPeekCore::ServiceSortOrder::ProjectName,
            PortPeekCore::ServiceSortOrder::RecentlyObserved
        };
        for (auto so : sorts) {
            auto& r = addAction(SceneCommand::SetSortOrder, UiIconId::Process, PortPeekCore::SortOrderLabel(so));
            r.isChecked = (state.prefs.sortOrder == so);
            r.extraData = std::to_wstring(static_cast<int>(so));
        }

        addDivider();
        addAction(SceneCommand::NavExclusionsSettings, UiIconId::Settings, L"Exclusions",
                  std::to_wstring(state.prefs.exclusions.size()) + L" rule(s) \u00B7 presentation only", L"", L"", true);
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::PreferencesNotifications: {
        scene.header.title = L"Notifications";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        auto tog = [&](SceneCommand cmd, const std::wstring& lbl, bool on) {
            SceneNode t;
            t.kind = NodeKind::ToggleRow;
            t.command = cmd;
            t.icon = UiIconId::Info;
            t.title = lbl;
            t.isChecked = on;
            t.togglePos = on ? 1.0f : 0.0f;
            t.focusable = true;
            t.rect = { innerL, y, innerR, y + density.actionRowHeight };
            y += density.actionRowHeight + 2.0f;
            scene.nodes.push_back(std::move(t));
        };
        tog(SceneCommand::ToggleWatchNotifications, L"Port watch notifications", state.prefs.watchNotifications);
        tog(SceneCommand::ToggleServerNotifications, L"Server discovery notifications", state.prefs.serverNotifications);
        tog(SceneCommand::ToggleSound, L"Sound on verified stop", state.soundEnabled);
        tog(SceneCommand::ToggleQuietMode, L"Quiet mode (suppress alerts)", state.prefs.quietMode);
        addAction(SceneCommand::CycleNotificationCooldown, UiIconId::Refresh,
                  L"Cooldown between alerts",
                  L"Click to cycle (30 / 60 / 120 / 300 / 600 s)",
                  std::to_wstring(state.prefs.notificationCooldownSec) + L" s");
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::PreferencesAdvanced: {
        scene.header.title = L"Advanced";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addSection(L"Development history");
        {
            SceneNode t;
            t.kind = NodeKind::ToggleRow;
            t.command = SceneCommand::ToggleHistoryEnabled;
            t.icon = UiIconId::Layers;
            t.title = L"Record recent dev services";
            t.isChecked = state.prefs.historyEnabled;
            t.togglePos = state.prefs.historyEnabled ? 1.0f : 0.0f;
            t.focusable = true;
            t.rect = { innerL, y, innerR, y + density.actionRowHeight };
            y += density.actionRowHeight + 2.0f;
            scene.nodes.push_back(std::move(t));
        }
        addAction(SceneCommand::CycleHistoryRetention, UiIconId::Layers,
                  L"Retention limit",
                  L"Click to cycle (10/3d, 20/7d, 50/14d, 100/30d)",
                  std::to_wstring(state.prefs.historyMaxEntries) + L" \u00B7 " + std::to_wstring(state.prefs.historyMaxAgeDays) + L"d");
        addAction(SceneCommand::ClearDevHistory, UiIconId::Stop, L"Clear saved history", L"", L"", L"", false, true);

        addDivider();
        addSection(L"Settings backup");
        addAction(SceneCommand::ExportSettingsJson, UiIconId::Copy, L"Export settings (JSON)\u2026",
                  L"Safe portable preferences only");
        addAction(SceneCommand::ImportSettingsJson, UiIconId::Folder, L"Import settings (JSON)\u2026",
                  L"Validates schema and shows preview first");
        addAction(SceneCommand::NavSettingsResetConfirm, UiIconId::Refresh, L"Restore defaults\u2026",
                  L"Preserves workspace aliases & projects", L"", L"", true, true);

        addDivider();
        addMeta(L"Version", state.appVersionText, true);
        addAction(SceneCommand::CopyDiagnostics, UiIconId::Copy, L"Copy basic diagnostics",
                  L"Omits secrets, tokens, and command lines");
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::ShortcutsSettings: {
        scene.header.title = L"Keyboard shortcuts";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (!state.shortcutConflictMessage.empty()) {
            addBanner(UiIconId::Warning, StatusTone::Warning, L"Shortcut conflict", state.shortcutConflictMessage);
        }
        addSection(L"Global bindings (click to record)");
        addAction(SceneCommand::EditShortcutFlyout, UiIconId::Keyboard,
                  L"Toggle PortPeek", L"Click to record a new key combination",
                  PortPeekCore::FormatShortcutBinding(state.prefs.flyoutShortcut), L"", true);
        addAction(SceneCommand::ToggleShortcutFlyout, UiIconId::Settings,
                  state.prefs.flyoutShortcut.enabled ? L"Disable flyout shortcut" : L"Enable flyout shortcut");
        addAction(SceneCommand::RestoreShortcutFlyoutDefault, UiIconId::Refresh,
                  L"Reset flyout shortcut default", L"Win+Alt+P");
        addDivider();
        addAction(SceneCommand::EditShortcutCanvas, UiIconId::Device,
                  L"Open Mobile Canvas", L"Click to record a new key combination",
                  PortPeekCore::FormatShortcutBinding(state.prefs.canvasShortcut), L"", true);
        addAction(SceneCommand::ToggleShortcutCanvas, UiIconId::Settings,
                  state.prefs.canvasShortcut.enabled ? L"Disable Canvas shortcut" : L"Enable Canvas shortcut");
        addAction(SceneCommand::RestoreShortcutCanvasDefault, UiIconId::Refresh,
                  L"Reset Canvas shortcut default", L"Win+Alt+M");
        addDivider();
        addAction(SceneCommand::ToggleHotkey, UiIconId::Keyboard,
                  state.hotkeyEnabled ? L"Disable all global shortcuts" : L"Enable all global shortcuts");
        addAction(SceneCommand::RestoreShortcutDefaults, UiIconId::Refresh,
                  L"Restore all default shortcuts", L"Win+Alt+P and Win+Alt+M");
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::ExclusionsSettings: {
        scene.header.title = L"Discovery exclusions";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Info, StatusTone::Observed,
                  L"Presentation only",
                  L"Exclusions hide matching rows from ordinary views. Safety checks, tunnels, and Free Port Finder remain unaffected.");
        addAction(SceneCommand::OpenAddExclusionAppDialog, UiIconId::Process,
                  L"Add application exclusion\u2026", L"Hide by executable name (e.g. steam.exe)", L"Add", L"", true);
        addAction(SceneCommand::OpenAddExclusionPortDialog, UiIconId::Network,
                  L"Add port exclusion\u2026", L"Hide a specific port (1\u201365535)", L"Add", L"", true);
        addDivider();
        if (state.prefs.exclusions.empty()) {
            addBanner(UiIconId::Info, StatusTone::Inactive, L"No exclusion rules configured");
        } else {
            addSection(L"Active rules", std::to_wstring(state.prefs.exclusions.size()));
            for (size_t i = 0; i < state.prefs.exclusions.size(); ++i) {
                const auto& ex = state.prefs.exclusions[i];
                const std::wstring lbl = (ex.kind == PortPeekCore::ExclusionKind::Port)
                    ? (L"Port :" + std::to_wstring(ex.port))
                    : ex.appName;
                auto& r = addAction(SceneCommand::RemoveExclusionRule, UiIconId::Close, lbl, L"Click to restore");
                r.extraData = std::to_wstring(i);
            }
            addDivider();
            addAction(SceneCommand::ClearAllExclusions, UiIconId::Stop,
                      L"Clear all exclusions\u2026", L"Restores every hidden service", L"", L"", false, true);
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::SettingsImportPreview: {
        scene.header.title = L"Import settings";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (!state.importPreviewError.empty()) {
            addBanner(UiIconId::Error, StatusTone::Error, L"Import rejected", state.importPreviewError);
        } else {
            addBanner(UiIconId::Check, StatusTone::VerifiedHttp, L"Ready to import",
                      L"Sensitive paths, history, tunnels, and executable commands are excluded.");
            for (const auto& line : state.importPreviewSummary) {
                addMeta(line, L"", false);
            }
            addDivider();
            addAction(SceneCommand::ApplySettingsImport, UiIconId::Check, L"Apply imported preferences");
        }
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::CancelSettingsImport, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::SettingsResetConfirm: {
        scene.header.title = L"Restore defaults";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Warning, StatusTone::Warning,
                  L"Reset PortPeek preferences?",
                  L"Restores theme, density, accents, discovery, notifications, and shortcuts. Workspace aliases and project files are preserved.");
        addAction(SceneCommand::ConfirmResetSettings, UiIconId::Refresh,
                  L"Confirm restore defaults", L"Does not delete your projects or .portpeek files", L"", L"", false, true);
        addAction(SceneCommand::Back, UiIconId::Close, L"Cancel");
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::StopProcess: {
        scene.header.title = L"Stop process / free port";
        AppendHeaderButtons(scene, false, true, false);
        scene.scrollTopDip = scene.headerBottomDip;
        if (devIdx.empty()) {
            addBanner(UiIconId::Info, StatusTone::Inactive, L"No listed dev processes");
        } else {
            addSection(L"Choose a service to review");
            for (size_t idx : devIdx) {
                const auto& p = state.ports[idx];
                auto& n = addAction(SceneCommand::RequestStopSingle, UiIconId::Stop,
                                    L"Review stop :" + std::to_wstring(p.port) + L" \u2014 " + p.processName,
                                    L"PID " + std::to_wstring(p.pid) + (p.projectName.empty() ? L"" : (L" \u00B7 " + p.projectName)),
                                    L"", L"", true, true);
                n.portIndex = idx;
            }
            addDivider();
            addAction(SceneCommand::RequestStopAllDev, UiIconId::Warning,
                      L"Review stop all listed dev servers",
                      L"Opens impact preview before any process is contacted", L"", L"", true, true);
        }
        SetupFooter(scene, L"Back", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::StopPreview: {
        scene.header.title = L"Stop review";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Warning, StatusTone::Warning,
                  L"Review before stopping \u2014 no action taken yet",
                  L"Identity (PID + creation time) and listener ownership are revalidated immediately before execution.");
        if (!state.pendingStopPlan.targets.empty()) {
            addAction(SceneCommand::StopRequestGraceful, UiIconId::Stop,
                      L"Request graceful stop", L"Sends WM_CLOSE first; no automatic force or escalation");
            addAction(SceneCommand::StopRequestForce, UiIconId::Warning,
                      L"Force stop\u2026 (separate confirmation)", L"May discard unsaved work", L"", L"", true, true);
        }
        addDivider();
        const std::wstring impact = PortPeekCore::FormatStopPlanImpact(state.pendingStopPlan, PortPeekCore::StopMode::Graceful);
        SceneNode txt;
        txt.kind = NodeKind::TextBlock;
        txt.title = impact;
        txt.wordWrap = true;
        const float th = EstimateWrappedHeight(measureRenderer, impact, TextRole::Secondary, innerW - 12.0f, 40.0f, 12.0f);
        txt.rect = { innerL, y, innerR, y + th };
        y += th + 6.0f;
        scene.nodes.push_back(std::move(txt));
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::StopBackToList, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::StopForceConfirm: {
        scene.header.title = L"Confirm force stop";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Error, StatusTone::Error,
                  L"Force termination may lose unsaved work",
                  L"Targets are revalidated against stable process identity before termination.");
        addAction(SceneCommand::StopBackToPreview, UiIconId::Back,
                  L"Cancel (recommended)", L"Return to stop preview without terminating");
        if (!state.pendingStopPlan.targets.empty()) {
            addAction(SceneCommand::StopConfirmForce, UiIconId::Warning,
                      L"Confirm FORCE stop now", L"Explicitly terminate verified target(s)", L"", L"", false, true);
        }
        addDivider();
        const std::wstring impact = PortPeekCore::FormatStopPlanImpact(state.pendingStopPlan, PortPeekCore::StopMode::Forced);
        SceneNode txt;
        txt.kind = NodeKind::TextBlock;
        txt.title = impact;
        txt.wordWrap = true;
        const float th = EstimateWrappedHeight(measureRenderer, impact, TextRole::Secondary, innerW - 12.0f, 40.0f, 12.0f);
        txt.rect = { innerL, y, innerR, y + th };
        y += th + 6.0f;
        scene.nodes.push_back(std::move(txt));
        SetupFooter(scene, L"Cancel", L"Esc", SceneCommand::StopBackToPreview, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::StopProgress: {
        scene.header.title = state.pendingStopMode == PortPeekCore::StopMode::Forced ? L"Force stopping\u2026" : L"Stopping gracefully\u2026";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Refresh, StatusTone::Observed,
                  L"Running on background worker",
                  L"Revalidating identity, listener ownership, and port release. No unrelated processes are stopped.");
        addAction(SceneCommand::StopCancelPending, UiIconId::Stop,
                  state.stopCancelRequested ? L"Cancellation requested\u2026" : L"Cancel pending stop",
                  state.stopCancelRequested ? L"Waiting for bounded step to finish" : L"Remaining targets will be cancelled",
                  L"", L"", false, false, !state.stopCancelRequested);
        SetupFooter(scene, L"Back disabled while stopping", L"", SceneCommand::None, false, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::StopResult: {
        scene.header.title = state.stopResultAllSucceeded ? L"Stop verified" : L"Stop result";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(state.stopResultAllSucceeded ? UiIconId::Check : UiIconId::Warning,
                  state.stopResultAllSucceeded ? StatusTone::VerifiedHttp : StatusTone::Warning,
                  state.stopResultAllSucceeded ? L"All requested targets stopped and ports released" : L"See per-target outcomes below");
        if (!state.stopResultAllSucceeded && IsRetryForceEligible(state.lastStopResult)) {
            addAction(SceneCommand::StopRequestForce, UiIconId::Warning,
                      L"Review force stop\u2026 (explicit confirmation)",
                      L"No force action was performed automatically", L"", L"", true, true);
        }
        addAction(SceneCommand::StopBackToList, UiIconId::Stop, L"Back to Stop Process list");
        addDivider();
        SceneNode txt;
        txt.kind = NodeKind::TextBlock;
        txt.title = state.stopResultText;
        txt.wordWrap = true;
        const float th = EstimateWrappedHeight(measureRenderer, state.stopResultText, TextRole::Secondary, innerW - 12.0f, 36.0f, 12.0f);
        txt.rect = { innerL, y, innerR, y + th };
        y += th + 6.0f;
        scene.nodes.push_back(std::move(txt));
        SetupFooter(scene, L"Done", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }

    case PanelId::NotificationReview: {
        scene.header.title = L"Notification review";
        AppendHeaderButtons(scene, false, false, false);
        scene.scrollTopDip = scene.headerBottomDip;
        addBanner(UiIconId::Info, StatusTone::Observed,
                  L"Advisory notification \u2014 no action taken",
                  state.notificationReviewText.empty() ? L"Checking current listener ownership\u2026" : state.notificationReviewText);
        if (state.notificationReviewPortIndex < state.ports.size()) {
            const auto& p = state.ports[state.notificationReviewPortIndex];
            auto& n = addAction(SceneCommand::NotificationReviewStop, UiIconId::Stop,
                                L"Review safe stop options for :" + std::to_wstring(p.port),
                                p.processName + L" \u00B7 PID " + std::to_wstring(p.pid), L"", L"", true, true);
            n.portIndex = state.notificationReviewPortIndex;
        }
        SetupFooter(scene, L"Close", L"Esc", SceneCommand::Back, true, L"", L"", SceneCommand::None, false);
        break;
    }
    }

    // Finalize responsive height, scroll bounds & footer coordinates.
    const float footerH = scene.footer.visible ? Metrics::FooterHeight : 0.0f;
    const float contentBottom = y + 8.0f;
    const float desiredTotal = contentBottom + footerH;
    const float maxH = std::max(220.0f, state.maxHeightDip);
    scene.heightDip = std::min(std::max(180.0f, desiredTotal), maxH);
    scene.contentHeightDip = contentBottom;
    scene.scrollBottomDip = scene.heightDip - footerH;
    const float visibleScrollH = std::max(1.0f, scene.scrollBottomDip - scene.scrollTopDip);
    const float scrollableContentH = std::max(0.0f, contentBottom - scene.scrollTopDip);
    scene.maxScrollYDip = std::max(0.0f, scrollableContentH - visibleScrollH);
    scene.scrollYDip = std::max(0.0f, std::min(state.scrollYDip, scene.maxScrollYDip));

    if (scene.footer.visible) {
        scene.footer.rect = { 0.0f, scene.heightDip - footerH, w, scene.heightDip };
        const float mid = w * 0.5f;
        scene.footer.leftRect = { 8.0f, scene.footer.rect.top + 5.0f, mid - 2.0f, scene.footer.rect.bottom - 5.0f };
        scene.footer.rightRect = { mid + 2.0f, scene.footer.rect.top + 5.0f, w - 8.0f, scene.footer.rect.bottom - 5.0f };
    }

    return scene;
}

} // namespace PortPeekUi
