#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include "phase3_tests.h"
#include "core/api_docs.h"
#include "core/discovery_engine.h"
#include "services/discovery_coordinator.h"
#include "platform/win32_discovery_source.h"
#include "platform/win32_http_probe.h"
#include "ports.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
using namespace PortPeekCore;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

class Checks {
public:
    void Check(bool value, const wchar_t* label) {
        ++total;
        if (!value) { ++failed; std::wcout << L"[FAIL] Phase 3: " << label << L"\n"; }
    }
    int total = 0;
    int failed = 0;
};

uint64_t NowMs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}

EndpointIdentity Tcp(uint16_t port, std::wstring address = L"127.0.0.1") {
    return {TransportProtocol::Tcp, AddressFamily::IPv4, std::move(address), 0, port, BindingType::TcpListener};
}

class FixtureSource final : public IDiscoverySource {
public:
    RawDiscoveryBatch batch;
    bool CollectRaw(const std::atomic<bool>& cancel, RawDiscoveryBatch& out) override {
        if (cancel.load()) return false;
        out = batch;
        return true;
    }
};

class FixtureProbe final : public IHttpProbe {
public:
    HttpProbeResponse ProbeLocal(const HttpProbeRequest& request, const std::atomic<bool>& cancel) override {
        ++calls;
        if (block.load()) {
            std::unique_lock<std::mutex> lock(mutex);
            started = true;
            ready.notify_all();
            if (!ready.wait_for(lock, 2s, [&] { return release; })) return {};
            cancelled = cancel.load();
            return {};
        }
        HttpProbeResponse result;
        result.attemptMade = true;
        result.completedAtUnixMs = NowMs();
        result.scheme = request.scheme;
        result.status = rootStatus;
        if (rootStatus == ProtocolVerification::CertificateVerificationFailed) {
            result.certificateVerificationFailed = true;
            return result;
        }
        result.statusCode = 200;
        if (request.path == L"/openapi.json") result.body = L"{\"openapi\":\"3.1.0\",\"paths\":{}}";
        else if (request.path == L"/docs") result.body = L"<html><div id='swagger-ui'></div><script>SwaggerUIBundle({url:'/openapi.json'})</script></html>";
        else result.body = L"<html><head><title>Fixture API</title></head><script src='app.js'></script></html>";
        return result;
    }
    std::atomic<int> calls{0};
    std::atomic<bool> block{false};
    std::atomic<bool> cancelled{false};
    std::mutex mutex;
    std::condition_variable ready;
    bool started = false;
    bool release = false;
    ProtocolVerification rootStatus = ProtocolVerification::HttpConfirmed;
};

void FillSource(FixtureSource& source, size_t size) {
    source.batch.lanIpv4 = L"192.168.1.100";
    for (size_t i = 0; i < size; ++i) {
        ProcessObservationInfo p;
        p.identity = {static_cast<Pid>(100 + i), 12345, L"C:\\Tools\\python.exe", L"python.exe"};
        p.runtime = ExtractRuntimeHints(L"python.exe -m uvicorn app:app", p.identity.name);
        p.project = {L"Fixture", L"C:\\Work\\Fixture", {}, {}, {}, {}, MetadataStatus::Missing, false, true};
        source.batch.endpoints.push_back({Tcp(static_cast<uint16_t>(3000 + i)), p.identity, false, false, NowMs()});
        source.batch.processes.push_back(std::move(p));
    }
}

