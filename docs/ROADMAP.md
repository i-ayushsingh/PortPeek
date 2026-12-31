# PortPeek Overhaul Roadmap

Phases are approval gates, not an authorization to implement all phases sequentially. Complete only the requested phase. Preserve existing useful behavior and unrelated working-tree changes. Issue IDs refer to `docs/ISSUES.md`; product boundaries to `docs/PRODUCT.md`; decisions to `docs/DECISIONS.md`.

## Working-tree baseline (must remain intact)

Branch `main`, `HEAD c668d28` (`docs: add sanitized system tray screenshots to README`). Existing product version **0.2.1.0**. Before Phase 1, tracked modifications existed in `build.bat`, `run_tests.bat`, `src/{alias,config,lan,main,ports,probe,process,tray,tunnel}.{cpp,h}` where present, and `tests/test_runner.cpp` (18 files, 1,852 insertions/199 deletions). Untracked user files: `changes.md`, `fake_dev_servers.py`, `src/canvas.{cpp,h}`, `src/radar.{cpp,h}`. Existing ignored artifacts include `PortPeek.exe`, `PortPeek-latest.exe`, and three installers. Phase 1 adds only the documentation listed in the final report; do not reset/stash/commit/overwrite user work during migration.

Recommended practical next step before source work: the owner chooses how this dirty baseline is checkpointed (for example review and commit in a dedicated branch). Coding agents must not do that without instruction. Preserve files until then.

---

## Phase 0 — Existing audit

- **Objective:** Establish an evidence-based understanding of the current product, architecture, defects, resources and coverage without changing behavior.
- **Scope:** Inspect entire working tree including pending work; trace features; review process/network/UI safety; identify product truth and missing measurements.
- **Dependencies:** None.
- **Issues addressed:** Baseline discovery; not fixed. Informs all 30 IDs, especially PROC-001/002, TRAY-001, CANVAS, PORT, PERF, ARCH, BUILD, TEST and DOC-001.
- **Expected files touched:** No source. Existing docs and artifacts inspected; this roadmap preserves findings.
- **Tasks:** Read source/tests/build/docs; trace lifecycle/data/UI; run only safe inspection; reconcile contradictions; record evidence.
- **Acceptance criteria:** All important features/flows traced; uncertainty explicitly marked; previous 29 issues revalidated; new issues recorded; no source changed.
- **Automated tests/manual verification:** No new test code; prior 41/41 runner result and artifact metadata kept as evidence with limitations.
- **Risks:** Treating docs/smoke as proof; runtime experimentation harming user processes; overlooking untracked files.
- **Rollback:** Not applicable; read-only.
- **Completion requirements (met for Phase 1 entry):** Read-only audit report available; baseline recorded.

## Phase 1 — Architecture and engineering foundations

- **Objective:** Approve working documentation, boundaries and migration direction; make later safety changes possible without architectural drift.
- **Scope:** Documentation only: `AGENTS.md`, `docs/{PRODUCT,ARCHITECTURE,ISSUES,DECISIONS,ROADMAP,DESIGN,TESTING,PERFORMANCE}.md`; no production/test/build/behavior change.
- **Dependencies:** Phase 0.
- **Issues addressed:** Planning/revalidation for all IDs; adds DOC-001 evidence and acceptance expectations; does not mark fixed.
- **Expected files touched:** Exactly the nine above.
- **Implementation tasks:** Inspect existing docs; preserve unrelated dirty changes; draft vision/decisions/issues/architecture/design/test/performance/roadmap; flag unanswered owner choices; return final baseline report.
- **Acceptance criteria:** Documents exist and are internally linked/consistent; approved vs recommended vs open distinctions clear; all ID fields complete; no production/source modifications; git diff limited to added docs.
- **Automated tests/manual verification:** No build/tests rerun; documentation cross-check against source lines and git status.
- **Risks:** Recommendations mistaken for approvals; proposed design treated as implemented spec; over-abstraction before evidence.
- **Rollback:** Delete only the nine newly added docs after review if rejected; never touch unrelated files.
- **Completion requirements:** Final report produced; product owner reviews open decisions and approves Phase 2 scope before code changes.

## Phase 2 — Critical safety and reliability

