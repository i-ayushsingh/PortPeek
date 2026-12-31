# PortPeek Architecture

Status: Phase 3 discovery is described below. The Phase 2 slice and earlier diagrams are retained as migration history. The remaining target sections are recommendations; see `docs/ISSUES.md` for acceptance gaps and `AGENTS.md` for engineering rules.

### Phase 3 discovery path

1. `src/platform/win32_discovery_source.cpp` collects TCP IPv4/IPv6 listeners and UDP IPv4/IPv6 local bindings from IP Helper. Each table has its own result, native error and retained row count. The worker resolves an owner with a creation timestamp; a process created after the sweep began is not accepted as that row's owner. TCP and UDP observations are not equivalent, and the UDP tables cannot distinguish connected UDP sockets.
2. `src/core/{endpoint_model,discovery_model,runtime_detection,project_metadata,service_classifier}` separates endpoint data from process metadata and classification. Endpoint keys include transport, family, normalized address, numeric IPv6 scope, port and binding kind. Service keys add `(PID, creation time)`. A group can contain several bindings for the same owner, transport and port; individual rows and group membership remain available. Same-port different owners or transports do not merge.
3. `src/core/discovery_engine.cpp` builds immutable snapshots. Process observations and enrichment are matched by identity. `src/services/live_alias_source.cpp` resolves verified project aliases independently of classification and records diagnostics. Missing ownership is displayed without eligibility for an action. Partial sweeps identify incomplete coverage; an entirely failed sweep leaves the previous snapshot cached and reports the failure.
4. `src/services/discovery_coordinator.cpp` owns a joined worker and a single pending refresh. It performs initial discovery, then waits 5 s after a completed sweep while visible or 30 s while hidden. Refresh supersedes older pending or running work; repeated in-flight verification of the same row coalesces. Opening the flyout uses cached rows; hiding it cancels/strips enrichment. The generation check occurs before publishing. `src/services/tray_discovery.cpp` projects rows on the worker and coalesces delivery through one posted window message. The tray switches to the delivered generation and reconciles selection by key; replacement or vanishing clears the selection.
5. `src/platform/win32_http_probe.cpp` uses Windows WinHTTP/Schannel, direct numeric destinations and current TCP listener/owner verification before and after successful requests. Redirects, cookies, automatic authentication, proxy discovery and client certificates are disabled. Chain building uses the local cache; trust errors are not ignored. See `docs/DECISIONS.md` for verification limits.
6. Stop review carries all currently observed TCP listeners for the chosen identity, including IPv6 scope. `stop_executor` owns fresh validation and execution as before. Notification review requests a new snapshot and cannot stop a process directly. Shell actions consume projected endpoint URLs; ambiguous overlapping ownership is withheld. Ephe and Radar discovery are opt-in worker jobs; Radar in the flyout uses passive file metadata. The previous synchronous TCP/HTTP functions remain for legacy regression coverage.

The Phase 3 worker does not change the renderer, browser-host lifecycle, public tunnel supervisor, or container/WSL introspection. The PEB cwd read is best effort for supported same-bitness Windows process layouts; unverified cwd is omitted. File and OS calls have bounds on data/work and observe cancellation between operations; synchronous platform calls can still delay the worker from reaching a cancellation point.

### Phase 2 implemented slice (historical, verified by automated tests)

