#include "core/search_and_actions.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <sstream>

namespace PortPeekCore {

namespace {

std::wstring LowerTrim(const std::wstring& input) {
    size_t start = 0;
    while (start < input.size() && std::iswspace(input[start])) ++start;
    size_t end = input.size();
    while (end > start && std::iswspace(input[end - 1])) --end;
    std::wstring out = input.substr(start, end - start);
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return out;
}

std::wstring EscapeField(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\\') out += L"\\\\";
        else if (c == L'\t') out += L"\\t";
        else if (c == L'\n') out += L"\\n";
        else if (c == L'\r') out += L"\\r";
        else out.push_back(c);
    }
    return out;
}

std::wstring UnescapeField(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            const wchar_t n = s[i + 1];
            if (n == L't') { out.push_back(L'\t'); ++i; }
            else if (n == L'n') { out.push_back(L'\n'); ++i; }
            else if (n == L'r') { out.push_back(L'\r'); ++i; }
            else if (n == L'\\') { out.push_back(L'\\'); ++i; }
            else out.push_back(s[i]);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::wstring NormalizeFolder(std::wstring p) {
    std::transform(p.begin(), p.end(), p.begin(), [](wchar_t c) {
        if (c == L'/') return L'\\';
        return static_cast<wchar_t>(std::towlower(c));
    });
    while (!p.empty() && p.back() == L'\\') p.pop_back();
    return p;
}

// Lightweight subsequence fuzzy match scoring; returns 0 if no match.
int FuzzyScore(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty() || haystack.empty()) return 0;
    if (needle.size() > haystack.size()) return 0;

    size_t hi = 0;
    size_t ni = 0;
    int score = 0;
    int consecutive = 0;
    while (hi < haystack.size() && ni < needle.size()) {
        if (haystack[hi] == needle[ni]) {
            score += 10;
            if (hi == 0 || haystack[hi - 1] == L' ' || haystack[hi - 1] == L'-' ||
                haystack[hi - 1] == L'_' || haystack[hi - 1] == L'.' || haystack[hi - 1] == L'\\') {
                score += 8;
            }
            if (consecutive > 0) score += 6 * std::min(consecutive, 3);
            ++consecutive;
            ++ni;
        } else {
            consecutive = 0;
        }
        ++hi;
    }
    return (ni == needle.size()) ? score : 0;
}

int FieldMatchScore(const std::wstring& fieldLower, const std::wstring& term, int exactW, int prefixW, int subW, int fuzzyW) {
    if (fieldLower.empty() || term.empty()) return 0;
    if (fieldLower == term) return exactW;
    if (fieldLower.rfind(term, 0) == 0) return prefixW;
    if (fieldLower.find(term) != std::wstring::npos) return subW;
    if (fuzzyW > 0 && term.size() >= 2) {
        const int f = FuzzyScore(fieldLower, term);
        if (f > 0) return fuzzyW + std::min(f / 4, 25);
    }
    return 0;
}

bool IsKnownFilterKey(const std::wstring& k) {
    return k == L"port" || k == L"pid" || k == L"process" || k == L"framework" ||
           k == L"type" || k == L"protocol" || k == L"status" || k == L"transport";
}

} // namespace

// ----------------------------------------------------------------------------
// Animations
// ----------------------------------------------------------------------------

double EaseOutCubic(double t) {
    const double c = std::max(0.0, std::min(1.0, t));
    const double u = 1.0 - c;
    return 1.0 - u * u * u;
}

double EaseInCubic(double t) {
    const double c = std::max(0.0, std::min(1.0, t));
    return c * c * c;
}

double EaseOutQuart(double t) {
    const double c = std::max(0.0, std::min(1.0, t));
    const double u = 1.0 - c;
    return 1.0 - u * u * u * u;
}

void AnimatedScalar::Snap(double value) {
    current = value;
    from = value;
    target = value;
    durationMs = 0.0;
    active = false;
}

void AnimatedScalar::AnimateTo(double newTarget, double nowMs, double duration, EasingCurve c, bool reducedMotion) {
    if (reducedMotion || duration <= 0.0) {
        Snap(newTarget);
        return;
    }
    if (std::fabs(newTarget - target) < 0.0001 && active) return;
    if (std::fabs(newTarget - current) < 0.0001 && !active) {
        target = newTarget;
        return;
    }
    from = current;
    target = newTarget;
    startMs = nowMs;
    durationMs = duration;
    curve = c;
    active = true;
}