- **Objective:** Eliminate the two P0 process/notification hazards and the immediate build hazards; establish trustworthy action semantics and regression seams before any UI expansion.
- **Scope:** Process identity/action policy and remediation, notification redesign, safe telemetry-free operation results, build/test script safety and configuration parity. No broad redesign, no new user features, no tunnel/Canvas rewrite beyond safety changes required by build/cleanup ownership if separately approved.
- **Dependencies:** Phase 1 documented decisions; owner confirms how dirty baseline is checkpointed; source/test/build approval. Before behavior changes: characterization seam and controlled test fixture approach; product confirmation for graceful/forced/privilege policy (OD-02).
- **Issues addressed:** PROC-001, PROC-002, TEST-001 first slice, BUILD-001, BUILD-002; foundational portions supporting PORT-001/PERF-001 but does not claim closing those broader issues.
- **Expected source files:** Initially new domain/action files under `src/core/` and adapters under `src/platform/`; `src/process.{h,cpp}`, `src/tray.{h,cpp}` integration, `src/ports.{h,cpp}` where identity is sourced; `tests/` split into console/unit/integration targets; `build.bat`, `run_tests.bat`, `CMakeLists.txt`, `build_installer.bat`, `installer.nsi`, `.github/workflows/ci.yml`; docs updates. Exact names agreed in milestone design; do not move unrelated modules yet.

### Phase 2 milestones and implementation tasks

1. **P2.0 — Safety baseline and test harness (no behavior claims).** Add pure identity/model types, a `ProcessInspector`/action seam with Win32 and fake implementations, unit test executable without UI; characterize current own-process metadata and existing safe error paths. Make build/test script changes in an isolated way first so tests cannot kill user apps. Resolve no unrelated findings.
2. **P2.1 — Stop policy and identity.** Implement pure stop command/plan/policy: stable process identity `(PID, creation time)`, endpoint owner association, multi-row de-duplication, graceful-first policy and explicit forced confirmation class, stale generation, per-target result and release check. Unit-test all decisions, including simulated reused PID without killing a real process.
3. **P2.2 — Process action executor and UI integration.** Win32 executor uses fresh OS observation, owned/non-owned target distinction per approved policy, bounded waits and cancellation; integrates a confirmation/impact/result surface using legacy UI only if necessary. Single/bulk actions use the same plan; remove duplicate stop-all; feedback/sound only on actual outputs. No direct PID action from a row callback.
4. **P2.3 — Notification targeting.** Remove direct termination from `NIN_BALLOONUSERCLICK`; make conflict indication explicitly heuristic or navigate to fresh details. If a safe action exists, tie it to a verified object and require explicit fresh confirmation; dedupe/suppress obsolete events. Test policy/callback lifetime.
5. **P2.4 — Build and packaging safety.** Remove `taskkill` from build scripts; installer/uninstaller request cooperative exit/normal shutdown and explain refusal; avoid deleting user files or broadly stopping by image name. Make one authoritative native build definition/flag/source list (prefer batch or CMake, not drifting dual definitions), CI verify it. Add version/provenance artifact workflow direction; signing remains owner policy.
6. **P2.5 — Regression and stage exit.** Controlled parent/child/port helpers; failure/denied/partial/timeout/cancel tests; stale fixture tests; running-build non-kill test; CMake/batch clean-build check; manual disposable server matrix. Update ISSUES statuses only with evidence.

- **Acceptance criteria:** PROC-001/PROC-002 exit criteria met; no notification-only kill; no action on stale/reused unverified PID; shared-process/multi-port impact shown; partial/failed/denied and port release reported accurately; action feedback gated by outcome; build/installer no longer force-kill arbitrary running apps; supported build configurations agree; all previous nonregression suites still pass.
- **Automated tests:** Pure policy matrix for zero/one/shared/bulk/stale/cancelled; controlled helper process tree with graceful/forced/denied/exited/port-still-bound; fake reused-PID/model test; callback lifetime; build safety test; clean supported config build + test runner in CI. No public tunnels or unrelated processes.
- **Manual tests:** Use only disposable owned servers/processes to verify stop/confirmation, child tree, shared owner, denied case, cancel, notification click opens details, sound/error behavior; build while a benign app instance is open (if intended) sees no kill; install/uninstall cleanly handles open PortPeek; inspect Windows behavior with test accounts.
- **Risks:** Cutting over policy while old UI still carries row-only ints; privilege boundary surprises; changing confirmation too slowly leaving risk; child-process tests matching real executable names; installer closing unrelated process name matches.
- **Rollback:** Feature-gate or disable destructive actions/notifications first; restore previous safe read-only UI behavior rather than unsafe execution. Document changes per milestone; no automatic history reset. Build changes independent from UI confirmations where possible.
- **Completion requirements:** P0 tests and manual sign-off; no unresolved P0; P1 BUILD/TEST subset verified; issue entries updated with exact evidence; owner approves next phase. Do not proceed automatically to engine redesign.

