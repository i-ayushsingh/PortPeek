# PortPeek Product Definition

Status: Phase 3 discovery update. Approved decisions are marked **approved**; proposals are not commitments. Evidence for current behavior is in `docs/ISSUES.md`.

The current tray can show cached discovery immediately while Windows TCP and UDP observations refresh in the background. Search can find matching bindings by protocol, address, process, PID, runtime, framework, project, alias or observed title. F5 refreshes the binding list; **Verify HTTP(S) and sample resources** checks the selected eligible endpoint and can surface verified API documentation. “Observed”, “HTTP(S) confirmed”, “verification expired” and request failures describe different things. A LAN QR code is a candidate only. A loopback-only binding never yields a LAN QR code. Process stops still go through explicit, fresh ownership review.

## Vision

PortPeek should be the fast, trustworthy Windows tray companion for localhost development: see what is running, understand what owns it, open or test it safely, and diagnose the environment without switching context or adopting a heavy developer platform.

The lasting product promise is **low-friction local service awareness and safe action**. Tools that do not strengthen that promise should be optional or separate, not allowed to crowd the primary experience.

## Target audience

- Primary: individual Windows developers running web apps, APIs, databases, containers and local AI tools.
- Secondary: developers testing mobile layouts, sharing previews with teammates/clients, or diagnosing local toolchain conflicts.
- Occasional: power users who want programmatic or third-party integration (for example Ephe), but no account/cloud service is required.

Assumptions to validate: users typically have 1–10 active project services, work across multiple monitors and DPI scales, frequently leave PortPeek in the tray, and value fast keyboard access over a persistent dashboard.

## Core workflows

1. **Discover:** Open the tray flyout or press `Win+Alt+P`; see active development services first, then background listeners and optional grouped detail.
2. **Understand:** Search/filter; inspect a service's port, owner, project, kind, binding and any inferred metadata with clear confidence; inspect process/resource details without jumping to Task Manager.
3. **Act:** Open in the chosen browser, copy URL/info, open project, or stop a specific service after a safe, explicit target review.
4. **Test:** Open a preview with genuine, controlled viewport settings, device controls and content-scoped capture when Mobile Canvas is mature.
5. **Share:** Explicitly choose a service and provider, understand public exposure, start/observe/stop a tunnel and verify its outcome.
6. **Diagnose:** Check toolchain resolution and PATH issues in a dedicated window without blocking the flyout; get actionable, verifiable results.

## Product principles

- **Safety is a feature.** Never trade accurate targeting or explicit consent for one-click convenience.
- **Show confidence, not just conclusions.** Distinguish observed facts, configuration and inferences. Unknown is acceptable; false certainty is not.
- **Tray-first, not tray-only.** The frequent path is compact and quick; complex tools get dedicated native windows.
- **Keyboard-fast, mouse-friendly.** Search and selection lead; every action is discoverable and operable without a pointer.
- **Calm by default.** Restrained hierarchy, restrained color, no telemetry, no noisy polling, no unnecessary notifications.
- **Local-first and lightweight.** Keep the baseline useful without browsers, Node or cloud accounts. Advanced modules disclose optional dependencies.
- **Reversible and honest feedback.** Show pending, success, partial and failed outcomes; avoid destructive defaults.

## Approved capabilities

The current release baseline contains all following functionality; this inventory is descriptive, not an assertion that every item is ready to ship. Status and defects are in `docs/ISSUES.md`. During migration, existing useful functionality must remain reachable and understandable.