void Domain(Checks& check) {
    FixtureSource source;
    FillSource(source, 1);
    const auto tcp = source.batch.endpoints.front();
    auto udp = tcp;
    udp.endpoint.transport = TransportProtocol::Udp;
    udp.endpoint.bindingType = BindingType::UdpLocalBinding;
    source.batch.endpoints.push_back(udp);
    auto ipv6 = tcp;
    ipv6.endpoint.address = L"0:0:0:0:0:0:0:1";
    ipv6.endpoint.addressFamily = AddressFamily::IPv6;
    source.batch.endpoints.push_back(ipv6);
    auto other = tcp;
    other.owner = {999, 0, {}, L"Unknown process"};
    other.ownerAccessDenied = true;
    source.batch.endpoints.push_back(other);
    source.batch.endpoints.push_back(tcp);
    source.batch.diagnostics.udpIpv6 = {true, false, ERROR_NOT_SUPPORTED, 0, L"Unavailable"};
    source.batch.diagnostics.tcpIpv4.succeeded = true;

    AliasCatalog catalog;
    catalog.AddExamples();
    const auto parsed = ParseAliasConfig(L"{\"3000\":\"Fixture API\",\"70000\":\"bad\"}", L"portpeek.json",
                                        AliasSourceKind::Workspace, L"C:\\Work\\Fixture");
    check.Check(parsed.valid && parsed.entries.size() == 1 && !parsed.diagnostics.empty(), L"JSON alias validation");
    const auto ini = ParseAliasConfig(L"3000=Global\n0=Invalid", L".portpeek.ini", AliasSourceKind::User, {});
    check.Check(ini.entries.size() == 1 && !ini.diagnostics.empty(), L"INI alias validation");
    catalog.ReplaceSource(AliasSourceKind::Workspace, L"C:\\Work\\Fixture", parsed.entries);
    catalog.ReplaceSource(AliasSourceKind::User, {}, ini.entries);
    AliasEntry alias;
    check.Check(catalog.Resolve(3000, L"c:\\work\\fixture\\nested", alias) && alias.alias == L"Fixture API", L"workspace precedence");
    check.Check(catalog.Resolve(3000, L"C:\\Work\\Fixture2", alias) && alias.alias == L"Global", L"no alias leakage to sibling project");
    check.Check(catalog.Resolve(5432, {}, alias) && alias.source == AliasSourceKind::ExampleDefault, L"built-in aliases identified as examples");

    StaticAliasSource aliases(catalog);
    FixtureProbe probe;
    DiscoveryEngine engine(source, aliases, &probe);
    std::atomic<bool> cancel{false};
    DiscoveryRequest request;
    request.requestGeneration = 1;
    auto background = engine.BuildSnapshot(request, cancel).snapshot;
    check.Check(static_cast<bool>(background), L"snapshot built");
    if (!background) return;
    check.Check(background->services.size() == 4 && background->displayGroups.size() == 3, L"preserve address families, transports and owners; dedupe identical rows");
    check.Check(background->diagnostics.partial && background->diagnostics.udpIpv6.errorCode == ERROR_NOT_SUPPORTED, L"partial table coverage and native error");
    check.Check(probe.calls == 0, L"background collection does not probe");
    const auto key = MakeServiceKey(tcp.endpoint, tcp.owner);
    const auto* loopback = background->FindService(key);
    check.Check(loopback && loopback->lan.eligibility == LanEligibility::LoopbackOnly && loopback->lan.candidateLanUrl.empty(), L"loopback never yields LAN URL");
    const auto rows = ProjectDiscoveryRows(*background);
    check.Check(rows.size() == 4 && rows.back().webUrl.empty() && rows.back().listeners.empty(), L"UDP projection never offers browser or TCP stop");
    check.Check(rows.front().otherListenerPids == std::vector<Pid>{999} && rows.front().webUrl.empty(), L"projection suppresses ambiguous action and preserves shared-owner context");
    check.Check(std::any_of(rows.begin(), rows.end(), [](const auto& row) { return row.webUrl == L"http://[::1]:3000"; }),
                L"unambiguous IPv6 projection targets the exact observed address");
    check.Check(LocalWebUrl(ipv6.endpoint, L"https") == L"https://[0:0:0:0:0:0:0:1]:3000", L"IPv6 URL is bracketed");
    check.Check(!DiscoveryEngine::IsProbeableLocalEndpoint(Tcp(9000, L"8.8.8.8")), L"public addresses ineligible");
    check.Check(!DiscoveryEngine::IsProbeableLocalEndpoint(udp.endpoint), L"UDP not probeable");

    request.requestGeneration = 2;
    request.reason = RefreshReason::UserRequested;
    request.selectedServiceKey = key;
    request.maxProbeTargets = 1;
    auto verified = engine.BuildSnapshot(request, cancel).snapshot;
    const auto* web = verified->FindService(key);
    check.Check(web && web->protocol.status == ProtocolVerification::HttpConfirmed && web->searchFields.pageTitle == L"Fixture API", L"explicit verification enriches selected row");
    check.Check(web && web->documentationOptions.size() == 2 && web->documentation.url == L"http://127.0.0.1:3000/docs", L"interactive plus machine docs and exact target URL");
    check.Check(probe.calls > 1 && probe.calls <= 10, L"bounded route candidates for selected service");
    const int calls = probe.calls.load();
    auto cached = engine.BuildSnapshot(request, cancel).snapshot;
    check.Check(probe.calls == calls && cached->FindService(key)->protocol.fromCache, L"bounded probe cache used for non-forced verification");
    request.forceFreshProbe = true;
    request.previousSnapshot = verified.get();
    probe.rootStatus = ProtocolVerification::CertificateVerificationFailed;
    auto rejected = engine.BuildSnapshot(request, cancel).snapshot;
    const auto* failed = rejected->FindService(key);
    check.Check(failed && failed->protocol.certificateVerificationFailed && !failed->IsWebActionEligible() && failed->documentation.url.empty(), L"certificate failure clears prior docs and web action");
    auto old = std::make_shared<DiscoverySnapshot>(*verified);
    for (auto& svc : old->services) {
        svc.protocol.measuredAtUnixMs = 1;
        svc.documentation.verifiedAtUnixMs = 1;
    }
    request.reason = RefreshReason::Background;
    request.previousSnapshot = old.get();
    auto stale = engine.BuildSnapshot(request, cancel).snapshot;
    check.Check(stale->FindService(key)->protocol.stale && stale->FindService(key)->documentation.url.empty(), L"expired evidence is stale and docs shortcut removed");

    auto replacement = tcp;
    replacement.owner.creationTime++;
    source.batch.endpoints = {replacement};
    request.previousSnapshot = verified.get();
    auto replaced = engine.BuildSnapshot(request, cancel).snapshot;
    check.Check(replaced->services[0].protocol.status == ProtocolVerification::Unverified && engine.Cache().Size() == 0, L"PID reuse invalidates enrichment and cache");
    check.Check(ResolveSelection(key, *replaced).status == SelectionStatus::ReplacedByDifferentProcess, L"replacement never retargets selection");
    check.Check(SelectDocumentationCandidates(verified->FindService(key)->classification, L"FastAPI").size() == 9, L"bounded API docs matrix");
    check.Check(ResolveSelection(key, DiscoverySnapshot{}).status == SelectionStatus::Vanished, L"vanished selection has typed result");
    SnapshotPublisher publisher;
    check.Check(publisher.Publish(verified) && !publisher.Publish(background) && publisher.Latest() == verified, L"out-of-order publication rejected");
    source.batch = {};
    check.Check(engine.BuildSnapshot(request, cancel).snapshot->services.empty(), L"empty endpoint tables");
    cancel.store(true);
    check.Check(engine.BuildSnapshot(request, cancel).cancelled, L"cancelled observation does not publish");

    ClassificationInput input;
    input.process = {42, 42, {}, L"postgres.exe"};
    input.runtime = ExtractRuntimeHints({}, input.process.name);
    input.port = 3000;
    auto result = ClassifyService(input);
    check.Check(result.primary == ServiceCategory::Database && !result.httpProbeEligible, L"database evidence outranks web-like port");
    input.process.name = L"unclassified.exe";
    input.runtime = {};
    result = ClassifyService(input);
    check.Check(!result.webCapable && !result.httpProbeEligible, L"port alone does not establish HTTP");
    input.process.name = L"python.exe";
    input.runtime = ExtractRuntimeHints(L"python.exe serve.py --password=private-value", input.process.name);
    input.project.frameworks = {L"Vite"};
    result = ClassifyService(input);
    check.Check(result.frameworkLabel.empty() && !result.webCapable && result.httpProbeEligible, L"Node manifest evidence does not label Python process");
    std::wstring detail;
    check.Check(!VerifyInteractiveDocsHtml(L"<html><title>Swagger UI</title><script src='spa.js'></script></html>", detail), L"SPA title alone is not interactive documentation");
    check.Check(!VerifyOpenApiJsonContent(L"{\"openapi\":\"3.1.0\" \"paths\":{}}", detail), L"malformed OpenAPI JSON rejected");
    check.Check(!VerifyOpenApiJsonContent(L"{\"data\":{\"openapi\":\"3.1.0\",\"paths\":{}}}", detail), L"nested OpenAPI-shaped data rejected");
    const auto python = ParsePyprojectToml(L"[project]\nname=\"fixture\"\n[dependencies]\nfastapi=\"1\"", L"pyproject.toml");
    check.Check(python.status == MetadataStatus::Available && python.projectName == L"fixture" &&
                python.frameworks == std::vector<std::wstring>{L"FastAPI"}, L"bounded TOML metadata including final line without newline");
    const auto node = ParsePackageJson(L"{\"name\":\"sample\",\"dependencies\":{\"vite\":\"1\"}}", L"package.json");
    input.runtime = ExtractRuntimeHints(L"node.exe server.js", L"node.exe");
    input.process.name = L"node.exe";
    input.project.frameworks = node.frameworks;
    result = ClassifyService(input);
    check.Check(node.projectName == L"sample" && result.frameworkLabel == L"Vite" &&
                result.confidence == DetectionConfidence::Likely, L"compatible package dependency has a likely framework label");
}