### Phase 2 implementation status (recorded 2026-12-31, uncommitted working tree)

- **Done in source (automated verified):** P2.0–P2.5 safety slice implemented and compiled/tested: `src/core/{process_model.h,stop_policy.h,stop_policy.cpp,stop_executor.h,stop_executor.cpp,notification_policy.h,notification_policy.cpp}`, `src/core/process_platform.h`, `src/platform/win32_process.{h,cpp}`, `tests/fake_process_platform.h`, `tests/phase2_tests.{h,cpp}`; unified tray stop/notification workflow in `src/tray.{h,cpp}`; removal of unsafe tree/PID/elevated kill helpers; ports snapshot identity/listener capture; process-neutral isolated `build.bat`/`run_tests.bat`/`build_installer.bat`; reconciled `CMakeLists.txt` + `portpeek_tests`; cooperative-close/preserve-settings `installer.nsi`; CI provenance/isolation updates; `tests/test_runner.cpp` registry isolation, #33 replacement, #34 fix. `run_tests.bat` and CMake `portpeek_tests` both exit 0 with 41 legacy + 188 Phase 2 checks, 0 failures; clean CMake build and batch build succeed into `out\`; root artifacts preserved. Release artifact: `out\phase2\PortPeek-phase2.exe` (775,680 bytes, SHA-256 `41C65DC44B449B49E41B5361356D260A059D1868E9CF577B03FD1706FB3DA30D`).
- **Not yet verified / pending owner sign-off:** manual disposable-server/UI matrix (confirmation/progress/result views, keyboard/focus/DPI/screen-reader, shared-owner, denied/protected live targets, notification balloon click/expiry), NSIS installer compile/install/upgrade/uninstall with running instance (NSIS unavailable on this machine; `build_installer.bat` fails with clear missing-NSIS error), CI workflow run/provenance upload, and signing/version policy (OD-09). Phase 2 was conditionally accepted and these items carry into Phase 3.

## Phase 3 — Port discovery engine

- **Objective:** Make service observations trustworthy, nonblocking and useful for every later feature.
- **Scope:** Authorized TCP and UDP observation for IPv4/IPv6; separate raw binding and process identity from classification/enrichment; immutable generations, background coordinator/cancellation, truthful service kind/protocol/confidence and explicit coverage gaps. No container-specific adapter.
- **Dependencies:** Phase 2 models; ARCH/test seams.
- **Issues addressed:** PORT-001, PORT-002, PERF-001 core, parts of NET-003/ALIAS-001/UX-001. Not close UI/perf until measured.
- **Expected files:** New `src/core` models/classification, `src/services/discovery`, Win32 TCP/process adapter; adapters/replacements in `src/ports.{h,cpp}`; `src/process.{h,cpp}` inspection only; scheduler/snapshot delivery; tests/fixtures and docs.
- **Implemented:** Discovery source, immutable endpoint/service snapshots, deterministic classification, workspace aliases, exact-target row projection, coalesced refresh and explicit worker-side HTTP/docs/resource verification. Phase 2's stop executor remains authoritative; the tray consumes posted snapshots. See `docs/TESTING.md` and `docs/PERFORMANCE.md` for evidence and limitations.
- **Acceptance criteria:** Same number/addresses/IPv4/IPv6 preservation; zero blocking discovery on UI; deterministic immutable generations; selected key survives refresh/vanish; unknown/inaccessible represented; no HTTP request during tray sync; classification says what is observed vs inferred.
- **Automated tests:** Normalization/multi-bind/IPv6/owner/policy fixtures; owned listener/process adapter integration; slow/fake worker cancellation/coalescing; stale/generation selection tests.
- **Manual tests:** Windows with multiple real controlled listeners, loopback vs LAN-visible, protected processes permission denied, Docker/WSL observed only if present; compare `netstat`/resource knowledge without assuming container internals.
- **Risks:** Address normalization mistakes (IPv6 scope), Windows version table differences, excessive churn; porting UI assumptions.
- **Rollback:** Retain legacy projection behind adapter; disable detailed enrichment if worker regresses; revert only approved phase files with owner guidance.
- **Completion:** No P0 regressions; profiles for engine; PORT-001/002 acceptance; owner approves UI foundation.
- **Release gate:** Phase 3 has an isolated local artifact. Manual UI, trusted/untrusted TLS, LAN device and long-running shell profiles remain open. Do not start Phases 4–6 without approval.