| Area | Existing capability | Current status qualifier |
|---|---|---|
| Shell | Tray icon, flyout, global hotkey, single instance, startup preference | Core; tray positioning/focus and hotkey reliability need rework |
| Services | TCP listener list, dev/background categorization, process/framework/project metadata, search | Core; binding identity and classification confidence are incomplete |
| Port actions | Open, copy URL, docs shortcut, browser selection, project/editor/terminal, Markdown export | Core; targeting and launch feedback need hardening |
| Process controls | Stop one/all, orphan indicator, conflict notification | Existing but unsafe; **do not expand before PROC-001/PROC-002** |
| Phone sharing | LAN address selection, QR, port chooser, copy URL | Supported workflow; no reachability guarantee |
| Public sharing | Cloudflare/Localtunnel launch, URL copy, stop, CLI snippets | Existing; lifecycle/consent gaps, see tunnel issues |
| Mobile preview | Floating preview browser and toolbar, presets, rotate/scale/topmost/capture | Experimental; not genuine mobile emulation yet |
| Diagnostics | Toolchain/PATH Radar, reveal, environment editor, audit copy | Existing; resolution semantics need correction |
| Integrations | Ephe session discovery/open/new session | Existing optional provider; identity/trust limits |
| Configuration | Startup, hotkey, browser mode/custom browser, sound, aliases | Existing; persistence is HKCU/files; no portable mode yet |
| Background | 3-second lightweight tray sync; on-demand HTTP enrichment | Supported, but scheduler and UI-thread work need redesign |

| Approved product decision | Definition |
|---|---|
| Windows-first | Windows is the design target; exact supported releases are an open decision. |
| Native foundation | C++ and Win32 remain; no language/framework migration. |
| No mandatory WebView | Primary tray UI remains native; optional dependencies may be considered. |
| Tray-first | Frequent discovery/actions start in the tray flyout. |
| Dedicated utilities | Complex tools may use separate floating native windows. |
| Local-first | Core operation needs no account/network service; no telemetry. |
| Optional advanced dependencies | A module may require an extra runtime only with explicit scope/consent. |
| Genuine Canvas goal | Mobile Canvas must eventually provide real viewport emulation and integrated controls, not merely a resized browser. |
| Preserve useful functionality | Migrate intentionally; do not drop capabilities silently. |
| Safety before expansion | Correct targeting/lifecycle before adding tools. |
| Reachable/understandable | Every retained capability has a discoverable entry point and clear result. |

## Proposed capabilities (not approved for implementation)

- Port details/history, availability checks, conflict signals, pins/favorites, project groups.
- Managed server restart/workspaces, richer process monitoring and alerts.
- API/WebSocket/request testing, local DNS/proxy/TLS helpers, Docker/WSL/database-aware views, network diagnostics.
- Multiple previews, command palette, configurable shortcuts, CLI, plugin hooks.

Feasibility and architecture requirements are in the Phase 1 technical analysis and `docs/ROADMAP.md`. Each requires explicit product approval and a phase.

## Explicit non-goals

- Replacing a full network analyzer, packet sniffer, cloud monitoring platform, complete API client or device lab.
- Claiming real iOS Safari/Android hardware fidelity from a Chromium desktop viewport.
- Secretly collecting usage data, requiring login, or uploading source/project metadata.
- Running an always-on web dashboard or bundling Electron/WebView2 for the main interface.
- Killing processes from passive background heuristics without confirmation and fresh ownership checks.
- Showing every OS listener with equal prominence or acting as Task Manager replacement.
- Automated package behavior, privileges or public exposure without clear user understanding.

## Product boundaries

- **Core tray:** fast service list, safe contextual actions, lightweight preferences and status.
- **Optional dedicated utilities:** Canvas, Radar, advanced preferences and any later approved tool; can be resource-heavier and must be independently closeable.
- **External world:** local services and user-chosen providers/browsers. PortPeek must not assume their state remains valid between observation and action.
- **Data:** local machine, per-user settings and workspace files; no PortPeek cloud or cross-device sync in current scope.

## Open product decisions

1. Default tray density and whether background/system listeners expand by default.
2. Whether PortPeek may ever stop processes it did not start; confirmation and privilege policy.
3. Required Windows versions/CPU architecture and acceptable cold-open/idle budgets.
4. Exact meaning of Canvas fidelity (responsive approximation vs Chromium mobile emulation; real-device support may be out of scope).
5. Acceptable distribution model for Canvas: WebView2 runtime availability vs bundled/runtime-managed alternative.
6. Scope of sharing: supported providers, consent flow, network requirements and whether public exposure stays a core tray action.
7. Role of Ephe and plugin/CLI extensibility; trust model for third-party integrations.
8. Workspace scope: automatic discovery vs explicit project registration, and portable settings expectations.
9. Update/signing and release channel policy.

See `docs/DECISIONS.md` for architecture recommendations that still require owner input.