void Coordinator(Checks& check) {
    FixtureSource source;
    FillSource(source, 1);
    FixtureProbe probe;
    StaticAliasSource aliases(AliasCatalog{});
    std::mutex mutex;
    std::condition_variable ready;
    unsigned delivered = 0;
    DiscoveryCoordinator coordinator(source, aliases, &probe, nullptr, [&](const auto&) {
        { std::lock_guard<std::mutex> lock(mutex); ++delivered; }
        ready.notify_all();
    });
    auto waitFor = [&](uint64_t generation) {
        std::unique_lock<std::mutex> lock(mutex);
        return ready.wait_for(lock, 3s, [&] { return coordinator.Latest().generation >= generation; });
    };
    check.Check(waitFor(1) && probe.calls == 0, L"initial hidden discovery delivers without HTTP");
    coordinator.SetVisible(true);
    probe.block.store(true);
    const auto explicitGeneration = coordinator.Refresh({}, true);
    {
        std::unique_lock<std::mutex> lock(probe.mutex);
        check.Check(probe.ready.wait_for(lock, 3s, [&] { return probe.started; }), L"visible explicit request reaches probe adapter");
        coordinator.SetVisible(false);
        probe.release = true;
    }
    probe.ready.notify_all();
    uint64_t finalGeneration = 0;
    for (int i = 0; i < 20; ++i) finalGeneration = coordinator.Refresh({}, true);
    check.Check(waitFor(finalGeneration), L"repeated requests publish newest generation");
    check.Check(coordinator.Latest().generation > explicitGeneration && probe.calls == 1 && probe.cancelled,
                L"flyout close cancels active enrichment; hidden explicit requests do not probe");
    check.Check(delivered <= 22, L"notification delivery remains bounded by requests");
}