## Phase 4 — Native UI foundation

- **Objective:** Establish a premium, accessible native presentation layer independent of business logic and suitable for responsive DPI/theme design.
- **Scope:** Decide/recommend Direct2D/DirectWrite approach, renderer/layout/text/hit-test/focus/UIA scene architecture, component primitives, test harness. Not full flyout redesign yet; no new features.
- **Dependencies:** Phase 1 decisions and product owner acceptance of native rendering/dependency (no new mandatory runtime for core); Phase 3 view models ideally available; UI-001/UI-002 direction.
- **Issues addressed:** UI-001, UI-002, ARCH-001 presentation slice; supports TRAY/UX.
- **Expected files:** New `src/ui/{renderer,layout,surface,components,accessibility}` and `src/shell/placement`/window host; minimal `main/tray` composition; tests for scene/geometry/accessibility; design tokens doc updates.
- **Tasks:** Prototype one surface/row/button/search/action bar with real Direct2D/DirectWrite, text fallback, keyboard/UIA, focus/disabled/hover/pressed, DIPs/DPI, palette/high contrast; headless/WARP/snapshot test path; screen-reader spike; resource RAII. Compare measured binary/memory against baseline. Keep legacy running until parity slice.
- **Acceptance criteria:** Prototype usable keyboard/screen reader at 100–200% DPI; text layout no essential clipping; software/hardware render parity; resource cleanup; domain/services compile and test without UI; agreed fonts/monospace fallback verified on target Windows.
- **Automated tests:** Layout/geometry/state model, text truncation/wrap, hit-testing, keyboard focus transitions, accessibility tree/action callbacks, screenshot/contrast checks where stable.
- **Manual tests:** Narrator/NVDA, keyboard only, DPI transitions and multi-monitor, light/dark/high contrast, weak GPU/software path, long content/localized-like strings.
- **Risks:** Accessibility underinvestment, DirectWrite/font variability, COM lifetime bugs, overbuilding component framework before views; bundle/runtime scope creep.
- **Rollback:** Prototype opt-in beside legacy; no old API removal; feature flag/route toggle. Preserve resources/cleanup test.
- **Completion:** Design review signs visual/interaction/accessibility foundation; resource budgets baseline; proceed only with approved UI.

## Phase 5 — Tray flyout redesign

- **Objective:** Deliver the primary tray experience: search-first service list, clear hierarchy, pinned/active/tunnels/background, contextual action bar and truthful states.
- **Scope:** Replace legacy main flyout rendering/navigation with new shell; one anchor/placement policy; dismissal/focus semantics; settings/quick tool entry points; preserve every existing reachable capability through actions/panels or explicit migration status.
- **Dependencies:** Phases 2–4; product owner approves hierarchy/design and open decisions relevant to flyout.
- **Issues addressed:** TRAY-001, TRAY-002, UI-001/002, UX-001/002, portions ARCH/PERF-001, docs accuracy.
- **Expected files:** `src/shell/tray_window/placement/focus`, new view models/navigation/components, legacy `tray.cpp` split/deprecated; `ports` projection replaced; tests/manual matrix and design doc.
- **Tasks:** Build anchor resolver using valid icon rect/fallback, unify resize routes; migrate main rows/search/pin/group, loading/empty/error/stale; keyboard focus/tray event state machine; quick preferences/widget entry points; first-run/upgrade behavior; remove dead duplicated branches after parity.
- **Acceptance criteria:** TRAY-001 examples fixed in actual shell; focus/dismiss deterministic; keyboard-only full main workflow; long content/DPI/multi-monitor works; no blocking paint/open; existing features reachable; no unsafe direct action from new rows.
- **Automated tests:** Placement/event state/view-model/keyboard tests plus UI automation where possible; real shell smoke opt-in; long/slow data stale/selection.
- **Manual tests:** Windows 10/11 approved builds, visible/overflow/multiple taskbars/monitors/mixed DPI, keyboard/screenreader, light/dark/high contrast, Explorer restart, performance story.
- **Risks:** Shell event/order/OS differences; regressions in old capabilities; focus traps; visual parity not sufficient for accessibility; user settings.
- **Rollback:** Keep old flyout selectable during migration/build transition, fallback if new shell init fails; no permanent duplicate business logic; after cutover revert to tagged release on failure.
- **Completion:** Matrix sign-off, no P0/P1 shell defects known, budgets measured/approved or explicitly open; owner review before tools expansion.