bool AnimatedScalar::Step(double nowMs) {
    if (!active) return false;
    const double elapsed = nowMs - startMs;
    if (durationMs <= 0.0 || elapsed >= durationMs) {
        current = target;
        active = false;
        return false;
    }
    const double rawT = std::max(0.0, elapsed / durationMs);
    double eased = rawT;
    switch (curve) {
    case EasingCurve::EaseOutCubic: eased = EaseOutCubic(rawT); break;
    case EasingCurve::EaseInCubic:  eased = EaseInCubic(rawT); break;
    case EasingCurve::EaseOutQuart: eased = EaseOutQuart(rawT); break;
    case EasingCurve::Linear:
    default: break;
    }
    current = from + (target - from) * eased;
    return true;
}

// ----------------------------------------------------------------------------
// Service Pinning
// ----------------------------------------------------------------------------

PinRecord CreatePinRecord(const PinMatchInput& input) {
    PinRecord rec;
    rec.displayName = !input.customAlias.empty() ? input.customAlias : input.displayName;
    rec.projectFolder = NormalizeFolder(input.projectFolder);
    rec.processName = ToLowerCopy(input.processName);
    rec.runtimeLabel = input.framework;
    rec.port = input.port;
    rec.transport = input.transport;

    // Stable pin key uses project/process/transport/port — explicitly NO PID.
    std::wstring id = TransportLabel(rec.transport);
    id += L"|";
    id += std::to_wstring(rec.port);
    id += L"|";
    if (!rec.projectFolder.empty()) {
        id += L"dir:" + rec.projectFolder;
    } else if (!rec.processName.empty()) {
        id += L"proc:" + rec.processName + L"|name:" + ToLowerCopy(rec.displayName);
    } else {
        id += L"name:" + ToLowerCopy(rec.displayName);
    }
    rec.pinId = id;
    return rec;
}

bool DoesServiceMatchPin(const PinRecord& pin, const PinMatchInput& live) {
    if (pin.port == 0 || pin.port != live.port) return false;
    if (pin.transport != live.transport) return false;

    const std::wstring liveFolder = NormalizeFolder(live.projectFolder);
    const std::wstring liveProc = ToLowerCopy(live.processName);
    const std::wstring pinFolder = NormalizeFolder(pin.projectFolder);
    const std::wstring pinProc = ToLowerCopy(pin.processName);

    // Strong match: verified project folder matches.
    if (!pinFolder.empty()) {
        if (!liveFolder.empty()) {
            return pinFolder == liveFolder;
        }
        // Live service lacks folder: refuse to conflate a different/unknown app.
        return false;
    }

    // Medium match: no saved folder, so require matching process executable name
    // AND matching display/alias label if both are non-empty.
    if (!pinProc.empty() && !liveProc.empty() && pinProc != liveProc) {
        return false;
    }
    if (pinProc.empty() && liveProc.empty()) {
        return ToLowerCopy(pin.displayName) == ToLowerCopy(live.displayName);
    }
    if (!pinProc.empty() && liveProc.empty()) {
        return false;
    }
    return true;
}

void PinStore::Clear() {
    m_pins.clear();
}

int PinStore::FindMatchIndex(const PinMatchInput& live) const {
    for (size_t i = 0; i < m_pins.size(); ++i) {
        if (DoesServiceMatchPin(m_pins[i], live)) return static_cast<int>(i);
    }
    return -1;
}

bool PinStore::IsPinned(const PinMatchInput& live) const {
    return FindMatchIndex(live) >= 0;
}

bool PinStore::TogglePin(const PinMatchInput& live) {
    const int idx = FindMatchIndex(live);
    if (idx >= 0) {
        m_pins.erase(m_pins.begin() + idx);
        return false;
    }
    PinRecord rec = CreatePinRecord(live);
    if (rec.port == 0) return false;
    if (m_pins.size() >= kMaxPins) {
        m_pins.erase(m_pins.begin());
    }
    m_pins.push_back(std::move(rec));
    return true;
}

bool PinStore::RemovePinById(const std::wstring& pinId) {
    for (auto it = m_pins.begin(); it != m_pins.end(); ++it) {
        if (it->pinId == pinId) {
            m_pins.erase(it);
            return true;
        }
    }
    return false;
}

std::wstring PinStore::Serialize() const {
    // Versioned tab-separated line format (v1). Bounded length and safe escaping.
    std::wstring out;
    out += L"v1\n";
    for (const auto& p : m_pins) {
        out += EscapeField(p.pinId) + L"\t"
             + EscapeField(p.displayName) + L"\t"
             + EscapeField(p.projectFolder) + L"\t"
             + EscapeField(p.processName) + L"\t"
             + EscapeField(p.runtimeLabel) + L"\t"
             + std::to_wstring(p.port) + L"\t"
             + TransportLabel(p.transport) + L"\n";
    }
    return out;
}