class OwnedSocket {
public:
    explicit OwnedSocket(SOCKET socket = INVALID_SOCKET) : value(socket) {}
    ~OwnedSocket() { if (value != INVALID_SOCKET) closesocket(value); }
    OwnedSocket(const OwnedSocket&) = delete;
    OwnedSocket& operator=(const OwnedSocket&) = delete;
    SOCKET const value;
};

uint16_t BindLoopback(SOCKET socket, int family, uint16_t port = 0) {
    if (socket == INVALID_SOCKET) return 0;
    sockaddr_storage storage{};
    int length;
    if (family == AF_INET) {
        auto& addr = reinterpret_cast<sockaddr_in&>(storage);
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        length = sizeof(addr);
    } else {
        auto& addr = reinterpret_cast<sockaddr_in6&>(storage);
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(port);
        addr.sin6_addr = in6addr_loopback;
        length = sizeof(addr);
    }
    auto* addr = reinterpret_cast<sockaddr*>(&storage);
    if (bind(socket, addr, length) || getsockname(socket, addr, &length)) return 0;
    return ntohs(family == AF_INET ? reinterpret_cast<const sockaddr_in&>(storage).sin_port
                                   : reinterpret_cast<const sockaddr_in6&>(storage).sin6_port);
}

void Integration(Checks& check) {
    OwnedSocket tcp(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    const uint16_t port = BindLoopback(tcp.value, AF_INET);
    check.Check(port && listen(tcp.value, 1) == 0, L"owned TCP IPv4 fixture listening");
    if (!port) return;
    OwnedSocket udp(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    check.Check(BindLoopback(udp.value, AF_INET, port) == port, L"owned UDP fixture at same port");
    OwnedSocket tcp6(socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP));
    const uint16_t port6 = BindLoopback(tcp6.value, AF_INET6);
    check.Check(port6 && listen(tcp6.value, 1) == 0, L"owned TCP IPv6 fixture listening");
    OwnedSocket udp6(socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP));
    check.Check(port6 && BindLoopback(udp6.value, AF_INET6, port6) == port6, L"owned UDP IPv6 fixture bound");

    auto source = PortPeekPlatform::CreateWin32DiscoverySource();
    RawDiscoveryBatch batch;
    std::atomic<bool> cancel{false};
    check.Check(source->CollectRaw(cancel, batch), L"live Windows collection returns observations");
    check.Check(batch.diagnostics.tcpIpv4.succeeded && batch.diagnostics.udpIpv4.succeeded &&
                batch.diagnostics.tcpIpv6.succeeded && batch.diagnostics.udpIpv6.succeeded, L"live coverage for all four Windows tables");
    const ProcessIdentity* owner = nullptr;
    for (const auto family : {AddressFamily::IPv4, AddressFamily::IPv6}) {
        for (const auto transport : {TransportProtocol::Tcp, TransportProtocol::Udp}) {
            const auto found = std::find_if(batch.endpoints.begin(), batch.endpoints.end(), [&](const auto& row) {
                return row.owner.pid == GetCurrentProcessId() && row.endpoint.transport == transport &&
                       row.endpoint.addressFamily == family && row.endpoint.port == (family == AddressFamily::IPv4 ? port : port6) &&
                       row.endpoint.IsLoopbackOnly() && row.owner.HasStableIdentity();
            });
            check.Check(found != batch.endpoints.end(), L"owned endpoint preserves local family, transport, address, port and identity");
            if (found != batch.endpoints.end() && family == AddressFamily::IPv4 && transport == TransportProtocol::Tcp) owner = &found->owner;
        }
    }
    if (!owner) return;
    auto sampler = PortPeekPlatform::CreateWin32ResourceSampler();
    ResourceSample sample;
    check.Check(sampler->Sample(*owner, sample) && sample.uptimeAvailable && !sample.cpuAvailable, L"first sample reports valid uptime and no fabricated CPU interval");
    std::this_thread::sleep_for(120ms);
    check.Check(sampler->Sample(*owner, sample) && sample.cpuAvailable && sample.memoryAvailable, L"latched elapsed CPU interval and live private/working-set bytes");
    auto wrongOwner = *owner;
    ++wrongOwner.creationTime;
    check.Check(!sampler->Sample(wrongOwner, sample), L"resource sample refuses mismatched creation time");

    auto serveOnce = [&](const std::string& response, std::string& received) {
        fd_set listeners;
        FD_ZERO(&listeners);
        FD_SET(tcp.value, &listeners);
        timeval timeout{2, 0};
        if (select(0, &listeners, nullptr, nullptr, &timeout) != 1) return;
        OwnedSocket client(accept(tcp.value, nullptr, nullptr));
        if (client.value == INVALID_SOCKET) return;
        DWORD bound = 500;
        setsockopt(client.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&bound), sizeof(bound));
        char request[2048]{};
        const int size = recv(client.value, request, sizeof(request), 0);
        if (size <= 0) return;
        received.assign(request, static_cast<size_t>(size));
        send(client.value, response.data(), static_cast<int>(response.size()), 0);
    };
    auto probe = PortPeekPlatform::CreateWin32HttpProbe();
    HttpProbeRequest request;
    request.endpoint = Tcp(port);
    request.observedBinding = request.endpoint;
    request.owner = *owner;
    std::string received;
    const std::string ok = "HTTP/1.1 200 OK\r\nContent-Length: 27\r\nConnection: close\r\n\r\n<title>Owned server</title>";
    std::thread server(serveOnce, std::cref(ok), std::ref(received));
    const auto result = probe->ProbeLocal(request, cancel);
    server.join();
    if (result.status != ProtocolVerification::HttpConfirmed) std::wcout << L"Live HTTP detail: " << result.failureReason << L"\n";
    check.Check(result.status == ProtocolVerification::HttpConfirmed && result.statusCode == 200 &&
                result.hasResponseLatency && result.hasConnectLatency && ExtractHtmlTitle(result.body) == L"Owned server", L"production HTTP adapter verifies loopback and measures connect and response separately");
    check.Check(received.rfind("GET / HTTP/", 0) == 0 && received.find("Cookie:") == std::string::npos &&
                received.find("Authorization:") == std::string::npos, L"fixture received credential-free GET");
    OwnedSocket redirectTarget(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    const auto redirectPort = BindLoopback(redirectTarget.value, AF_INET);
    if (redirectPort && listen(redirectTarget.value, 1) == 0) {
        const std::string redirect = "HTTP/1.1 302 Found\r\nContent-Length: 0\r\nConnection: close\r\nLocation: http://127.0.0.1:" +
            std::to_string(redirectPort) + "/other\r\n\r\n";
        std::thread redirectServer(serveOnce, std::cref(redirect), std::ref(received));
        const auto redirected = probe->ProbeLocal(request, cancel);
        redirectServer.join();
        fd_set listeners;
        FD_ZERO(&listeners);
        FD_SET(redirectTarget.value, &listeners);
        timeval immediate{};
        check.Check(redirected.statusCode == 302 && select(0, &listeners, nullptr, nullptr, &immediate) == 0,
                    L"production adapter returns redirect status without connecting to redirect target");
    } else {
        check.Check(false, L"owned redirect target fixture listening");
    }
    request.owner = wrongOwner;
    check.Check(!probe->ProbeLocal(request, cancel).attemptMade, L"production probe refuses mismatched process identity");
    request.owner = *owner;
    request.endpoint.address = L"192.0.2.1";
    check.Check(!probe->ProbeLocal(request, cancel).attemptMade, L"production probe refuses outbound target before I/O");
}

double Ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void Stats(const wchar_t* name, std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const auto p95 = (values.size() * 95 + 99) / 100 - 1;
    std::wcout << L" " << name << L"=" << values[values.size() / 2] << L"/" << values[p95];
}

uint64_t CurrentCpuTicks() {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    return (static_cast<uint64_t>(kernel.dwHighDateTime) + user.dwHighDateTime) * (1ULL << 32) +
        kernel.dwLowDateTime + static_cast<uint64_t>(user.dwLowDateTime);
}

void Resources(const wchar_t* phase) {
    DWORD handles = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    size_t threads = 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        THREADENTRY32 row{sizeof(row)};
        if (Thread32First(snapshot, &row)) {
            do { if (row.th32OwnerProcessID == GetCurrentProcessId()) ++threads; } while (Thread32Next(snapshot, &row));
        }
        CloseHandle(snapshot);
    }
    std::wcout << phase << L" private=" << memory.PrivateUsage << L" working_set=" << memory.WorkingSetSize
               << L" handles=" << handles << L" threads=" << threads << L"\n";
}

} // namespace

int RunPhase3Tests() {
    Checks check;
    Domain(check);
    Coordinator(check);
    Integration(check);
    std::wcout << L"[Phase 3] " << check.total << L" checks, " << check.failed << L" failures\n";
    return check.failed ? 1 : 0;
}