## Phase 6 — Port actions, search and navigation

- **Objective:** Make every service action explicit, discoverable and contextual across keyboard/mouse, including search/filter and action results.
- **Scope:** Action bar, details/action panels, browser/port picker, project/editor/terminal/Markdown/clipboard, aliases/preferences contextual panels, command target algebra, search ranking/history if approved. No arbitrary future utilities.
- **Dependencies:** Phase 5 shell; Phase 2 safe action executor; Phase 3 models; browser integration contract.
- **Issues addressed:** UX-001/002, UI-001, NET-003 UX slice, ALIAS-001 maybe split, SET-001 quick prefs, parts SEC-001.
- **Expected files:** UI panels/navigation/components, `services/browser`, clipboard/editor adapters, settings/alias services, selected target policy; docs/tests.
- **Tasks:** Project current selection to explicit command target; choose picker for ambiguous port; safe open/copy/edit feedback; full search/keyboard/back handling; details with provenance; destructive actions link to Phase 2 plan; migrate launch helpers to typed adapters; remove original action switch.
- **Acceptance criteria:** Zero/one/two/20 targets behave predictably; no implicit wrong port; every action has visible target/result; failures recoverable; no clipboard success without actual transfer; search easy keyboard/IME and result count; UI state restored across refresh/back.
- **Automated tests:** Command target/result UI model, picker/selection tests, clipboard/launch fakes, keyboard/filter/search, no stale action after progress; manual real browser choices/VS Code/terminal failures.
- **Manual tests:** Default/always-ask/custom browsers, clipboard busy, missing editor, long project/URL, selected/pinned/vanish, search/cancel/dismiss.
- **Risks:** Excessive panel depth, action duplication, launching untrusted args, changing Windows focus/Z-order.
- **Rollback:** Route action feature flags to legacy adapters only while safe; failures must not bypass Phase 2 validation.
- **Completion:** Action matrix and accessibility review; remaining alias/config contracts accepted or explicitly deferred with user-visible limits.

## Phase 7 — Mobile Canvas

- **Objective:** Deliver a genuinely integrated mobile viewport preview with accurate defined emulation, native device controls and isolated lifecycle, or explicitly defer this utility if owner rejects host policy. Do not ship old external-window approach as “emulation.”
- **Scope:** AD-07 approved goal; host selection (recommended WebView2+CDP optional module) subject to OD-03/04; one owned preview session, integrated toolbar/frame, preset/rotation/scale/DPR/touch/UA, reload, topmost, content capture, runtime/error/cleanup.
- **Dependencies:** Phases 1–4; product owner accepts host dependency/fidelity claims; utility window lifecycle; process resource boundaries.
- **Issues addressed:** CANVAS-001/002/003, SEC-001 Canvas slice, PERF Canvas measurement.
- **Expected files:** Replace `src/canvas.{h,cpp}` with `src/canvas/session/host/protocol/frame`, UI panel; optional module packaging/config; tests local fixture page/CDP fake; docs product claims.
- **Tasks:** Write capability contract for viewport metrics vs desktop; prototype selected host/CDP, measure actual CSS metrics/DPR/media/touch/capture; implement isolated profile lifecycle, owned session, consecutive controls, crash/close/reload, fit-to-work-area, safe capture; runtime missing/error; manual fidelity guide qualified.
- **Acceptance criteria:** Real CSS viewport equals declared emulated size independent of outer scale; DPR/touch/UA verified on fixture; controls integrated and keyboard/accessible; external close never leaves orphan toolbar; no unrelated HWND/capture; close/exit cleans owned processes; memory/startup measured; no real-device overclaim.
- **Automated tests:** Fake host protocol state machine, bounds/scale/rotation; actual local page via supported runtime asserting metrics/media/touch/capture; lifecycle owned process cleanup; screenshot dimensions/privacy.
- **Manual tests:** Browser/runtime absent/present/version, profile isolation, drag/move/minimize/close/crash, multiple displays/DPI, touch emulation and responsive fixture; memory/child tree.
- **Risks:** Runtime dependency/version variability, CDP surface changes, WebView lifecycle traps, user misinterpreting Chromium as real iPhone, significant memory; avoid pushing into core tray.
- **Rollback:** Optional utility remains feature-disabled if runtime missing; old implementation not fallback for misleading emulation—disable Canvas with clear message if new host unavailable. Remove legacy only after verified cutover with owner.
- **Completion:** Owner approves host dependency/claim; CANVAS acceptance; performance report includes host processes; no P1 Canvas defects.