size_t PinStore::Deserialize(const std::wstring& data) {
    m_pins.clear();
    if (data.empty()) return 0;

    std::vector<std::wstring> lines;
    size_t start = 0;
    while (start <= data.size()) {
        size_t end = data.find(L'\n', start);
        if (end == std::wstring::npos) end = data.size();
        std::wstring line = data.substr(start, end - start);
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) lines.push_back(std::move(line));
        if (end == data.size()) break;
        start = end + 1;
    }

    if (lines.empty() || lines[0] != L"v1") {
        return 0; // Unsupported or corrupt format: fail safely without crashing.
    }

    for (size_t li = 1; li < lines.size() && m_pins.size() < kMaxPins; ++li) {
        std::vector<std::wstring> parts;
        size_t ps = 0;
        while (ps <= lines[li].size()) {
            size_t pe = lines[li].find(L'\t', ps);
            if (pe == std::wstring::npos) pe = lines[li].size();
            parts.push_back(lines[li].substr(ps, pe - ps));
            if (pe == lines[li].size()) break;
            ps = pe + 1;
        }
        if (parts.size() < 7) continue;
        unsigned long parsedPort = 0;
        try {
            parsedPort = std::stoul(parts[5]);
        } catch (...) {
            continue;
        }
        if (parsedPort == 0 || parsedPort > 65535) continue;

        PinRecord rec;
        rec.pinId = UnescapeField(parts[0]);
        rec.displayName = UnescapeField(parts[1]);
        rec.projectFolder = NormalizeFolder(UnescapeField(parts[2]));
        rec.processName = ToLowerCopy(UnescapeField(parts[3]));
        rec.runtimeLabel = UnescapeField(parts[4]);
        rec.port = static_cast<std::uint16_t>(parsedPort);
        rec.transport = ParseTransport(parts[6]);
        if (rec.pinId.empty()) continue;
        m_pins.push_back(std::move(rec));
    }
    return m_pins.size();
}

// ----------------------------------------------------------------------------
// Search Parsing & Ranking
// ----------------------------------------------------------------------------

ParsedSearchQuery ParseSearchQuery(const std::wstring& raw) {
    ParsedSearchQuery q;
    q.raw = raw;

    size_t start = 0;
    while (start < raw.size() && std::iswspace(raw[start])) ++start;
    if (start < raw.size() && raw[start] == L'>') {
        q.isCommandMode = true;
        q.commandText = LowerTrim(raw.substr(start + 1));
        return q;
    }

    // Split on whitespace into tokens; recognize structured key:value filters.
    size_t i = start;
    while (i < raw.size()) {
        while (i < raw.size() && std::iswspace(raw[i])) ++i;
        if (i >= raw.size()) break;
        size_t j = i;
        while (j < raw.size() && !std::iswspace(raw[j])) ++j;
        std::wstring tok = LowerTrim(raw.substr(i, j - i));
        i = j;
        if (tok.empty()) continue;

        const size_t colon = tok.find(L':');
        if (colon != std::wstring::npos && colon > 0 && colon + 1 < tok.size()) {
            std::wstring key = tok.substr(0, colon);
            std::wstring val = tok.substr(colon + 1);
            if (IsKnownFilterKey(key)) {
                q.tokens.push_back({ key, val });
                continue;
            }
        }
        // Strip leading ':' for convenient ":4321" port search.
        if (tok.size() > 1 && tok[0] == L':') {
            bool allDigits = true;
            for (size_t k = 1; k < tok.size(); ++k) {
                if (!std::iswdigit(tok[k])) { allDigits = false; break; }
            }
            if (allDigits) {
                q.tokens.push_back({ L"port", tok.substr(1) });
                continue;
            }
        }
        q.tokens.push_back({ L"", tok });
    }
    return q;
}

