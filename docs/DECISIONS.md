# Architecture and Product Decisions

This is a decision log, not a backlog. **Approved** means given by the product owner for this overhaul. **Recommended** is a Phase 1 proposal requiring explicit acceptance before implementation; **Open** needs product-owner input. No item below records implementation as completed.

## Approved product decisions

| ID | Decision | Consequences |
|---|---|---|
| AD-01 | Windows-first | Design and validation prioritize Windows shell, DPI, accessibility and distribution. Exact Windows versions remain open. |
| AD-02 | Native C++ and Win32 foundation | Use established native stack; no language/framework migration. |
| AD-03 | No mandatory WebView for primary interface | Core tray works without WebView2/Electron; optional utility dependencies need separate approval. |
| AD-04 | Tray-first interaction | Primary discovery/actions begin in tray flyout; dedicated floating utilities are allowed. |
| AD-05 | Local-first | Core needs no account or cloud service; no telemetry or mandatory accounts. |
| AD-06 | Optional dependencies allowed for advanced modules | Dependency must be scoped, disclosed, with failure/fallback; no automatic global dependency. |
| AD-07 | Genuine Mobile Canvas goal | Eventually provide real mobile viewport emulation and integrated device controls, not just resized browser. |
| AD-08 | Preserve existing useful functionality through migration | No silent abandonment; capability must remain reachable/understandable. |
| AD-09 | Safety/correctness before feature expansion | Critical action/identity defects precede new tools. |
| AD-10 | Executable size target undecided | Track size, don't impose arbitrary KB cutoff compromising safety/quality. |
| AD-11 | Performance and resource efficiency core requirements | Measure and budget; no UI-thread blocking or runaway helpers. |
| AD-12 | No telemetry or mandatory accounts | Diagnostics remain local and privacy-aware. |
| AD-13 | Phase 2 safe process-stop policy (owner-approved) | Stopping processes may be offered only through the unified fresh-validation workflow: stable `(pid, creationTime)` identity plus listener ownership captured on selection and revalidated before action; no automatic/policy-free termination, no action from a notification, no automatic privilege escalation, no silent force fallback, no unrelated console-group or parent/child expansion; uncertain/denied/protected targets fail closed with a reason; graceful attempt first and a separate explicit force confirmation; per-target typed outcomes plus listener-release verification; success feedback only after verified outcome. Resolves OD-02 for the current scope. |
| AD-14 | Phase 2 build/packaging safety (owner-approved) | Build and test scripts never force-kill user applications and write to isolated `out\` directories while preserving root artifacts; installer/uninstaller request cooperative close with retry/cancel and never kill by image name; uninstall preserves user settings under `HKCU\Software\PortPeek` unless the user explicitly removes them; supported build configurations share one authoritative source list and the CI records provenance. Signing/version policy remains open (OD-09). |
| AD-15 | Phase 3 authoritative local discovery (owner-approved scope) | Include Windows TCP and UDP across IPv4 and IPv6. Publish immutable asynchronous snapshots, identify endpoints by binding and process identity, and keep app-level requests explicit and local. Phase 2 action authority remains in the stop executor. |
| AD-16 | Phase 7 Floating Mobile Canvas via WebView2 Evergreen (owner-approved, Batch 4) | Use Microsoft Edge WebView2 Evergreen Runtime (`Microsoft.Web.WebView2 1.0.4443.33`, BSD-3-Clause, static `WebView2LoaderStatic.lib`) **exclusively** for the demand-loaded Floating Mobile Canvas inside one native Win32/Direct2D host window. Zero bundled Chromium, zero extra shipped DLLs, dedicated `%LOCALAPPDATA%\PortPeek\WebView2` profile, no web messaging/host objects. Core PortPeek tray remains 100% native and works when WebView2 is absent. |
| AD-17 | Same-executable isolated `--canvas` child process (Batch 4.5 evidence-backed) | Empirical 25-cycle profiling showed monotonic in-process retention (`50.82 MB` → `100.24 MB`, `Callbacks=0`, `GDI=7`, `USER=7`, `Wv2Procs=0`) inside `EmbeddedBrowserWebView.dll`/D3D11. Move Canvas/WebView2 into an on-demand `PortPeek.exe --canvas` child process (`src/canvas_process.{h,cpp}`) with parent watchdog, fixed `WM_COPYDATA` allowlist, strict URL checks, cooperative `WM_CLOSE`, and zero additional distributed binaries. Closing Canvas returns 100% of WebView2/D3D11 memory to the OS immediately. |

## Phase 3 implementation decisions

- **Evidence:** `Confirmed` labels a directly recognized executable/launcher mode or verified user-requested observation; `Likely` labels compatible metadata or recognizable layout; `Unknown` covers missing or weak evidence. A framework's presence in dependencies does not prove a socket speaks HTTP. Ports and aliases do not grant authority or establish app protocol.
- **Project and alias precedence:** A verified local cwd supplies a fixed-name, shallow manifest search (`package.json`, `pyproject.toml`, `Cargo.toml`, or an observed `.csproj` basename; start + at most four parents). No recursive search, scripts or dependency installs. Aliases prefer the nearest matching workspace over user config; within a workspace `portpeek.json` overrides `.portpeek`, then `.portpeek.ini`; within a file the final valid entry wins. Built-in examples are identified separately. Display labels prefer explicit alias, project/directory, runtime, framework and executable. Aliases label bindings; they do not change their identity or select a different project. Existing port-only user aliases remain port labels, not action selectors.
- **Scheduling and data retention:** The worker keeps short-lived process and workspace lookups (30 s; process identity checked every sweep). Resources sample a selected verified process on demand. Protocol observations expire after 60 s; failure cache entries expire after 15 s, successful requests after 60 s, 128 entries maximum; measurement history holds six observations per surviving endpoint in memory. Explicit row verification bypasses the cache. No full command line, environment, credentials, manifests or bodies are saved to disk by discovery.
- **Verification:** F5 and background passes collect bindings without HTTP. The UI requests a fresh selected-service check; the engine caps each sweep at four eligible targets, with a one-target UI policy. It schedules at most nine documentation paths per target within a five-second dispatch budget. Requests use 350 ms connect / 900 ms HTTP operation defaults, 16 KiB headers and up to 32 KiB body, sequentially. WinHTTP controls operation timeouts; closing the flyout cancels between operations and prevents late delivery. Auth challenges and redirects do not verify a docs route. TLS protocol errors remain unknown unless WinHTTP identifies a certificate error; a failed certificate never produces trusted HTTPS. Local connection timing and time to HTTP response headers are separate. HTTP code is independent of observed binding presence.
- **LAN:** IPv4 wildcard/specific-interface HTTP uses adapter information only for candidate URLs. Loopback has no LAN candidate; scoped and IPv6-only bindings are modeled without IPv4 LAN URLs. PortPeek does not test reachability from another device or change firewall, interface or routing state.

| Runtime family | Recognized signals and scope |
|---|---|
| Node.js, Bun, Deno | Executable/launcher and compatible dependency/CLI evidence for Vite, Next.js, Nuxt, Astro, Angular, SvelteKit, Express and NestJS. |
| Python | Python/`py` executable, module/launcher evidence for FastAPI/Uvicorn, Gunicorn, Flask, Django, Streamlit, Gradio and `http.server`; limited Python project metadata. |
| .NET and Java | `dotnet`, IIS/IIS Express and ASP.NET hints; Java executable and Spring Boot launch markers. No arbitrary published-binary framework detection. |
| PHP, Ruby, Go, Rust | PHP `-S`, Rails launcher evidence; Go/Air and Go build cache, Cargo/Rust and build-tree paths. Unknown binaries remain unknown. |
| Native servers and utilities | Known web-server, databases, Redis/Valkey, Ollama, Docker, IDE, browser and Windows executables. Docker is a utility/host observation; no container discovery is inferred. |

Known API candidates include FastAPI `/docs`, `/redoc`, `/openapi.json`; Spring `/v3/api-docs` and Swagger UI routes; ASP.NET `/swagger`, `/swagger/index.html` and the known default JSON path; generic API evidence supports the same bounded candidate set including `/swagger-ui` and `/swagger.json`. Valid top-level OpenAPI/Swagger JSON and interactive Swagger UI/ReDoc markup are distinct. Unsupported custom routes, oversized documents, generic HTML and SPA fallbacks do not gain a shortcut. No redirect is followed, including redirects on the same host.

## Phase 2 implementation notes (recorded after implementation)

The owner approved Phase 2 implementation with the policy in AD-13/AD-14. Implemented boundaries: pure identity/stop/notification policy in `src/core/` (no Win32/UI headers), a narrow `IProcessPlatform` seam with a Win32 adapter in `src/platform/win32_process.{h,cpp}` and deterministic fake in tests, and legacy tray integration that captures stop plans, previews impact, runs stop work on a bounded worker thread, and delivers typed results to the UI. The Phase 1 recommendations below (Direct2D/DirectWrite, WebView2/CDP Canvas host) remain **recommended, not approved** and are not implemented by Phase 2.

## Recommended native UI direction (not yet approved)

### Recommendation

Adopt **Direct2D 1.1 + DirectWrite** for a new custom native presentation layer, with Windows composition/DWM for window material/corner integration and a separately implemented UI Automation provider. Keep the native app/tray shell; migrate existing custom view to a testable scene/view model. This is a rendering/UI-foundation change, not a new language or mandatory WebView.

### Alternatives

| Option | Strengths | Costs/risks | Recommendation |
|---|---|---|---|
| Existing GDI painter | Small, already present, quick to prototype | Weak modern antialias/typographic layout, manual DPI/focus/accessibility/component work; current window/view coupling | Preserve during migration; replace interactive primary UI |
| GDI+ | Rich 2D paths/images, familiar Win32 | Slower immediate-mode drawing, aging text/layout, no modern accessibility, little benefit over Direct2D | Not preferred |
| Direct2D/DirectWrite | Hardware-accelerated/software fallback, quality text/layout/glyphs, DIPs, testable rendering, fits lightweight native | Must build component/hit-test/focus/accessibility discipline; COM/resource lifetime learning curve | **Recommended** |
| Windows composition APIs | Effective modern backdrop/motion/clip composition | Not an application-control or text-layout framework alone; composition complexity | Use selectively for materials/presentation, not substitute UI |
| WinUI 3/Windows App SDK | Modern controls/accessibility built in | Runtime/packaging requirements and framework migration weight; native dependency/policy decision; overkill for lightweight tray | Not recommended for this overhaul unless product scope changes |
| Web UI shell (WebView2/Electron) | Fast layout/design iteration | Violates primary-interface constraint; heavier dependency/lifecycle; accessibility bridge and integration costs | Rejected for primary shell |

Accessibility remains an explicit cost: custom drawing requires UI Automation peers, keyboard focus order and contrast validation. DirectWrite solves text quality/layout, not semantic controls. The renderer can also be exercised through WARP/software surfaces for deterministic screenshot/hit-test tests.

## Recommended Mobile Canvas direction (not yet approved)

### Recommendation

Use **Chromium DevTools Protocol (CDP) emulation** behind a `CanvasHost` boundary, in a **dedicated native device-frame window** with integrated controls. For the first production host, prefer **WebView2 used exclusively for Canvas**, as an optional module with a dedicated user-data folder and runtime availability/error state. Do not keep the external visible browser + independent toolbar as the long-term design.

CDP is the emulation contract: device metrics (CSS viewport, screen, DPR, orientation), mobile/touch/UA overrides, navigation/reload, and content-scoped capture should be explicit and testable. Host availability is reported, not silently replaced by launching an arbitrary browser. If product requirements demand a browser other than the configured WebView2 runtime or installation-free behavior, revisit a supervised dedicated Chromium host behind the same interface before implementation.

### Alternatives

| Option | Viewport/mobile accuracy | Lifecycle/isolation | Runtime/memory/distribution | Verdict |
|---|---|---|---|---|
| Current external browser HWND + toolbar | Outer bounds + UA request only; not accurate | Poor: independently draggable/closable, lookup by launch PID fails with existing profile | Small app delta; browser external; no controlled capture/profile | Replace; high risk |
| External Chromium launched with DevTools Protocol | High Chromium emulation if protocol fully wired | Better if PortPeek launches owned process + isolated profile + pipe/CDP port; compatibility/upgrade differences | Installed browser or managed distribution; memory dominated by Chromium processes | Viable fallback / expert host |
| WebView2 + CDP for Canvas only | Same Chromium-class capability as runtime supports; must verify metrics/touch/capture | Strong: PortPeek owns composition/controller, isolated data folder, no visible external chrome; still requires correct shutdown/CDP lifecycle | Evergreen Edge runtime often installed; optional dependency, substantial browser memory only while open; runtime version variability | **Recommended first host**, pending dependency policy |
| Embedded Chromium/CEF | High control and same CDP options | Strong but larger update/security surface; multi-process packaging | Bundled runtime size and maintenance burden | Not first choice |
| Browser tooling handoff / real device | High fidelity in that environment, not integrated | External; little ownership | Low native overhead, requires tools/device | Useful optional workflow, not primary Canvas |

None becomes an actual iPhone/Safari emulator. UI copy and tests must state simulated viewport/browser semantics. Product owner must approve optional runtime policy and whether installed browser profiles/proxies are in scope. Screenshots must use host/CDP content capture, not whole-desktop `BitBlt`.

## Recommended application architecture (not yet approved)

Use a **modular monolith** with a testable domain/command layer, background services and thin Win32 shell/presentation. Full boundaries are in `docs/ARCHITECTURE.md`.

- Alternatives rejected for now: complete rewrite in another stack (violates AD-02), microservices/plugin host (overhead without evidence), retaining all decisions in tray then scaling with more switches (failed safety/testability).
- Consequence: incremental adapters during migration; avoid duplicating long-term logic in old and new layers.
- First extract **action safety and identity** before UI redesign, because new visuals cannot make stale PID/kill behavior trustworthy.

## Recommended state/action model (not yet approved)

- Stable process identity `(pid, creation time)` + listener endpoint key; immutable generation-tagged snapshots; local UI state keyed by listener key.
- Typed stop planner/executor with fresh validation, impact preview, de-duplication, graceful-first and explicit forced option, per-target outcome and release check.
- Background coordinator with cancellation/coalescing; no blocking API in UI; typed errors/coverage gaps.
- Notification opens context only, never directly executes kill.

These are engineering recommendations derived from PROC-001/PROC-002 and related findings. They do not authorize process-control behavior changes beyond approved Phase 2 scope.

## Other architectural recommendations

| Topic | Recommendation | Why / consequence |
|---|---|---|
| Primary window placement | One pure placement policy; obtain tray/icon rect via supported shell API where reliable, retain validated click anchor fallback; recompute from anchor on resize | Fixes TRAY-001 overflow/navigation jump without duplicating heuristics |
| Canvas dependency | Scoped optional module, explicit runtime error/install path | Honors AD-03/AD-06; avoids breaking core tray |
| Config | Typed per-user settings + explicit schemas/migrations; portable mode later | Reduces registry/scattered parsing; preserves user data |
| Workspace aliases | Explicit normalized workspace binding and structured parser | Fixes unwired/unclear current behavior |
| Tunnel provider | Explicit consent and supervised `TunnelSession`; no silent `npx --yes` | Exposure and child-lifecycle safety |
| Test architecture | Domain/policy tests independent of shell; controlled Win32 adapters + opt-in integration | 41 smoke cases do not cover primary risks |
| Build | Single authoritative native build configuration; process-neutral scripts | Prevents CMake/batch drift and accidental app kills |
| Diagnostics | Local bounded logs/operation outcomes; privacy-aware exports | Reliable support without telemetry |

## Unresolved product-owner decisions

| ID | Question | Impact if unresolved |
|---|---|---|
| OD-01 | Exact supported Windows releases and architectures; is ARM64 a release target? | APIs/manifest/CI/installer verification |
| OD-02 | **Resolved for Phase 2 by AD-13:** PortPeek may offer stopping observed processes it did not launch only through the validated preview/confirmation workflow; privilege/force rules are fixed in AD-13. Revisit only if product scope changes. | PROC-001 safety policy and UI |
| OD-03 | Canvas host/dependency policy: acceptable WebView2 runtime requirement/remediation, or must Canvas work offline with managed Chromium? | CANVAS architecture/distribution |
| OD-04 | What Canvas fidelity is promised: responsive approximation vs Chromium mobile emulation; is real-device fidelity required? | Positioning, acceptance criteria, host capability |
| OD-05 | Is public sharing a core utility or opt-in developer tool? Which providers and consent? | TUNNEL UX/dependencies/security |
| OD-06 | Is Ephe a required integration/source of truth or optional example? Are third-party plugins/CLI in foreseeable scope? | Extensibility/trust model |
| OD-07 | Workspace config scope/precedence and portable-mode requirement | Alias/settings data model |
| OD-08 | Default information hierarchy: how much background/system content is surfaced without expanding? | PRODUCT/DESIGN acceptance |
| OD-09 | Update/signing/release channel ownership | BUILD/distribution |
| OD-10 | Provisional performance budgets and measurement hardware baseline | PERFORMANCE release gates |

## Decision discipline

When accepting/rejecting a recommendation, add an approved decision with date rationale and consequences. Update affected architecture/roadmap/issues. Do not treat an experimental implementation as approval of the underlying product decision.