## Phase 8 — Sharing and tunnels

- **Objective:** Make LAN/public sharing explicit, observable and reliably cleaned up; align claims and UX with actual network capabilities.
- **Scope:** LAN eligibility/diagnostics/QR improvements; tunnel state machine/provider consent/ownership; runtime URL readiness and stop; taskbar visibility; CLI snippets only as honest helper. No new providers unless approved.
- **Dependencies:** Phase 3 endpoint/address model; Phase 5 UI; approved OD-05; platform child ownership from Phase 2.
- **Issues addressed:** TUNNEL-001/002, NET-003, SEC tunnel slice, PERF resource/child slice, portions DOC-001.
- **Expected files:** `src/tunnel.*` replaced by session/provider/child adapters; `src/lan.*` expanded/model; QR remains bounded; UI share panel/status; docs/tests.
- **Tasks:** Explicit target/provider disclosure; dependency detection without silent `npx --yes`; owned child job/tree + continuous bounded drain; states/URL verification/stop expiry; UI events/errors/partial; session indicator; LAN bind/route candidate diagnostics, truthful verification status; clipboard checked.
- **Acceptance criteria:** No default-first target or implicit package installation; active exposure obvious and stop works; provider exit/crash/restart/timeout reflected accurately; no orphan owned tree; loopback-only not claimed reachable; QR content valid.
- **Automated tests:** Fake CLI/provider supervisor matrix, byte bursts/cancel/hang/exit/restart; address/bind candidate matrix; command/clipboard/consent; no default public network.
- **Manual tests:** Approved providers opt-in only; phone on controlled LAN; firewall/VPN/WSL cases; stop/start/exit and task manager owned-tree verification; exposure UI.
- **Risks:** External API/protocol drift, free service limitations, network/firewall policy, child wrapper ancestry, security of public origin; do not promise availability.
- **Rollback:** Disable command-start/public provider behind feature flag to safe CLI guidance; preserve LAN QR when tunnel module disabled; clean up only owned session.
- **Completion:** Owner approves provider/consent policy; no known orphans/misleading active state; security review signed; docs updated.

## Phase 9 — Existing developer tools

- **Objective:** Correct and integrate existing secondary tools instead of letting them crowd or destabilize the tray.
- **Scope:** Toolchain Radar dedicated window/async scanning/PATH truth; aliases/workspaces/config as approved; Ephe reliability; process/project detail as existing features; quick vs advanced preferences split. Proposed new utilities wait.
- **Dependencies:** Phases 3–5; Phase 6 config/alias contract; owner OD-06/07; optional window framework.
- **Issues addressed:** RADAR-001, ALIAS-001, EPHE-001, SET-001, SEC-001 input/external-exec slices, PERF-002 opportunities, DOC-001 remaining.
- **Expected files:** `src/radar.*` split model/scanner/probe; `src/alias.*`, `src/config.*` into typed services; `src/app_discovery.*`; dedicated utility window controllers; quick/advanced preference panels; tests/fixtures/docs.
- **Tasks:** Deterministic PATH model fixtures; passive-first metadata and explicit version probe; known missing/unknown/ambiguous; reveal/audit/action feedback; strict config/workspace precedence/reload and errors; Ephe schema trust/async/launch results; retire direct registry in UI.
- **Acceptance criteria:** Radar window never blocks tray and no false collision/stub certainty; aliases affect correct workspace only; Ephe untrusted/stale not verified; settings show effective state/errors; all retained existing tools discoverable with clear limits.
- **Automated tests:** Fake PATH/discovery files/registry/browser capabilities, malformed manifests/configs, precedence/cancel/persistence migration; integration on controlled machine only where safe.
- **Manual tests:** Real PATH duplicates/shim, move binary, hotkey conflict, startup repair, Ephe actual version/absent, workspace two projects, environment editor read-only/cancel.
- **Risks:** Shell scope differs from app PATH; running version tools slow/side-effect; registry/settings migration; tools ballooning into framework.
- **Rollback:** Dedicated tools open only on demand; disable legacy scan entrypoint if issue; keep legacy config keys readable during migration; do not destructively reset settings.
- **Completion:** Owner confirms which existing tools remain core/optional; all retained capabilities reachable; issues acceptance met.