std::vector<ScoredServiceMatch> SearchServices(
    const std::vector<SearchableService>& services,
    const ParsedSearchQuery& query) {
    std::vector<ScoredServiceMatch> matches;
    matches.reserve(services.size());

    if (query.IsEmpty()) {
        for (size_t i = 0; i < services.size(); ++i) {
            matches.push_back({ i, services[i].isPinned ? 2000 : (services[i].isDevServer ? 1000 : 0) });
        }
        return matches;
    }

    for (size_t i = 0; i < services.size(); ++i) {
        const auto& s = services[i];
        const std::wstring portStr = std::to_wstring(s.port);
        const std::wstring pidStr = std::to_wstring(s.pid);
        const std::wstring nameL = ToLowerCopy(s.displayName);
        const std::wstring projL = ToLowerCopy(s.projectName);
        const std::wstring aliasL = ToLowerCopy(s.customAlias);
        const std::wstring procL = ToLowerCopy(s.processName);
        const std::wstring rtL = ToLowerCopy(s.runtime);
        const std::wstring fwL = ToLowerCopy(s.framework);
        const std::wstring titleL = ToLowerCopy(s.pageTitle);
        const std::wstring protoL = ToLowerCopy(s.protocol);
        const std::wstring transL = ToLowerCopy(s.transport);
        const std::wstring catL = ToLowerCopy(s.category);
        const std::wstring addrL = ToLowerCopy(s.bindingAddress);
        const std::wstring statusL = ToLowerCopy(s.verificationStatus);

        int totalScore = 0;
        bool allMatched = true;

        for (const auto& tok : query.tokens) {
            int tokScore = 0;
            if (!tok.key.empty()) {
                if (tok.key == L"port") {
                    tokScore = (portStr == tok.value) ? 1000 : (portStr.rfind(tok.value, 0) == 0 ? 500 : 0);
                } else if (tok.key == L"pid") {
                    tokScore = (pidStr == tok.value) ? 900 : (pidStr.rfind(tok.value, 0) == 0 ? 450 : 0);
                } else if (tok.key == L"process") {
                    tokScore = FieldMatchScore(procL, tok.value, 700, 450, 260, 0);
                } else if (tok.key == L"framework") {
                    tokScore = std::max(FieldMatchScore(fwL, tok.value, 700, 450, 260, 0),
                                        FieldMatchScore(rtL, tok.value, 650, 400, 220, 0));
                } else if (tok.key == L"type") {
                    tokScore = FieldMatchScore(catL, tok.value, 650, 420, 260, 0);
                    if (tokScore == 0 && tok.value == L"dev" && s.isDevServer) tokScore = 600;
                } else if (tok.key == L"protocol") {
                    if (tok.value == L"tcp" || tok.value == L"udp") {
                        tokScore = (transL == tok.value) ? 650 : 0;
                    } else {
                        tokScore = FieldMatchScore(protoL, tok.value, 650, 420, 220, 0);
                    }
                } else if (tok.key == L"transport") {
                    tokScore = (transL == tok.value) ? 650 : 0;
                } else if (tok.key == L"status") {
                    if (tok.value == L"verified") tokScore = s.isVerifiedHttp ? 700 : 0;
                    else tokScore = FieldMatchScore(statusL, tok.value, 650, 420, 260, 0);
                }
            } else {
                // Free-text token: prioritize exact port and project/alias matches.
                tokScore = std::max({
                    FieldMatchScore(portStr, tok.value, 1200, 620, 280, 0),
                    FieldMatchScore(projL, tok.value, 1000, 720, 420, 120),
                    FieldMatchScore(nameL, tok.value, 980, 700, 410, 115),
                    FieldMatchScore(aliasL, tok.value, 960, 680, 400, 110),
                    FieldMatchScore(fwL, tok.value, 760, 520, 320, 90),
                    FieldMatchScore(rtL, tok.value, 680, 460, 280, 80),
                    FieldMatchScore(procL, tok.value, 660, 440, 260, 75),
                    FieldMatchScore(pidStr, tok.value, 620, 360, 180, 0),
                    FieldMatchScore(titleL, tok.value, 540, 360, 240, 65),
                    FieldMatchScore(catL, tok.value, 480, 320, 200, 0),
                    FieldMatchScore(protoL, tok.value, 420, 280, 160, 0),
                    FieldMatchScore(transL, tok.value, 400, 260, 140, 0),
                    FieldMatchScore(addrL, tok.value, 360, 240, 140, 0)
                });
            }

            if (tokScore <= 0) {
                allMatched = false;
                break;
            }
            totalScore += tokScore;
        }

        if (!allMatched) continue;
        if (s.isPinned) totalScore += 60;
        if (s.isDevServer) totalScore += 30;
        matches.push_back({ i, totalScore });
    }

    std::stable_sort(matches.begin(), matches.end(), [&](const ScoredServiceMatch& a, const ScoredServiceMatch& b) {
        if (a.score != b.score) return a.score > b.score;
        return services[a.index].port < services[b.index].port;
    });
    return matches;
}

