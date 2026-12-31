# PortPeek Engineering Guide

This file is the operating contract for coding agents and contributors. Product and architecture rationale live in `docs/`. Current findings are tracked in `docs/ISSUES.md`; do not silently override them.

## Purpose

PortPeek is a Windows-first, lightweight, local-first development toolkit whose primary surface is a system-tray flyout. It discovers local services, explains them without overstating confidence, helps developers act safely, and provides optional dedicated tools such as Mobile Canvas and Toolchain Radar.

The overhaul prioritizes safety, correctness and responsiveness over adding surface area. Existing useful functionality must stay reachable and understandable while it is migrated.

## Stack and approved boundaries

- Native C++17 and Win32 are the foundation. Do not propose or perform a language/framework migration.
- The primary interface has no mandatory WebView. Complex utilities may open dedicated native windows. An optional module may use a bounded dependency only after approval.
- Tray-first, per-user, local-first operation; no mandatory account and no telemetry.
- Runtime work must not block the UI thread. Current blocking behavior is a defect to remove incrementally, not a pattern to copy.
- No executable-size target is approved yet. Do not optimize away safety or quality for a speculative KB limit.
- Approved decisions and open product questions are in `docs/DECISIONS.md`. Do not turn an open recommendation into an approved feature.

## Engineering standards

1. **Safety before capability.** A destructive or publicly exposing action requires target validation, an explicit policy and useful result reporting. A bool is not enough for an operation that can partially succeed.
2. **Do not use a port number as process/listener identity.** Preserve protocol, address family, local address, port and stable process identity where available. Revalidate immediately before acting.
3. **Separate observation, inference and configuration.** A framework guess, relative docs path, orphan heuristic or filename match must not be presented as verified fact.
4. **Keep domain logic independent of windows.** New targeting, classification, parsing, identity and operation-policy logic must compile and be testable without a tray window or an interactive session.
5. **RAII and explicit lifetimes.** Own handles, sockets, HWNDs, GDI/Direct2D resources, registry keys and threads with scoped wrappers. Shutdown is bounded and cancellation-aware. Never hold a lock while calling UI, shell or process APIs.
6. **No UI-thread network, filesystem, browser-attachment or process waits.** Begin with an immutable snapshot; run refresh/probe/tool work in cancellable workers; coalesce result delivery to the UI thread.
7. **No silent failure.** Return typed outcomes with a reason and retry/recovery where useful. Do not play success feedback before the outcome is known.
8. **Preserve user data and settings.** Never delete unrelated files or registry values. Migrate stored formats explicitly and safely.
9. **Keep the build reproducible and process-neutral.** Build and test scripts must not kill user applications. Do not add wildcard cleanup of unrelated artifacts.
10. **Consistent naming and dependency direction.** Follow `docs/ARCHITECTURE.md`. Platform details stay behind small Win32 adapters; UI does not own domain decisions. Do not create a class for every noun.
11. **No unapproved dependencies.** Record new runtime/tool dependencies, license, distribution and fallback behavior before adoption. Do not bundle browser runtimes or debugging transports as a side effect.
12. **Accessibility and DPI are acceptance criteria.** Every new control needs keyboard operation, a readable focus state, screen-reader semantics where exposed by the selected UI technology, and per-monitor DPI behavior.

## Architecture boundaries

- **Application shell** owns instance lifetime, tray icon, windows, routing and composition. It does not inspect processes, construct shell commands or decide whether termination is safe.
- **Domain/model layer** owns immutable identities and snapshot types plus pure policies: classification, target selection, placement math, safety plans.
- **Background services** own discovery, enrichment, workspace/alias resolution, integrations, tunnels, Canvas sessions and toolchain scans. They exchange snapshots/events and cancellation, never paint or read mutable UI state.
- **Platform adapters** wrap Win32 concerns: TCP tables, process inspect/terminate, sockets, registry, files, clipboard, browser/executable launching and notifications. Avoid raw OS calls throughout UI and policy code.
- **Presentation layer** owns view state, navigation, components, geometry and rendering. It dispatches commands carrying explicit target keys/generations. It never launches or kills directly.

See `docs/ARCHITECTURE.md` for dependencies, ownership, event flow and migration. Existing files are still coupled; proposed boundaries are the direction, not a claim about current code.

## Working-tree and source-change rules