## Phase 10 — Approved new utilities

- **Objective:** Add only explicitly approved capabilities that fit the product/architecture after core is reliable.
- **Scope:** Candidate list in PRODUCT/technical analysis is **not** approved. Examples: details/history, monitoring/pins, projects/workspaces, conflict/availability checking, command palette/shortcuts, API/database/Docker/WSL diagnostics, CLI. Product owner must select and define each separately.
- **Dependencies:** Phases 2–9 as relevant; explicit issue/decision record and product acceptance criteria per feature.
- **Issues addressed:** None automatically; new IDs assigned before work. Extensibility recommendations only.
- **Expected files:** Only per approved feature (core models/services first, optional dedicated window, adapters/tests/docs); no speculative scaffolding.
- **Tasks:** Discovery/owner approval -> contract/security/resource analysis -> testable domain/service -> UI integration -> verified release notes. Keep plugin framework out until concrete providers justify it.
- **Acceptance criteria:** Each feature solves validated workflow; no destructive/public risk regression; resource budgets accepted; no crowding primary flyout; tests/accessibility/docs complete.
- **Automated/manual tests:** Feature-specific contract/integration/manual matrix; approval and security review for external dependencies/IPC.
- **Risks:** Scope explosion, becoming an API client/network suite, plugin security/maintenance, dependency weight; saying no is valid.
- **Rollback:** Feature flags/optional windows; preserve core independent; remove unapproved surface rather than silently degrade.
- **Completion:** Explicit owner sign-off per capability; not automatically started after Phase 9.

## Phase 11 — Preferences and personalization

- **Objective:** Give users predictable control over appearance, behavior, shortcuts, workspace/project preferences and data without clutter.
- **Scope:** Full settings UI, validation/effective status, keyboard shortcut configuration if approved, theme/high contrast/reduced motion, pinned/workspace preferences, portable/reset/import/export policy (OD-07).
- **Dependencies:** Typed settings from Phase 9; approved UI/command framework; product choices on portable/reset/shortcuts.
- **Issues addressed:** SET-001 remaining personalization, UI/accessibility theme polish, DOC-001 settings docs.
- **Expected files:** Settings service/schema/migrations, advanced prefs window/panel, shortcut registry, UI theme provider/components; tests/migration fixtures/docs.
- **Tasks:** Schema validation/defaults/atomic writes; desired/effective OS states; shortcut conflict/record/change; per-monitor/theme/high contrast; reset/portable scope; settings search/accessibility; safe migration from current HKCU values.
- **Acceptance criteria:** Every displayed setting works or explains why unavailable; restart/upgrade preserves; reset reversible/clear; no unapproved telemetry/accounts; keyboard access; settings failure visible.
- **Automated tests:** Schema/migration/corrupt values/atomic fail, shortcut conflict policy, theme token/high-contrast model; manual Windows settings/hotkeys/portable.
- **Risks:** Compatibility with existing registry/files; users losing config; scope creep per feature settings; portable paths.
- **Rollback:** Keep old values readable; migration backup/version; feature flags for new settings; restore previous schema only with safe backup.
- **Completion:** Owner approves data/personalization policy; migration and reset verified; docs complete.

## Phase 12 — Performance and verification