std::vector<ScoredServiceMatch> SearchCommands(
    const std::vector<SearchableCommand>& commands,
    const std::wstring& commandText) {
    std::vector<ScoredServiceMatch> out;
    const std::wstring needle = LowerTrim(commandText);
    for (size_t i = 0; i < commands.size(); ++i) {
        if (needle.empty()) {
            out.push_back({ i, 100 });
            continue;
        }
        const int s = std::max({
            FieldMatchScore(ToLowerCopy(commands[i].title), needle, 900, 650, 380, 110),
            FieldMatchScore(ToLowerCopy(commands[i].keywords), needle, 700, 480, 260, 70),
            FieldMatchScore(ToLowerCopy(commands[i].subtitle), needle, 450, 300, 180, 50)
        });
        if (s > 0) out.push_back({ i, s });
    }
    std::stable_sort(out.begin(), out.end(), [](const ScoredServiceMatch& a, const ScoredServiceMatch& b) {
        return a.score > b.score;
    });
    return out;
}

// ----------------------------------------------------------------------------
// Centralized Action Registry
// ----------------------------------------------------------------------------

std::vector<ActionDefinition> BuildServiceActions(const ServiceActionCapabilities& c) {
    std::vector<ActionDefinition> actions;
    const bool webEligible = c.hasWebUrl && !c.isUdp && !c.isDatabase;

    // OPEN
    if (webEligible) {
        actions.push_back({
            ActionId::OpenInBrowser, L"open.browser", L"Open in Browser", L"Enter",
            ActionCategory::Open, UiIconId::Browser, !c.discoveryError,
            c.discoveryError ? L"Refresh discovery first" : L"", false, false,
            L"open browser launch website url http"
        });
        actions.push_back({
            ActionId::OpenWithBrowser, L"open.with", L"Open with…", L"Ctrl+Enter",
            ActionCategory::Open, UiIconId::OpenExternal, !c.discoveryError,
            c.discoveryError ? L"Refresh discovery first" : L"", false, false,
            L"open with browser picker chrome edge firefox"
        });
        if (c.hasVerifiedDocs) {
            actions.push_back({
                ActionId::OpenApiDocs, L"open.docs", L"Open API Documentation", L"",
                ActionCategory::Open, UiIconId::Book, !c.discoveryError,
                c.discoveryError ? L"Refresh discovery first" : L"", false, false,
                L"swagger openapi redoc docs api"
            });
        }
        actions.push_back({
            ActionId::OpenMobileCanvas, L"open.canvas", L"Open Mobile Canvas", L"Win+Alt+M",
            ActionCategory::Open, UiIconId::Device, !c.discoveryError,
            c.discoveryError ? L"Refresh discovery first" : L"", false, false,
            L"mobile canvas phone preview viewport"
        });
    }

    // COPY
    if (webEligible) {
        actions.push_back({
            ActionId::CopyUrl, L"copy.url", L"Copy URL", L"Ctrl+C",
            ActionCategory::Copy, UiIconId::Copy, !c.discoveryError,
            c.discoveryError ? L"Refresh discovery first" : L"", false, false,
            L"copy url address link localhost"
        });
    }
    if (c.port > 0) {
        actions.push_back({
            ActionId::CopyPort, L"copy.port", L"Copy Port", L"Ctrl+Shift+C",
            ActionCategory::Copy, UiIconId::Copy, true, L"", false, false,
            L"copy port number"
        });
    }
    if (c.pid > 0) {
        actions.push_back({
            ActionId::CopyPid, L"copy.pid", L"Copy PID", L"",
            ActionCategory::Copy, UiIconId::Copy, true, L"", false, false,
            L"copy pid process id"
        });
    }
    if (c.hasExecutablePath) {
        actions.push_back({
            ActionId::CopyExecutablePath, L"copy.exe", L"Copy Executable Path", L"",
            ActionCategory::Copy, UiIconId::Copy, true, L"", false, false,
            L"copy executable path binary"
        });
    }
    if (webEligible && c.hasLanUrl) {
        actions.push_back({
            ActionId::CopyLanUrl, L"copy.lan_url", L"Copy LAN URL", L"",
            ActionCategory::Copy, UiIconId::Network, !c.discoveryError,
            c.discoveryError ? L"Refresh discovery first" : L"", false, false,
            L"copy lan wifi ip url phone"
        });
    }

    // INSPECT
    actions.push_back({
        ActionId::ServiceDetails, L"inspect.details", L"Service Details", L"Ctrl+I",
        ActionCategory::Inspect, UiIconId::Info, true, L"", false, false,
        L"details inspect info process memory binding"
    });
    if (!c.isUdp && c.canVerifyHttp) {
        actions.push_back({
            ActionId::VerifyHttp, L"inspect.verify", L"Verify HTTP & Sample Resources", L"",
            ActionCategory::Inspect, UiIconId::Refresh, true, L"", false, false,
            L"verify probe http https latency check health"
        });
        actions.push_back({
            ActionId::CheckApiDocs, L"inspect.docs", L"Check API Documentation", L"",
            ActionCategory::Inspect, UiIconId::Book, true, L"", false, false,
            L"check swagger openapi docs"
        });
    }
    if (c.hasExecutablePath) {
        actions.push_back({
            ActionId::RevealExecutable, L"inspect.reveal", L"Reveal Executable in Explorer", L"",
            ActionCategory::Inspect, UiIconId::Folder, true, L"", false, false,
            L"reveal explorer binary executable folder"
        });
    }
    if (c.port > 0) {
        actions.push_back({
            ActionId::CopyServiceDetails, L"copy.details", L"Copy Service Details", L"",
            ActionCategory::Copy, UiIconId::Copy, true, L"", false, false,
            L"copy share details summary plain text"
        });
        actions.push_back({
            ActionId::CheckFreePort, L"inspect.freeport", L"Check Port Availability", L"",
            ActionCategory::Inspect, UiIconId::Search, true, L"", false, false,
            L"free port check availability bind occupied"
        });
        actions.push_back({
            ActionId::WatchPort, L"inspect.watch", L"Watch This Port\u2026", L"",
            ActionCategory::Manage, UiIconId::Info, true, L"", false, false,
            L"watch notify alert port change"
        });
    }
    if (c.hasProjectFolder) {
        actions.push_back({
            ActionId::OpenWorkspace, L"inspect.workspace", L"Reveal Project in Explorer", L"",
            ActionCategory::Inspect, UiIconId::Folder, true, L"", false, false,
            L"open workspace folder project explorer"
        });
        actions.push_back({
            ActionId::OpenInVsCode, L"inspect.vscode", L"Open Project in Editor", L"",
            ActionCategory::Inspect, UiIconId::Code, true, L"", false, false,
            L"vscode cursor antigravity zed editor code project"
        });
        actions.push_back({
            ActionId::OpenWithEditor, L"inspect.open_with_editor", L"Open With Editor\u2026", L"",
            ActionCategory::Inspect, UiIconId::Code, true, L"", false, false,
            L"choose editor vscode cursor antigravity visual studio zed"
        });
        actions.push_back({
            ActionId::OpenInTerminal, L"inspect.terminal", L"Open Terminal Here", L"",
            ActionCategory::Inspect, UiIconId::Terminal, true, L"", false, false,
            L"terminal shell powershell cmd wt project"
        });
        actions.push_back({
            ActionId::CopyWorkspacePath, L"copy.workspace", L"Copy Workspace Path", L"",
            ActionCategory::Copy, UiIconId::Copy, true, L"", false, false,
            L"copy workspace folder directory path"
        });
    }

    // MANAGE
    actions.push_back({
        ActionId::TogglePin, L"manage.pin", c.isPinned ? L"Unpin Service" : L"Pin Service", L"Ctrl+D",
        ActionCategory::Manage, c.isPinned ? UiIconId::PinFilled : UiIconId::Pin,
        c.port > 0, c.port == 0 ? L"No port to pin" : L"", false, false,
        L"pin unpin favorite bookmark"
    });
    actions.push_back({
        ActionId::AssignAlias, L"manage.assign_alias", L"Assign / Edit Alias\u2026", L"",
        ActionCategory::Manage, UiIconId::Pin,
        c.port > 0, c.port == 0 ? L"No port to alias" : L"", false, false,
        L"alias rename label custom name portpeek"
    });
    actions.push_back({
        ActionId::ViewAliases, L"manage.aliases", L"Port Aliases (.portpeek)", L"",
        ActionCategory::Manage, UiIconId::Pin, true, L"", false, false,
        L"alias portpeek workspace label"
    });
    if (c.port > 0) {
        actions.push_back({
            ActionId::HidePort, L"manage.hide_port", L"Hide This Port (Presentation Only)", L"",
            ActionCategory::Manage, UiIconId::Close, true, L"", false, false,
            L"hide exclude ignore port filter"
        });
    }
    actions.push_back({
        ActionId::HideApp, L"manage.hide_app", L"Hide This Application (Presentation Only)", L"",
        ActionCategory::Manage, UiIconId::Close, true, L"", false, false,
        L"hide exclude ignore app process filter"
    });

    // SHARE (only for TCP web-eligible services)
    if (webEligible) {
        actions.push_back({
            ActionId::TestOnPhone, L"share.phone", L"Test on Phone (LAN QR)", L"",
            ActionCategory::Share, UiIconId::QrCode, c.hasLanUrl,
            c.hasLanUrl ? L"" : L"Loopback-only binding has no LAN URL", false, false,
            L"phone qr mobile lan wifi test"
        });
        actions.push_back({
            ActionId::PublicTunnel, L"share.tunnel", L"Public Tunnel…", L"",
            ActionCategory::Share, UiIconId::Tunnel, true, L"", false, true,
            L"tunnel cloudflare localtunnel share public"
        });
    }

    // PROCESS (destructive — always separated visually, routed through Phase 2 stop_executor)
    if (!c.isUdp && !c.isWindowsSystem) {
        actions.push_back({
            ActionId::ReviewStop, L"process.stop", L"Review Stop Process…", L"",
            ActionCategory::Process, UiIconId::Stop, c.hasStableIdentity,
            c.hasStableIdentity ? L"" : L"Stable process identity unavailable",
            true, true,
            L"stop kill terminate free port process"
        });
    }

    return actions;
}