- **Preserve unrelated uncommitted and untracked work.** Before editing, inspect `git status --short` and `git diff`; do not reset, clean, stash, checkout, commit, amend or reformat unrelated changes.
- Treat the existing dirty changes listed in `docs/ROADMAP.md` as user work. Do not include them accidentally in a cleanup or overwrite whole files that contain them.
- Modify only files required by the current approved phase. Phase 2 was conditionally accepted; Phase 3 endpoint discovery is authorized. Phases 4–6 are not authorized.
- `build.bat`, `run_tests.bat`, `build_installer.bat` and `installer.nsi` are process-neutral and write to isolated `out\` directories; they must never force-kill applications or overwrite root release artifacts. Still do not run installers against an installed PortPeek instance, start tunnels, terminate processes, write user settings or alter environment variables during investigation.
- Do not commit unless the user explicitly asks. Do not infer approval from a roadmap item.

## Testing requirements

- Every bug fix starts with a failing regression test that reproduces the real failure mode or a contract test against a controlled adapter. A happy-path smoke test is not sufficient for destructive actions.
- Keep tests deterministic and isolated: synthetic fixtures, owned helper processes, scoped temporary files/registry keys, fake clocks/sockets where appropriate. Never stop unrelated machine processes or modify real user network configuration.
- Test domain policies without windows. Test Windows adapters behind seams; test lifecycle and ownership with controlled child processes. UI tests must exercise the real window/input path to the extent feasible.
- A behavior change needs unit tests, integration tests where a boundary is crossed, and a manual matrix entry for interactions that automation cannot yet cover. Update `docs/TESTING.md` and `docs/ISSUES.md` when evidence changes.
- Report exactly what ran, what passed, and what remains unverified. Do not describe a skipped test or a mock as end-to-end verification.

## Performance requirements

- No blocking work on the UI thread; opening/navigation should present cached state promptly and schedule refresh.
- Initial, periodic, notification and F5 discovery must stay passive. HTTP enrichment is an explicit local, ownership-checked action. A displayed port, alias or framework guess is never authority to stop, probe an arbitrary target, or expose a service.
- Measure cold startup, warm flyout open, navigation, idle/active CPU, private working set, handles, GDI/Direct2D resources, probe counts and child-process overhead using `docs/PERFORMANCE.md`.
- Budgets are provisional until baselines exist. Do not invent measurements or claim resource targets from a single cumulative CPU or working-set sample.
- Bound queues, response reads, history, caches and retries. Coalesce UI updates; cancel superseded work; ensure shutdown cannot leak child processes or timers.

## Safety requirements

- Never offer or perform forced termination from a notification click. Stale action targets must fail closed and ask for refresh, not act on a reused PID.
- Approved Phase 2 process-stop policy: never terminate automatically, solely by PID/port/name/heuristic, or directly from a notification; never auto-escalate privileges, silently force-terminate, or expand selection to unrelated processes (including console groups or arbitrary parent/child trees). Uncertainty produces a safe refusal with a clear explanation. All stop paths go through the single `src/core/stop_executor` workflow with fresh identity/listener validation, an impact preview, graceful-first attempt, explicit separate force confirmation, per-target typed outcomes and listener-release verification.
- Process actions must validate a stable process identity and endpoint owner, de-duplicate affected PIDs, show material impact, prefer graceful shutdown where defined, and report partial denial/failure and whether the port was actually released.
- Public sharing requires explicit chosen target, provider, dependency/install behavior and exposure disclosure. Automatic package execution is not implicit consent.
- Canvas must not resize, capture or close an unrelated browser window. Use an owned session with known identity; screenshots must have defined content bounds and fail safely.
- External programs are trusted-code boundaries. Prefer trusted resolution and passive metadata; any CLI probing must be explicit, bounded and not assume `--version` is side-effect free.
- Treat manifests, workspace files, HTTP output and PATH contents as untrusted input. Validate bounds and formats. No telemetry, credential collection or silent clipboard replacement.

## Documentation requirements

- Update the affected document whenever a decision, contract, boundary, test expectation or verified measurement changes.
- `docs/DECISIONS.md`: approved vs proposed, alternatives and consequences. Do not record a recommendation as approved.
- `docs/ISSUES.md`: evidence, status, remediation, acceptance and tests. Mark fixed only after verification.
- `docs/ROADMAP.md`: phase scope and exit criteria. Do not pull future features into a phase without approval.
- `docs/TESTING.md` and `docs/PERFORMANCE.md`: actual coverage/measurements and gaps, never aspirational results presented as facts.
- Keep existing website/docs content intact unless the task explicitly concerns it. New engineering docs live alongside it.

## Definition of done

A change is done only when:

- The approved scope is implemented without unrelated behavior changes or overwritten user work.
- Domain rules are separated from rendering/OS effects and have automated tests for success, failure, stale/cancelled and boundary cases.
- UI work has keyboard/focus, light/dark, DPI and long-content checks, plus loading/empty/error/success states as applicable.
- Destructive/public/external actions have validated targets, explicit failure reporting and no misleading feedback.
- Resource ownership, cancellation and normal/abnormal shutdown were considered; no new UI-thread blocking or leaked handles/children was introduced.
- Relevant docs and issue/test records are updated with accurate evidence.
- Build/test verification is reported, including any unrun or unavailable checks. Build scripts were not used to kill unrelated processes.

## Instructions for future coding agents

1. Read `AGENTS.md`, `docs/DECISIONS.md`, `docs/ARCHITECTURE.md`, the relevant issue entries and the phase in `docs/ROADMAP.md`.
2. Inspect `git status --short` and existing local changes before touching a file. Never overwrite work you did not create.
3. Identify the smallest safe milestone. State assumptions; ask the product owner about unresolved decisions rather than guessing.
4. Add or strengthen regression coverage before changing critical behavior. Use controlled fixtures/adapters.
5. Implement behind the target boundary, preserve useful existing behavior, and verify both automated and manual acceptance criteria.
6. Do not proceed automatically into the next phase. Do not commit, publish, start tunnels or change machine settings without explicit authorization.