- **Objective:** Establish reproducible evidence of responsiveness, reliability, accessibility and low overhead; remove performance regressions before distribution.
- **Scope:** Instrumented benchmark suite, baseline on agreed Windows/hardware, UI/resource/leak soak, accessibility audit, expanded automation/manual matrix, final issue verification. Optimization only where measured.
- **Dependencies:** Stable Phases 2–11; approved provisional budgets/hardware (OD-10); all high-risk features present.
- **Issues addressed:** PERF-001/002 verification, TEST-001 full, remaining UI/Canvas/tunnel/lifecycle resource issues and DOC-001 evidence.
- **Expected files:** Diagnostic/test harnesses, performance scripts/data outside tracked app defaults, CI integration where deterministic; code optimizations selected by profiles; docs/PERFORMANCE/TESTING/ISSUES.
- **Tasks:** Measure cold/warm/navigation/idle/active/threads/handles/GDI/Direct2D/network count/long soak/owned Canvas/tunnel; fix bottlenecks; accessibility and multi-monitor/DPI sign-off; run regression matrix; verify every claimed outcome.
- **Acceptance criteria:** Approved budgets met or explicitly waived with rationale; no leaks in repeated cycles; no UI-thread blocking; critical issue acceptance verified; docs match artifacts/source.
- **Automated tests:** Repeatable benchmark/counters, no-probe idle check, cancellation/soak, UI automation stable subset; opt-in heavy/integration profiles.
- **Manual tests:** Representative Windows matrix, accessibility tools, multi-monitor/DPI, long run, battery/power if relevant, Canvas host providers controlled.
- **Risks:** Noisy measurements, optimizing wrong metric, benchmarks require network/large runtimes, hardware variance; set controlled baseline rather than false precision.
- **Rollback:** Optimize per measured change behind flags/tests; revert if reliability/latency worsens; never lower safety to meet arbitrary budget.
- **Completion:** Performance/quality report approved; no unexplained P0/P1 known; pending issues explicitly deferred with owner.

## Phase 13 — Distribution and release

- **Objective:** Ship a trustworthy, reproducible release with clear supported platforms, versioning, signing/update policy and clean installation/removal.
- **Scope:** Authoritative CI/release pipeline, artifact provenance/reproducibility, versioning/checksum/signing per owner, supported architecture/platform policy (OD-01/09), install/upgrade/portable/uninstall behavior, release docs/SmartScreen, optional module packaging/consent. No new feature work.
- **Dependencies:** Phase 12 sign-off; owner approves signing/update/release channels and supported OS/arch.
- **Issues addressed:** BUILD-001/002 final closure, DOC-001, packaging/version/test evidence; residual P2/P3 disposition.
- **Expected files:** `CMakeLists` or canonical build scripts, `installer.nsi`, CI workflow, manifests/resource version, signing/release scripts/checks, README/docs that describe shipped truth; tests for lifecycle.
- **Tasks:** Build record from clean checkout; run automated suite; produce artifact checksums/version/commit mapping; code sign/verify if approved; installer upgrade/uninstall/portable and startup path; release notes and known limitations; rollback channel; review unsupported versions/dependencies; ensure no mandatory WebView for core.
- **Acceptance criteria:** Artifacts match reviewed source/version, reproducible/checked; supported builds pass; install/uninstall leaves only intentional user data; no unexpected force-stop/orphan child; signatures/status policy met; release docs accurate and claims-backed; no unapproved dependency/telemetry.
- **Automated tests:** Clean CI build/test/installer matrix, signing verification if enabled, artifact smoke/single-instance/version checks, optional-module absent/present smoke.
- **Manual tests:** Install/upgrade/downgrade/uninstall/portable, SmartScreen/reputation/signature, startup Run key, x64/ARM policy, Windows support matrix, open app/installer, actual release checklist.
- **Risks:** Signing cost/certs, SmartScreen reputation, runtime distribution, OS variation, rollback leaves mixed files/settings, claims drift. Do not publish automatically without owner authorization.
- **Rollback:** Maintain previous signed artifact/checksum/version; installer backup compatibility and no destructive reset; unpublish/pause channel if needed; preserve user settings on rollback where schema compatible.
- **Completion:** Owner release approval; all acceptance evidence attached (no invented measurements); known issues documented; release artifacts only committed/published when explicitly instructed.