- **Domain (`src/core/`, no Win32/UI headers):** `process_model.h` (`ProcessIdentity{pid, creationTime, imagePath, name}`, `ListenerEndpoint{protocol, addressFamily, address, port}`, `ListenerIdentity`, case-insensitive identity/endpoint comparison, explicit missing-identity state); `stop_policy.{h,cpp}` (protection classes for self/PortPeek/system-critical/protected names/out-of-scope, target validation, de-duplication by stable identity merging listeners, refusal list, impact/preview formatting, generation changes do not by themselves refuse because execution always revalidates); `stop_executor.{h,cpp}` (typed `StopStatus` outcomes including Stopped/AlreadyExited/PortReleased/PortStillOccupied/OwnershipChanged/AccessDenied/IdentityMismatch/GracefulShutdownUnsupported/TimedOut/PartiallyCompleted/Cancelled/Failed/ProtectedTarget/MissingIdentity, graceful-first execution, separate explicit force mode, cancellation-aware bounded waits, listener-release verification, batch outcome formatting); `notification_policy.{h,cpp}` (evidence kinds observed listener/possible orphan/confirmed conflict/unverified inference; history dedupe + cooldown; click decisions PresentFresh/ExpiredStillPresent/TargetGone/OwnershipChanged/MissingIdentity/ExpiredStale).
- **Platform seam (`src/platform/`):** `process_platform.h` defines a narrow `IProcessPlatform`/owned-process-handle interface; `win32_process.{h,cpp}` implements observation (`GetProcessTimes` creation time, image path/name), fresh identity-checked handle acquisition, retained verified handle for the action lifetime, TCP listener inspection and owner association, graceful request via owned top-level `WM_CLOSE`, explicit force termination, and identity revalidation. No elevated helper or tree/bulk process-name kill exists. Tests use deterministic `tests/fake_process_platform.h`.
- **Legacy shell integration (`src/tray.{h,cpp}`):** single stop workflow from row/bulk/notification review: capture `StopTarget` plan -> `StopPreview` impact view -> graceful execution on a worker thread (`CreateThread`, joined/cancelled during `Shutdown`) -> optional `StopForceConfirm` -> `StopResult` with per-target text; result posted to the UI thread via `WM_APP_STOP_RESULT`; success sound only when `AllSucceeded()`. Worker result exchange is mutex-scoped and no lock is held during UI/OS calls. Notification click opens a freshly rescanned `NotificationReview` view and never terminates; balloons are advisory ("possibly orphaned", inferred) with dedupe/cooldown.
- **Discovery (`src/ports.{h,cpp}`):** snapshot generation counter, per-process identity, explicit observed listener endpoints for the primary owner, and `otherListenerPids` for other owners on the same port (never stopped implicitly). `ListeningPort` remains a legacy port-grouped projection; discovery is still synchronous on flyout open (PERF-001/PORT-001 broader work remains).
- **Removed unsafe paths:** `ProcessUtil::TerminateProcessTreeByPid`/`TerminateProcessByPid`/elevated `taskkill` removed; `tray.cpp` has no direct termination calls; `tunnel.cpp` retains its owned child handle and terminates only that verified handle (no tree-kill). `process.{h,cpp}` now exposes `GetProcessIdentity` plus the documented orphan heuristic.
- **Build/packaging:** `build.bat` and `run_tests.bat` write only under `out\` and contain no process stop; `CMakeLists.txt` shares the source list (including Canvas/Radar/core/platform and `version.lib`, `/MT` runtime) and defines `portpeek_tests`; `build_installer.bat` packages `out\batch\PortPeek.exe` into `out\installer\`; `installer.nsi` requests cooperative close via `WM_CLOSE` with retry/cancel and preserves `HKCU\Software\PortPeek` user settings on uninstall; CI uploads isolated artifacts plus provenance hashes.
- **Remaining current-state coupling:** `TrayManager` is still a large controller and owns flyout view/render/actions; `ShowFlyout` still performs synchronous discovery/Ephe/Radar work; `tests/` still exercises legacy cases through the console runner (tray UI is not automated); tunnel supervisor, Canvas host, discovery model and unified background scheduler are untouched beyond Phase 2 safety seams.

## 1. Principles

Use a **modular monolith**: one lightweight native process and a small set of clear components, not a service mesh, plugin runtime or a class per noun. Win32 remains the platform boundary. The principal change is directional: domain decisions and background work move out of `src/tray.cpp`, so safety and reliability can be tested without a tray window.

- UI commands carry explicit targets and generations; they never act on a bare port or mutable row pointer.
- Presentation reads immutable snapshots. OS effects return typed results; UI does not infer success.
- The UI thread paints, routes and dispatches; it does no waits, socket probes, PATH scans or browser-handle polling.
- Each external resource has one owner with bounded shutdown and cancellation.
- Win32 adapters are behind narrow interfaces only where testing, ownership or replacement benefits.

## 2. Current architecture

### Dependency and ownership picture

```mermaid
flowchart TD
    Main["main.cpp: instance, Winsock, message loop"] --> Tray["TrayManager: shell, view, layout, input, actions"]
    Tray --> Ports["ports: TCP table snapshot + enrichment + browser/clipboard/export"]
    Tray --> Process["process: metadata, heuristics, force stop"]
    Tray --> Probe["probe: loopback HTTP guesses"]
    Tray --> Alias["alias: global map"]
    Tray --> LAN["lan: adapter choice"]
    Tray --> Config["config: HKCU + browsers"]
    Tray --> Theme["theme"]
    Tray --> Tunnel["tunnel: child, pipe, status"]
    Tray --> Canvas["canvas: browser HWND + toolbar"]
    Tray --> Radar["radar: PATH + child probes"]
    Tray --> Ephe["app_discovery: Ephe files/browser launch"]
    Ports --> Process
    Ports --> Probe
    Ports --> Alias
    Ports --> LAN
    Ports --> QR["qrcode/qrcodegen"]
    Canvas --> Config
    Tunnel --> Process