int RunPhase3Benchmarks() {
    std::wcout << L"Phase 3 Release console harness; milliseconds median/p95, 31 consecutive samples per row\n";
    std::atomic<bool> cancel{false};
    StaticAliasSource aliases(AliasCatalog{});
    FixtureProbe probe;
    for (const size_t count : {0u, 10u, 50u, 100u, 500u, 1000u}) {
        FixtureSource source;
        FillSource(source, count);
        DiscoveryEngine engine(source, aliases, &probe);
        DiscoveryRequest request;
        std::shared_ptr<const DiscoverySnapshot> previous;
        std::vector<double> build, project, cached;
        SnapshotPublisher publisher;
        for (uint64_t i = 1; i <= 31; ++i) {
            request.requestGeneration = i;
            request.previousSnapshot = previous.get();
            auto start = Clock::now();
            auto result = engine.BuildSnapshot(request, cancel);
            build.push_back(Ms(start));
            if (!publisher.Publish(result.snapshot)) return 1;
            previous = result.snapshot;
            start = Clock::now();
            auto rows = ProjectDiscoveryRows(*previous);
            project.push_back(Ms(start));
            start = Clock::now();
            auto latest = publisher.Latest();
            cached.push_back(Ms(start));
            if (rows.size() != count || !latest) return 1;
        }
        std::wcout << L"fixture=" << count;
        Stats(L"build", build); Stats(L"projection", project); Stats(L"cached", cached);
        std::wcout << L"\n";
    }
    auto source = PortPeekPlatform::CreateWin32DiscoverySource();
    DiscoveryEngine real(*source, aliases, &probe);
    DiscoveryRequest request;
    std::vector<double> live;
    auto start = Clock::now();
    auto first = real.BuildSnapshot(request, cancel);
    const double cold = Ms(start);
    if (!first.snapshot) return 1;
    request.previousSnapshot = first.snapshot.get();
    for (int i = 0; i < 31; ++i) {
        start = Clock::now();
        if (!real.BuildSnapshot(request, cancel).snapshot) return 1;
        live.push_back(Ms(start));
    }
    const auto& d = first.snapshot->diagnostics;
    std::wcout << L"live=" << first.snapshot->services.size() << L" tcp4/tcp6/udp4/udp6=" << d.tcpIpv4.rawRowCount << L"/"
               << d.tcpIpv6.rawRowCount << L"/" << d.udpIpv4.rawRowCount << L"/" << d.udpIpv6.rawRowCount << L" cold=" << cold;
    Stats(L"warm", live);
    std::wcout << L"\n";
    std::vector<double> legacy;
    for (int i = 0; i < 31; ++i) {
        start = Clock::now();
        const auto rows = EnumerateListeningTcpPorts(false);
        legacy.push_back(Ms(start));
        if (i == 0) std::wcout << L"legacy_tcp_only_rows=" << rows.size();
    }
    Stats(L"legacy_sync_no_http", legacy);
    std::wcout << L"\n";

    Resources(L"before coordinator");
    std::mutex mutex;
    std::condition_variable ready;
    DiscoveryCoordinator coordinator(*source, aliases, &probe, nullptr, [&](const auto&) {
        std::lock_guard<std::mutex> lock(mutex);
        ready.notify_one();
    });
    auto waitFor = [&](uint64_t generation) {
        std::unique_lock<std::mutex> lock(mutex);
        return ready.wait_for(lock, 5s, [&] { return coordinator.Latest().generation >= generation; });
    };
    if (!waitFor(1)) return 1;
    Resources(L"with coordinator");
    const auto idleCpu = CurrentCpuTicks();
    start = Clock::now();
    std::this_thread::sleep_for(2s);
    std::wcout << L"hidden idle wall_ms=" << Ms(start) << L" cpu_ms=" << (CurrentCpuTicks() - idleCpu) / 10000.0 << L"\n";
    std::vector<double> refresh, dispatch;
    const auto activeCpu = CurrentCpuTicks();
    const auto activeStart = Clock::now();
    for (int i = 0; i < 31; ++i) {
        start = Clock::now();
        const auto generation = coordinator.Refresh();
        dispatch.push_back(Ms(start));
        if (!waitFor(generation)) return 1;
        refresh.push_back(Ms(start));
    }
    std::wcout << L"hidden repeated wall_ms=" << Ms(activeStart) << L" cpu_ms=" << (CurrentCpuTicks() - activeCpu) / 10000.0
               << L" HTTP requests=" << probe.calls.load();
    Stats(L"dispatch", dispatch); Stats(L"worker_to_delivery", refresh);
    std::wcout << L"\n";
    Resources(L"after repeated refresh");
    return probe.calls == 0 ? 0 : 1;
}