std::vector<ActionDefinition> BuildGlobalCommands(bool hasAnyWebUrl, bool hasDevServers, const std::wstring& canvasShortcut) {
    std::vector<ActionDefinition> cmds;
    cmds.push_back({ ActionId::CmdRefresh, L"cmd.refresh", L"Refresh Services", L"F5", ActionCategory::Inspect, UiIconId::Refresh, true, L"", false, false, L"refresh rescan reload discover" });
    cmds.push_back({ ActionId::CmdFreePortFinder, L"cmd.free", L"Free Port Finder", L"", ActionCategory::Inspect, UiIconId::Search, true, L"", false, false, L"free port check available occupied finder" });
    cmds.push_back({ ActionId::CmdPortWatches, L"cmd.watches", L"Port Watches", L"", ActionCategory::Manage, UiIconId::Info, true, L"", false, false, L"watch watches notify alert monitor" });
    cmds.push_back({ ActionId::CmdRecentHistory, L"cmd.history", L"Recent Services History", L"", ActionCategory::Inspect, UiIconId::Layers, true, L"", false, false, L"history recent previous dev services" });
    cmds.push_back({ ActionId::CmdDeveloperTools, L"cmd.devtools", L"Developer Tools", L"", ActionCategory::Inspect, UiIconId::DevTools, true, L"", false, false, L"developer tools markdown vscode terminal share" });
    cmds.push_back({ ActionId::CmdToolchainRadar, L"cmd.radar", L"Toolchain & PATH Radar", L"", ActionCategory::Inspect, UiIconId::Layers, true, L"", false, false, L"radar path toolchain node python git docker" });
    cmds.push_back({ ActionId::CmdBackgroundServices, L"cmd.background", L"Background Services", L"", ActionCategory::Inspect, UiIconId::Process, true, L"", false, false, L"background ide system windows internal" });
    cmds.push_back({ ActionId::CmdPortAliases, L"cmd.aliases", L"Port Aliases (.portpeek)", L"", ActionCategory::Manage, UiIconId::Pin, true, L"", false, false, L"aliases portpeek custom labels" });
    cmds.push_back({ ActionId::CmdEpheSessions, L"cmd.ephe", L"Ephe Sessions", L"", ActionCategory::Manage, UiIconId::Device, true, L"", false, false, L"ephe sessions integration" });
    cmds.push_back({ ActionId::CmdPreferences, L"cmd.preferences", L"Preferences", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"preferences settings theme browser hotkey startup sound" });
    cmds.push_back({ ActionId::CmdShortcuts, L"cmd.shortcuts", L"Keyboard Shortcuts", L"", ActionCategory::Manage, UiIconId::Keyboard, true, L"", false, false, L"shortcuts hotkey keybind global" });
    cmds.push_back({ ActionId::CmdExclusions, L"cmd.exclusions", L"Discovery Exclusions", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"exclude hide ignore app port" });
    cmds.push_back({ ActionId::OpenMobileCanvas, L"cmd.canvas", L"Open Mobile Canvas", canvasShortcut, ActionCategory::Open, UiIconId::Device, hasAnyWebUrl, hasAnyWebUrl ? L"" : L"No web service available", false, false, L"canvas mobile preview pip" });
    cmds.push_back({ ActionId::CmdCopyAllMarkdown, L"cmd.markdown", L"Copy All Ports as Markdown", L"", ActionCategory::Copy, UiIconId::Copy, hasDevServers, hasDevServers ? L"" : L"No active dev servers", false, false, L"copy markdown export summary share" });
    cmds.push_back({ ActionId::CmdExportSettings, L"cmd.export", L"Export Settings (JSON)\u2026", L"", ActionCategory::Manage, UiIconId::Copy, true, L"", false, false, L"export backup settings json" });
    cmds.push_back({ ActionId::CmdImportSettings, L"cmd.import", L"Import Settings (JSON)\u2026", L"", ActionCategory::Manage, UiIconId::Folder, true, L"", false, false, L"import restore settings json" });
    cmds.push_back({ ActionId::CmdResetSettings, L"cmd.reset", L"Reset Preferences to Defaults\u2026", L"", ActionCategory::Manage, UiIconId::Refresh, true, L"", true, true, L"reset defaults restore preferences" });
    cmds.push_back({ ActionId::CmdStopAllReview, L"cmd.stopall", L"Review Stop All Dev Servers\u2026", L"", ActionCategory::Process, UiIconId::Stop, hasDevServers, hasDevServers ? L"" : L"No active dev servers", true, true, L"stop all kill dev servers review" });
    cmds.push_back({ ActionId::CmdThemeSystem, L"cmd.theme.system", L"Theme: Follow Windows", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"theme appearance system follow windows" });
    cmds.push_back({ ActionId::CmdThemeDark, L"cmd.theme.dark", L"Theme: Dark", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"theme appearance dark" });
    cmds.push_back({ ActionId::CmdThemeLight, L"cmd.theme.light", L"Theme: Light", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"theme appearance light" });
    cmds.push_back({ ActionId::CmdThemeOled, L"cmd.theme.oled", L"Theme: OLED Black", L"", ActionCategory::Manage, UiIconId::Settings, true, L"", false, false, L"theme appearance oled black true black" });
    cmds.push_back({ ActionId::CmdExit, L"cmd.exit", L"Exit PortPeek", L"", ActionCategory::Process, UiIconId::Close, true, L"", false, false, L"exit quit close portpeek" });
    return cmds;
}