```

`src/main.cpp:22–86` owns process startup, single-instance activation and the Win32 loop. `TrayManager` is the composition root and de facto controller: a hidden shell window owns timers/hotkeys, flyout `HWND`, Canvas/tunnel managers and all view state (`src/tray.cpp:116–219,362–2817`). `RebuildFlyoutLayout` constructs one flat row vector; `FlyoutWndProc` paints and handles mouse/keyboard; `HandleItemClick` directly invokes services/OS actions (`362–1513,1686–2714`). A C++ singleton exposes Canvas (`canvas.cpp:100–196`); tunnel and probe/Radar state are file/static globals (`tunnel.cpp:14–18`; `probe.cpp:289–296`; `radar.cpp:202–210`).

Evidence of coupling: `ports.cpp:166–271` enumerates raw tables, discards endpoint identity, classifies and enriches rows, probes synchronously and combines alias/browser/display concerns; `process.cpp:367–439` mixes process-tree policy with termination; `ShowFlyout` calls discovery/enrichment before creating the window (`tray.cpp:1554–1560`); Canvas owns browser launch, HWND lookup, window policy and a second GDI toolbar (`canvas.cpp:204–551`). `run_tests.bat:13–15` omits `tray.cpp`, so this shell has no ordinary automated linkage.

### Lifecycle today

1. Acquire mutex or signal the existing hidden window.
2. Initialize theme, Winsock and `TrayManager`; install tray icon, optional hotkeys and periodic 3-second sync.
3. On flyout open/refresh, synchronously enumerate TCP listeners and Ephe sessions, occasionally scan PATH tools, create/fill one popup and route events through its WndProc.
4. Actions perform clipboard/browser/shell/process work directly; post-action rescans and short sleeps happen inside the handler.
5. On exit, destroy windows/managers, close managed tunnel handles, remove tray/startup resources as implemented and quit. Forced termination bypasses cleanup; external providers/browsers may survive.

## 3. Target architecture

### Layers and allowed dependencies

```mermaid
flowchart TD
    Shell["Application shell: lifecycle, tray, windows, routing, composition"] --> UI["Presentation: view state, components, renderer, input, accessibility"]
    UI --> Commands["Command dispatch: selected target + generation"]
    Shell --> Commands
    Commands --> Services["Background services and coordinators"]
    Services --> Domain["Domain models and pure policies"]
    Services --> Ports["Win32 platform adapters"]
    Domain --> Models["Shared value types only"]
    UI --> Models
    Commands --> Models
    Services --> Models
```

Dependencies point inward and downward. **Domain never includes Win32 or UI headers.** Services depend on domain and adapter interfaces. Shell composes concrete adapters, workers, services and windows. UI depends on commands/models, not service implementations or OS actions.

| Component | Single responsibility | Owns / must not own |
|---|---|---|
| Application shell | Instance/mutex, startup, tray icon, hotkey registration, top-level windows, composition, normal shutdown | Window lifecycle and message pump; not discovery policy or process calls |
| Tray/popover controller | Show/hide, one anchor/placement policy, route selection, focus capture, outside-click dismissal | No process enumeration, probing or command execution. Uses pure geometry policy and shell adapter |
| Presentation/renderer | Build a scene from view state, text layout, drawing, hit testing, animation, accessibility peers | No domain decisions. Platform-neutral geometry/state separated from Direct2D/Win32 binding |
| Navigation and selection state | Current surface, route stack, query, selected key, scroll/focus restoration | No copied listener data; preserve key across new snapshots |
| Command/action layer | Resolve a command from UI intent, capture target key+generation, create a stop/share/open plan, validate freshness, dispatch and publish operation state | No direct HWND/process code. Policy is pure; executor uses adapters |
| Listener discovery | Read TCP endpoint table, normalize bindings, associate process identity, produce immutable `ListenerSnapshot` | No probing, shell launching or painting |
| Process inspection | Resolve names, executable/command line, memory and creation time; expose identity and protected/access status | No heuristic UI labels and no termination |
| Service classification/enrichment | Combine observed fields, config and inferred labels with provenance/confidence; define service kind | No \"verified Swagger\" from a header guess; no OS calls |
| HTTP probing | Explicit HTTPS/HTTP client for selected targets, bounded reads/timeouts, redirect/TLS policy, cancellation | No automatic probing of every listener during tray sync; no UI strings as authority |
| Workspace/alias resolution | Project identity/path normalization, config schema, precedence, active workspace binding, change notifications | No single unqualified process-wide port map |
| Browser integration | Resolve trusted browser, open URL or show picker, report launch outcome | No string-built shell command scattered in UI |
| Mobile Canvas | One owned session per canvas: native frame/toolbar + host, device metrics, commands, capture, shutdown | No unrelated browser HWNDs or shared profile assumptions |
| LAN sharing | Adapter/route/bind analysis, URL eligibility, QR generation, reachability diagnostics | Does not promise phone reachability without evidence |
| Public tunnels | Provider capabilities/resolution/install consent, target disclosure, child supervision, URL readiness, stop/result | No global singleton, truncated URL-as-status, orphan children |
| Toolchain Radar | PATH enumeration and deterministic resolution model, metadata/version acquisition, diff/audit | No executable invocation without conscious policy; own worker |
| Integrations (Ephe/plugins) | External manifest/session provider with schema/trust level, mapping to models | No global app coupling; never treated as proof of process identity |
| Configuration | Typed settings, defaults, validation, migration, scoped storage, change events | Not scattered registry calls in UI; no silent persistence failures |
| Notifications | User-facing event with stable identity/action capability; decides whether presentation is allowed | Never a delayed force-kill trigger |
| Diagnostics/logging | Local bounded operation diagnostics, counters, export with privacy care | No telemetry upload or credential capture |
| Background scheduler | Work queue, cancellation, rate/debounce, coalesced delivery, shutdown | No UI assumptions; does not spawn unbounded threads |
| Win32 platform adapters | RAII handles/sockets/registry/files; TCP/process/network/shell/editor/clipboard/DWM calls | Minimal mechanics, no product policy |

**Not separate modules initially:** a generic event bus, dependency-injection framework, plugin host, one provider per Windows API, or separate process for discovery. A single worker/coordinator and cohesive service units are enough until measurements justify more.

### Suggested source organization (Phase 2 created only `src/core/` and `src/platform/`; others remain proposed)

Names are for dependency clarity; adjust to repository conventions when coding. Avoid moving everything at once.

```text
src/core/        Identities, snapshots, operation results, pure policies (no Win32)
src/platform/    Scoped Win32 resources and adapter implementations
src/services/    Discovery, enrichment, workspace, tunnel, canvas, radar, integrations
src/shell/       Lifecycle, tray, placement, scheduler composition
src/ui/          Renderer, components, layout/text, navigation/view state, accessibility
src/main.cpp     Thin entry point
```

Existing files remain until an extraction is characterized and migrated. A service does not have to become a DLL or separate executable.

## 4. State, identity and action safety

### Identity

A **process identity** is `(pid, creationTime)` from a consistent OS observation. A **listener identity** adds protocol, address family, local address, port and owning process identity; multi-bind records are not collapsed to a port key. A **service/project** groups related observed listeners by explicit or inferred key, with provenance. A **session identity** belongs to PortPeek-owned resources (tunnel, Canvas, managed server) with its own random ID and expected child identity. **Snapshot generation** is monotonically increasing and reflects what the UI displays. Ports alone are labels, never keys.

Process creation time must be read with the PID under an adapter that treats missing/inaccessible identity as unknown. Actions that need certainty fail closed rather than borrow a name or recreate a guessed identity. If two listeners share a process, the impact view says so. Persistent history/favorites need endpoint/project keys with honest scope; process identity is ephemeral.

### Snapshot and UI model

Discovery publishes an immutable `ListenerSnapshot { generation, observedAt, listeners, coverage/errors }`. Enrichment is separate and may complete later with source, timestamp and confidence. UI derives its view from snapshot + local view state (`query`, route, selected key, scroll/focus). On refresh, selection follows key; if absent, show \"no longer running\" and choose an adjacent row only by explicit UI policy—do not silently redirect a queued action.

A background coordinator owns the current snapshot; UI receives ownership-safe, coalesced messages/updates. UI reads state only on the UI thread; service state is synchronized in the worker or handed over immutably. No UI callback while holding locks.

### Commands, freshness and results

1. UI creates `StopCommand{expectedSnapshotGeneration, targetListenerKey/processIdentity, scope=one|selectedSet}`.
2. Pure policy produces a plan: resolved/current targets, shared PIDs, ports, escalation required, confirmation class. Bulk action lists distinct processes and listener impacts.
3. Immediately before execution the orchestrator takes a fresh OS observation and verifies the same process identity still owns the expected endpoint. Generation mismatch or missing identity gives `StaleTarget`; nothing is killed.
4. Execution prefers defined graceful shutdown, then an explicitly confirmed forced option where policy allows. It reports per-target state. It re-reads endpoint ownership to check whether the requested port/listener was actually released; \"process exited\" and \"port released\" are separate facts.
5. UI shows pending/success/partial/failed/denied/stale with reason and next action. Sound/notification only follow real outcome. A new action can never resolve an old row's PID by containing only an integer.

Notification actions are immediate-only navigation/details. Any later destructive action is initiated from a freshly inspected, explicit confirmation screen, never a stored PID in a balloon callback.

### Threading, cancellation and shutdown

- **UI thread:** Win32 message pumping, window state, painting, input, accessibility, command intent and result presentation.
- **Background coordinator/workers:** bounded job queue for TCP/process snapshot (cheap), probes, workspace/PATH disk work, version subprocesses, integrations, tunnel/canvas supervision. Use a small pooled model; don't create a thread per port or absent subsystem dependency.
- Each job has a cancellation scope and generation. Newer refresh cancels/supersedes stale optional work; opening the flyout shows cached state first. Socket waits, pipes and child waits are interruptible/bounded; callbacks verify job generation before publishing.
- Resource owner closes/cancels before dependent resources. Exit cancels background work, requests graceful child stop with deadline, then confirmed owned-force fallback and closes handles. A Job Object or equivalent may scope owned tunnel/browser helper children after lifecycle testing; do not let it kill unrelated manually launched browsers.
- Error propagation uses domain results: coverage gaps in snapshots, enrichment reason codes and action plans/outcomes. Pure policy functions return typed decisions, not `bool` plus a UI hint. Logging is local/bounded with clear privacy boundaries.

## 5. Module-specific target decisions

### Discovery and enrichment

Raw endpoint adapter returns each binding with owner PID; process adapter supplies identity/metadata. Discovery never probes HTTP. Classification takes observation + optional config and emits `kind`, label and confidence separately. HTTP enrichment runs only under an explicit policy (selected/targeted or user-enabled), with bounded concurrency/time/response bytes, cancellable requests, real HTTPS client behavior and provenance. A docs route is verified before being labeled verified. Latency is per service identity with timestamp; not a global static keyed by port.

### Workspace and aliases

Use an explicit workspace-config contract and structured parser. A workspace is identified by a normalized project/root path and may contain multiple services. Configuration precedence (`built-in default`, user, explicit workspace, per-port user override) is documented and testable. Load by active workspace/project context, not process current directory only. Config errors are surfaced without blocking other defaults. Do not persist inferred names as user settings.

### Mobile Canvas

Model `CanvasSession` as a dedicated utility window/controller owning a host adapter. The host can use WebView2/CDP; toolbar and frame belong to the same native session, not an independent always-top HWND. The session returns verified metrics and captures; open/close/crash/reload are explicit states. See `docs/DECISIONS.md` for recommended host/technology and unresolved runtime dependency choice.

### Public tunnels

One `TunnelSession` per approved share: target listener/service key and protocol, provider capability and consent, process identity, lifecycle state (`Preparing`, `Starting`, `AwaitingUrl`, `Ready`, `Stopping`, `Exited`, `Failed`), readiness proof, log drain and cleanup. UI observes events. No process-wide pipe globals and no URL string doubling as state. Provider fallback requires explicit consent, not silent `npx --yes`.

### Radar

Separate pure PATH model from executable probing. Output should identify search scope, first candidate under a defined resolution model, duplicates/alternative wrappers, alias/shadow uncertainty and unknown/missing entries. Worker executes approved metadata/CLI methods with limits and reports evidence. Audit is a snapshot report. Do not run commands when opening the tray; Radar is a deliberate window/service scan.

### Ephe and integrations

Keep a provider interface, but normalize manifests through a strict schema and a declared trust level. Discovery maps sessions to models; opening is a browser command. Verify identity before claiming live/owned status, expose stale/uncertain. No plugin loading in Phase 2–12 unless separately approved with sandbox/token/versioning.

### Notifications, settings, diagnostics

Notifications carry semantic event IDs and safe actions (open details), deduplicate by stable entity/generation and are suppressed for noise. Settings expose typed value + validation status; effective OS registrations are separate from desired preference. Diagnostics records bounded timing/outcomes locally; no telemetry or secrets.

## 6. Testing boundaries

| Boundary | Fast automated tests | Integration / manual |
|---|---|---|
| Identity, classification, selection, placement math | Pure deterministic fixtures; no windows | Multi-monitor layout/UI acceptance |
| Command/action policy | Fake current snapshot + expected target -> plan/stale/confirmation outcomes | Real process adapter against owned helper processes |
| Discovery model | Normalize raw bindings, duplicate owners, IPv4/IPv6, gaps | Windows TCP tables with controlled listeners and permissions |
| Probe client | Scripted socket/HTTP server cases, timeout/cancel/size/TLS algorithms | Real local TLS/redirect servers, selected apps |
| Config/aliases | In-memory/temp files + schema/errors/precedence | Upgrade/restart and user workspace fixtures |
| Services/coordinators | Fake clock/adapters, cancellation, concurrent snapshots/coalescing | Long-running resource and permission tests |
| Canvas host | Fake host protocol contract for metrics/touch/capture/close | Actual supported runtime, browser/device checks |
| Tunnel supervisor | Fake child/pipe/tree with URL bursts, failure/cancel | Opt-in local/public provider checks; never default CI exposure |
| Shell/renderer/accessibility | Testable scene/view state and geometry; optional UI automation | Tray overflow, DPI, explorer restart, keyboard/screen reader |

`run_tests.bat` omitting the current shell is evidence of the gap. New core libraries must compile into a console test target without linking `TrayManager`. Windows adapter tests use owned child fixtures, never machine-global process names.

## 7. Migration strategy

Do not rewrite all files or introduce an architecture that exists only on paper. Move behavior in characterized slices:

1. Establish regression baselines and safe build/test scripts. Add stable model/identity and pure target-safety policy beside existing code. Adapt the legacy tray to call policy, without redesigning it yet.
2. Extract process action planning/inspection and background orchestration. Replace unsafe notification/bulk success behavior. Add controlled integration fixtures.
3. Normalize raw listener records and move discovery into a worker-published immutable snapshot. Keep existing row projection via an adapter; preserve old interactions where safe but stop blocking UI.
4. Introduce typed configuration/project/workspace services and improve truthfulness of metadata/probes. Delegate existing UI branches to them.
5. Build the new native presentation shell behind an opt-in/route surface; share one placement/anchor policy and a testable scene model. Migrate main flyout, then contextual panels.
6. Rebuild Canvas, tunnels and Radar as dedicated owners against their contracts. Remove old paths only after parity tests/manual approval.
7. Add approved capabilities and polish after core safety/UI foundation. Re-evaluate budgets and packaging.

Each slice compiles, runs and has an adapter/feature boundary for rollback. Avoid a parallel permanent legacy framework; a temporary adapter bridges old row storage to new models and is deleted after cutover.