// ----------------------------------------------------------------------------
// Navigation Stack
// ----------------------------------------------------------------------------

NavigationStack::NavigationStack() {
    m_current.panel = PanelId::Main;
}

void NavigationStack::ResetToMain() {
    m_history.clear();
    m_current = NavSnapshot{};
    m_current.panel = PanelId::Main;
}

void NavigationStack::Push(PanelId nextPanel, const NavSnapshot& leavingState) {
    m_history.push_back(leavingState);
    m_current = NavSnapshot{};
    m_current.panel = nextPanel;
    m_current.selectedServiceKey = leavingState.selectedServiceKey;
}

bool NavigationStack::Pop(NavSnapshot& restored) {
    if (m_history.empty()) return false;
    restored = m_history.back();
    m_history.pop_back();
    m_current = restored;
    return true;
}

void NavigationStack::ReplaceCurrent(PanelId panel) {
    m_current.panel = panel;
    m_current.scrollY = 0;
    m_current.focusIndex = -1;
}

EscapeAction NavigationStack::ResolveEscape(bool hasActiveSearch) const {
    if (m_current.panel == PanelId::ContextualActions ||
        m_current.panel == PanelId::BrowserPicker) {
        return EscapeAction::ClosePopup;
    }
    if (m_current.panel == PanelId::Main && hasActiveSearch) {
        return EscapeAction::ClearSearch;
    }
    if (m_current.panel != PanelId::Main || !m_history.empty()) {
        return EscapeAction::NavigateBack;
    }
    return EscapeAction::DismissFlyout;
}

// ----------------------------------------------------------------------------
// Inline Feedback
// ----------------------------------------------------------------------------

void InlineFeedback::Show(FeedbackTone t, const std::wstring& msg, double nowMs, double duration) {
    visible = !msg.empty();
    tone = t;
    message = msg;
    shownAtMs = nowMs;
    durationMs = std::max(400.0, duration);
}

void InlineFeedback::Clear() {
    visible = false;
    message.clear();
}

bool InlineFeedback::IsActive(double nowMs) const {
    if (!visible) return false;
    return (nowMs - shownAtMs) < durationMs;
}

double InlineFeedback::Opacity(double nowMs, bool reducedMotion) const {
    if (!visible) return 0.0;
    const double elapsed = nowMs - shownAtMs;
    if (elapsed >= durationMs) return 0.0;
    if (reducedMotion) return 1.0;
    const double fadeIn = 120.0;
    const double fadeOut = 220.0;
    if (elapsed < fadeIn) return EaseOutCubic(elapsed / fadeIn);
    if (elapsed > durationMs - fadeOut) return EaseInCubic((durationMs - elapsed) / fadeOut);
    return 1.0;
}

} // namespace PortPeekCore
