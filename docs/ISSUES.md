# PortPeek Issue Register

Status: Phase 2 implementation evidence recorded (against `main`, `c668d28`, dirty/untracked files preserved; see per-issue **Phase 2 status** notes). Phase 1 revalidation evidence below is retained as historical baseline. No issue is marked “Verified resolved”; statuses separate automated evidence from pending manual/installer/UI verification. Severity is impact if encountered, not effort. **Confirmed defect** follows from source or artifact evidence; **suspected risk** is a supported failure scenario not reproduced in this audit; **unverified** means behavior depends on runtime/OS/provider and was not exercised. Acceptance criteria are exit contracts, not implementation decisions.

## Summary

| Severity | Count | IDs |
|---|---:|---|
| P0 — release-blocking safety/data loss | 2 | PROC-001, PROC-002 |
| P1 — major failure/reliability | 17 | TRAY-001, UI-001, UX-001, CANVAS-001, CANVAS-002, CANVAS-003, PORT-001, NET-001, NET-003, TUNNEL-001, TUNNEL-002, PERF-001, ARCH-001, SEC-001, BUILD-001, BUILD-002, TEST-001 |
| P2 — meaningful usability/performance/maintainability | 11 | TRAY-002, UI-002, UX-002, PORT-002, NET-002, RADAR-001, ALIAS-001, EPHE-001, SET-001, PERF-002, DOC-001 |
| Total | **30** | 29 revalidated from the prior audit + DOC-001 documentation accuracy found while reconciling existing docs/source |

No P3 items are registered here; minor polish belongs in design review unless it affects a criterion below.

---

## Safety and process controls

### PROC-001 — Unsafe process targeting and forced tree termination
- **Severity / status:** P0; **Implemented (automated verified; manual disposable-server/UI matrix pending)** — Phase 2. Core hazard removed; see Phase 2 status.
- **Phase 2 status:** Implemented (verification pending manual matrix). Evidence: `src/core/process_model.h`, `stop_policy.{h,cpp}`, `stop_executor.{h,cpp}`, `src/platform/win32_process.{h,cpp}`, `src/tray.{h,cpp}` unified `StopPreview`/`StopForceConfirm`/`StopProgress`/`StopResult` workflow; legacy `TerminateProcessTreeByPid`/`TerminateProcessByPid`/elevated `taskkill` removed from `src/process.{h,cpp}`, `src/tray.cpp` and `src/tunnel.cpp`; identity = `(pid, creationTime)` + listener endpoints; fresh validation before action with retained verified handle; graceful-first (`WM_CLOSE` on owned top-level windows) and separate explicit force confirmation; typed per-target outcomes and listener-release verification; worker-thread execution with bounded cancellation-aware waits and `Shutdown` join; success sound only when `AllSucceeded()`. Automated: `tests/phase2_tests.cpp` checks 1–6 (188 checks, 0 failures) including deterministic fake matrix (shared PID, stale/reused identity, ownership change, protected/self/missing identity, denied, graceful unsupported, timed-out, cancelled, partial, port still bound, force explicit) and live owned-helper integration (graceful close, graceful unsupported, identity mismatch no-op, explicit forced stop + listener release). Manual pending: UI confirmation/results at DPI/keyboard/screen-reader, shared-owner and multi-port disposable servers, denied/protected live Windows cases.
- **Category:** Process safety / destructive actions.
- **Evidence:** `tray.cpp:2028–2052` passes a row PID or every dev-classified PID to `TerminateProcessByPid`; `process.cpp:367–439` snapshots descendants, force-terminates bottom-up and can fall back to elevated `taskkill /F /T`. No current listener ownership, process creation-time or user-impact revalidation. Alias reflection can mark database/LLM ports as dev (`ports.cpp:215–223`). Both “stop one” and “stop all” exist.
- **Source:** `src/tray.cpp:2028–2052`, `src/process.cpp:367–439`, `src/ports.cpp:99–150,215–223`.
- **User impact:** Can kill unrelated work, shared services, detached databases or a newly reused PID; loses data/state; gives no per-target failure reason.
- **Remediation:** Introduce stable identity, a pure stop plan, fresh validation, impact preview/confirmation, de-duplication, graceful-first explicit forced option and per-target results/release checks. See `docs/ROADMAP.md` Phase 2.
- **Dependencies:** PORT-001/PORT-002; build/test seam (TEST-001/BUILD-001); UX confirmation direction.
- **Acceptance criteria:** No action executes from an unvalidated bare PID; same-process multi-port impact shown; stale generation/reused identity changes result in zero kills; partial/denied outcomes are exact; success requires observed target release; tests use owned helpers/fakes only.
- **Required regression tests:** Pure plans for one/selected/bulk; shared PID; stale snapshot; identity mismatch simulated with fake clock/PID; child/grandchild graceful/force/denied/exited; endpoint still bound after process exit; duplicate rows. Manual disposable-server matrix.

### PROC-002 — Notification can terminate a later, unrelated target
- **Severity / status:** P0; **Implemented (automated verified; manual shell notification/click verification pending)** — Phase 2. Stored-PID kill removed; see Phase 2 status.
- **Phase 2 status:** Implemented (verification pending manual shell click test). Evidence: `src/core/notification_policy.{h,cpp}` (evidence kinds, PossibleOrphan wording, dedupe/cooldown, click revalidation decisions PresentFresh/ExpiredStillPresent/TargetGone/OwnershipChanged/MissingIdentity/ExpiredStale); `src/tray.cpp` notification click calls `OpenNotificationReview()` (fresh `ShowFlyout` rescan + live listener probe), no termination call; `m_lastNotifiedConflictPid`/mutable PID action fields removed; `SyncTrayState` uses `MaybeShowNotification` with advisory “Possibly orphaned… inferred orphan heuristic… not a confirmed conflict” text; review view offers only “Review safe stop options” which opens the normal stop preview. Automated: `tests/phase2_tests.cpp` PHASE2 4 (dedupe/cooldown, missing identity, inference not notifiable, confirmed conflict, fresh/changed/reused-PID/gone/expired/missing-identity click decisions) and static checks (no `m_lastNotifiedConflictPid`, no `TerminateProcessByPid` in tray). Manual pending: real Windows balloon click/expired/multiple notifications and shell callback after shutdown.
- **Category:** Process safety / notifications.
- **Evidence:** `tray.cpp:312–360` chooses orphan-like dev listener on six fixed ports, stores one `m_lastNotifiedConflictPid`/port. `WndProc` `NIN_BALLOONUSERCLICK` (`2766–2775`) later calls `TerminateProcessByPid` on the mutable stored PID, with no port/process revalidation or association with the clicked notification. “Conflict” is inferred from orphaning, not a bind failure.
- **Source:** `src/tray.cpp:312–360,2766–2775`; `src/process.cpp:505–end`.
- **User impact:** Clicking an old/queued balloon can kill a different process after PID reuse or a target change; a legitimate detached process is mislabeled.
- **Remediation:** Make notifications non-destructive: open PortPeek details/pending review. If any action is allowed, bind stable semantic event + verified identity and newly validate in an explicit confirmation. Suppress/dedupe stale notices.
- **Dependencies:** PROC-001; identity snapshot; UX-002.
- **Acceptance criteria:** Balloon click never directly terminates anything; target identity changes make detail/review stale; no persisted PID-only action; heuristic is labeled inferred and cannot claim observed `EADDRINUSE`.
- **Required regression tests:** Notification event with target replaced/closed; double balloon/click; repeated sync dedupe; callback after shutdown; policy test proving no termination entrypoint. Manual shell notification test.

---

## Tray, UI and UX

### TRAY-001 — Overflow flyout placement is not icon-anchored; navigation moves it
- **Severity / status:** P1; **confirmed defect**.
- **Category:** Tray / window placement.
- **Evidence:** `tray.cpp:2763–2795` decodes v4 event point/passes it; `ShowFlyout` (`1516–1664`) chooses bottom taskbar y solely from `rcWork.bottom-winH-margin` (`1591–1594`), not click y; clamps x (`1618–1619`). No `Shell_NotifyIconGetRect` use. `RebuildFlyoutLayout` (`1482–1513`) moves the open window via a different rule (top only if click near top; otherwise bottom), omitting side/auto-hide conventions. Overflow is not specially handled.
- **Source:** `src/tray.cpp:1482–1621,2763–2795`.
- **User impact:** Clicking hidden-tray overflow opens near a seemingly fixed taskbar position; nearby icons map to same point; opening details/back jumps or resizes; multimonitor/edge contexts are inconsistent.
- **Remediation:** One placement policy with real icon rect via supported shell API when valid and explicit anchor fallback; preserve anchor across all navigation/resizes; work-area/DIP/edge test model.
- **Dependencies:** UI-001/ARCH-001 for clean shell boundary; DESIGN anchoring contract.
- **Acceptance criteria:** Overflow and visible icon placement near evidence-supported anchor; no alternate submenu rule; fits on all work-area edges and monitors; one geometry function exercised by tests.
- **Required regression tests:** Synthetic anchor/work-area/DPI/negative coordinate matrix; integration/manual visible/overflow/bottom/top/side/auto-hide; open -> deepest panel -> back rects.

### TRAY-002 — Time-based click/focus suppression and focus races
- **Severity / status:** P2; **confirmed mechanism**, exact shell symptoms **unverified**.
- **Category:** Tray input / robustness.
- **Evidence:** `ShowFlyout` ignores events for 350 ms after open or dismiss (`tray.cpp:1517–1528`); `WM_ACTIVATE` hides on inactive and records time (`2627–2635`); select/button-up/right cases share handler (`2778–2792`). No explicit gesture/token state across shell event types; foreground activation failures not reported.
- **Source:** `src/tray.cpp:1516–1542,2627–2635,2763–2806`.
- **User impact:** Legitimate rapid clicks can be ignored; outside-click/button-up sequences can race; keyboard focus may not land reliably depending on shell state.
- **Remediation:** Normalize tray event semantics and use deterministic open/dismiss intent plus verified focus owner; retain narrowly scoped duplicate normalization after testing real shell event order.
- **Dependencies:** TRAY-001 shell boundary.
- **Acceptance criteria:** Recorded event traces for click/double-click/outside/hotkey produce intended toggle; no reopen after dismiss; no swallowed intentional clicks; keyboard activation reliable.
- **Required regression tests:** Event-state model with captured Windows message sequences; manual matrix across visible/overflow/hotkey/second-launch.

### UI-001 — Custom drawn UI lacks semantic controls, keyboard navigation and accessibility
- **Severity / status:** P1; **confirmed design limitation**.
- **Category:** UI / accessibility.
- **Evidence:** `FlyoutWndProc` (`tray.cpp:2109–2714`) paints rows manually and reacts to a handful of keys; search query is not an Edit control (`2637–2698`), no UI Automation provider/accessible peers or focusable row model found. Mouse keys handle Back/Ctrl+F/Escape/F5 but not general navigation/activation of nested actions.
- **Source:** `src/tray.cpp:362–1513,2105–2714`.
- **User impact:** Keyboard-only and assistive-technology users cannot reliably use the app; text editing/IME/paste differs from Windows norms; focus location is unclear with mouse.
- **Remediation:** Semantic native controls or explicit UIA tree/action/focus model with real text input and complete keyboard navigation as part of new presentation foundation.
- **Dependencies:** ARCH-001; native rendering decision.
- **Acceptance criteria:** Keyboard-only workflow for all approved actions; caret/selection/IME/paste in search; Narrator/automation sees names/roles/states/results; visible focus all themes/DPI.
- **Required regression tests:** Keyboard/navigation state tests and accessibility tree assertions; manual Narrator/NVDA and keyboard matrix.

### UI-002 — Fixed pixel layout, clipping and ineffective DPI scaling
- **Severity / status:** P2; **confirmed design limitation**.
- **Category:** Visual quality / DPI.
- **Evidence:** Flyout fixed width 360, cap 560 and hardcoded row/toolbar insets (`tray.cpp:1482–1513,220–339` in Canvas; inspector rows at `719–1478`). Font sizes use screen DC `GetDeviceCaps` rather than target monitor (`54–95`), labels mostly `DT_SINGLELINE` with ellipsis; no `WM_DPICHANGED` implementation although manifest declares PMv2 (`res/app.manifest:24–29`).
- **Source:** `src/tray.cpp:54–95,1482–1513,2214–2508`; `src/canvas.cpp:220–226`; `res/app.manifest:24–29`.
- **User impact:** Long instructions/paths/actions clip in ordinary state and worse at DPI; changing monitors/font size misrenders; essential destructive context hidden.
- **Remediation:** Monitored DIP layout, DirectWrite/metrics/dynamic rows, clear overflow rules, explicit per-monitor change handling; content-driven type scale.
- **Dependencies:** Native rendering/UI foundation; DESIGN responsive rules.
- **Acceptance criteria:** Longest supported labels/URLs/paths and 100–200% DPI remain readable; essential action/target not truncated; layout clamps within work area.
- **Required regression tests:** Layout matrix with synthetic fonts/text/DPI/work areas; screenshot/manual multi-DPI transition.

### UX-001 — Inconsistent implicit targets for per-port/global actions
- **Severity / status:** P1; **In progress / partially resolved** (stop workflow now previews explicit targets; other per-port/global actions still implicit).
- **Phase 2 status:** Partially resolved. Row/bulk stop actions now open an impact preview listing PID, process, project, ports, other listeners and unrelated-process scope before any action; notification review exposes a target-specific stop preview. Copy URL, tunnel, Canvas, hotkey and browser actions still use legacy implicit first-dev/default-port resolution, so the broader UX-001 acceptance criteria remain open.
- **Category:** Interaction / predictability.
- **Evidence:** Phone picker selects multiple dev targets, but Copy URL uses first dev row (`tray.cpp:1957–1964`), tunnel target falls back first dev or 3000 (`1987–1992`), Canvas tray uses first (`1894–1904`), hotkey uses cached first dev or 3000 (`2750–2758`). Selection in list does not consistently determine action target.
- **Source:** `src/tray.cpp:1688–1715,1814–1895,1957–2003,2745–2758`.
- **User impact:** User can share/preview/copy the wrong service; single-server testing hides flaw; multi-service becomes dangerous.
- **Remediation:** Define one selected-service context with explicit target for every action; route picker when ambiguous; global actions not silently use first/default without disclosure.
- **Dependencies:** Listener/model identity (PORT-001), command dispatch.
- **Acceptance criteria:** Every action records displayed target; multi-service tests never pick implicitly; default target only if explicit product policy and visible; picker preserves intended selection.
- **Required regression tests:** Target resolution for 0/1/2/20, filtered/pinned/selected, vanished selection and global tools; manual two-server comparisons.

### UX-002 — Flat hierarchy and weak operation feedback
- **Severity / status:** P2; **confirmed issue**.
- **Category:** Information architecture / feedback.
- **Evidence:** Main flyout builds long similarly styled action list (`tray.cpp:548–678`); hide/rebuild/rescan common; external action booleans mostly ignored; Clipboard `EmptyClipboard`/transfer no user result (`ports.cpp:324–end`; `tunnel.cpp:63–65`); kill plays sound before result. Repeat bulk stop exists.
- **Source:** `src/tray.cpp:400–678,1686–2104`; `src/ports.cpp:273–end`.
- **User impact:** Hard to discover primary actions; users can't tell whether copy/open/stop succeeded; destructive commands lack sufficient consequence context.
- **Remediation:** Apply hierarchy/action bar/context design, typed operation result and pending/success/error/partial presentation; remove duplicates.
- **Dependencies:** ARCH-001/new UI; command results.
- **Acceptance criteria:** Primary workflow visually first; every external action displays successful completion or recoverable reason; no success sound/toast for stale/failed operation.
- **Required regression tests:** Result formatting/state transitions; manual forced failure review.

---

## Mobile Canvas

### CANVAS-001 — Browser attachment/ownership is unreliable; toolbar can orphan
- **Severity / status:** P1; **remediated in Batch 4 (automated + live WebView2 verifier passed; manual mixed-DPI/soak verification pending)**. Replaced external Chromium app launch and detached popup toolbar with a single native Win32/Direct2D host window owning an isolated WebView2 controller (`src/canvas.{h,cpp}`), dedicated `%LOCALAPPDATA%\PortPeek\WebView2` profile, callback lifetime guards, and explicit event-token teardown.
- **Category:** Canvas lifecycle.
- **Evidence:** `OpenCanvas` launches Chromium app with flags and no profile argument (`canvas.cpp:204–247`), closes own handles, polls top-level windows by launch PID up to ~1.2 s (`253–265`). Existing browser can redirect request to another process; `foundHwnd` null still leads to toolbar creation and `m_isOpen=true` (`267–303`). Toolbar is separate unparented `WS_POPUP`; only manual toolbar drag moves both (`489–545`); state holds raw HWND with `IsWindow` checks and `WM_CLOSE` (`306–341`).
- **Source:** `src/canvas.cpp:204–341,413–551`.
- **User impact:** Preview can open without controls, controls can act near unrelated window, dragging/closing preview leaves toolbar orphaned, closing can miss/fail, PortPeek exit leaves browser.
- **Remediation:** Replace with owned `CanvasSession` host; declared identity/lifecycle, integrated frame/controls, no independent HWND coordination for core preview. Revalidate any target before resize/capture/close.
- **Dependencies:** Native utility window foundation; host decision (WebView2/CDP/dedicated).
- **Acceptance criteria:** No toolbar without controlled preview; external close/crash transitions state; tool moves as one session; never captures/modifies unrelated window; close/exit cleans owned resources.
- **Required regression tests:** Fake host lifecycle state model + actual supported host matrix: existing profile/browser, attach fail/timeout, external close/minimize, move, close/restart/exit.

### CANVAS-002 — Not genuine mobile viewport emulation
- **Severity / status:** P1; **remediated in Batch 4 (verified live via WebView2 CDP + JS fixture; interactive manual click/scroll/HMR checks pending)**. Implemented `Emulation.setDeviceMetricsOverride` (`dontSetVisibleSize: true`, CDP `scale`), `Emulation.setTouchEmulationEnabled`, and `Emulation.setUserAgentOverride` for `iPhone 16` (393×852 DPR 3), `Google Pixel 8` (412×915 DPR 2.625), and `iPad` (820×1180 DPR 2). Live fixture confirmed invariant CSS viewport across Fit/50%/75%/100%, DPR, `maxTouchPoints=5`, `ontouchstart=true`, and orientation. Chromium emulation is not iOS WebKit/Safari.
- **Category:** Canvas capability accuracy.
- **Evidence:** `GetCurrentViewportDimensions` (`canvas.cpp:178–195`) swaps/scales explicit width/height; `OpenCanvas` sends `--window-size`/`--user-agent` (`231–234`). No profile, DPR, touch, safe area/notch, viewport meta enforcement or viewport capture protocol. `ApplyWindowPositions`/CycleScale resize outer window (`319–357`).
- **Source:** `src/canvas.cpp:165–195,230–234,319–357`.
- **User impact:** CSS viewport narrower than requested due browser chrome/display scaling; wrong DPR/mobile media queries/touch behavior; user believes wrong breakpoint result; scale changes layout.
- **Remediation:** CDP/host emulation contract for metrics/DPR/touch/UA/orientation; integrated controls; label fidelity limits clearly.
- **Dependencies:** CANVAS-001; AD-07 approved goal; host protocol choice.
- **Acceptance criteria:** Inspectable CSS viewport matches device spec after frame/scale changes; DPR/touch/UA verified in page; scale doesn't alter virtual CSS size; test fixtures prove query behavior; real-device claims qualified.
- **Required regression tests:** CDP/host conformance against local HTML fixture reporting metrics/DPR/touch/UA/media queries; preset/rotation/scale geometry and actual host integration.

### CANVAS-003 — Full-window/desktop screenshot path and unchecked clipboard transfer
- **Severity / status:** P1; **remediated in Batch 4 (verified live via CDP + clipboard readback; Paint paste manual check pending)**. Replaced `PrintWindow`/`BitBlt` screen fallback with CDP `Page.captureScreenshot` (`fromSurface: true`, `captureBeyondViewport: false`), strict Base64/PNG-IHDR decoding, WIC conversion to 32bpp `CF_DIB` + `PNG` clipboard formats, checked `OpenClipboard`/`EmptyClipboard`/`SetClipboardData` ownership, and fail-closed error feedback.
- **Category:** Canvas capture/privacy.
- **Evidence:** `CaptureScreenshotToClipboard` uses `GetWindowRect` + `PrintWindow(PW_RENDERFULLCONTENT)` and `BitBlt` screen fallback (`canvas.cpp:371–410`), captures entire target HWND not content only. `OpenClipboard` via `nullptr`, empties clipboard; ignores failed `SetClipboardData`/ownership; bitmap ownership handling on failure suspect; success beeps. Canvas HWND may be misidentified from CANVAS-001.
- **Source:** `src/canvas.cpp:371–410`.
- **User impact:** Screenshot may include browser chrome/overlapping unrelated desktop content or fail silently; replaces clipboard without certainty.
- **Remediation:** Capture rendered content through host protocol/viewport bounds; fail closed if unavailable; verified clipboard ownership/result. No desktop fallback for device screenshot.
- **Dependencies:** CANVAS-001/CANVAS-002.
- **Acceptance criteria:** Captured dimensions equal selected virtual viewport/content contract; no other desktop windows; clipboard gets bitmap only on checked success; closing/unrelated HWND can't trigger capture.
- **Required regression tests:** Fake capture provider bounds/error; actual host screenshot pixel-dimension and overlap test; clipboard contention/failure manual/integration.

---

## Discovery, network and sharing

### PORT-001 — Raw socket bindings/owners are collapsed to one port entry
- **Severity / status:** P1; **Phase 3 engine implemented and automated coverage passed; manual multi-owner UI pending**.
- **Phase 3 evidence:** Synthetic same-port/different-owner fixtures and owned live TCP/UDP v4/v6 endpoints verify tuple and ownership preservation. The tray no longer uses the synchronous TCP grouping path. Scoped IPv6 and real multi-owner shared bindings still need manual coverage.
- **Phase 2 status:** Partially resolved. `src/ports.{h,cpp}` now attaches `processIdentity` (PID + creation time + image path/name), snapshot generation, observed listener endpoints (`protocol`/`addressFamily`/`address`/`port`) for the primary owner, and `otherListenerPids` for other owners on the same port; `src/process.{h,cpp}` exposes `GetProcessIdentity`. Rows remain port-grouped legacy projections (first non-zero PID chosen as primary; other owners not individually represented), and discovery/probing is still synchronous in `ShowFlyout`. No multi-owner/live IPv6 listener integration matrix yet; full immutable snapshot model remains Phase 3.
- **Category:** Port discovery/model.
- **Evidence:** `CollectIpv4Listeners`/`CollectIpv6Listeners` (`ports.cpp:42–94`) produce bindings, then `std::map<uint16_t,DWORD>` (`166–182`) retains only first PID per port; address, family, protocol, scope not in `ListeningPort`. Process discovery reads tables without persisted identity/creation time.
- **Source:** `src/ports.cpp:42–94,166–271`; `src/process.cpp:180–365`.
- **User impact:** Same number different services/addresses hidden; actions can kill wrong owner; IPv6/LAN/loopback distinction and diagnostics false; refreshes key by number.
- **Remediation:** Normalize immutable endpoint/owner identity records, group in view deliberately; persist process creation time where possible and mark unknown.
- **Dependencies:** Core models/snapshot; action safety.
- **Acceptance criteria:** Multi-binding fixture yields distinct endpoints/owners; UI groups without losing access; actions identify exact owner; IPv4/IPv6 protocol preserved; stale identity prevented.
- **Required regression tests:** Synthetic normalization fixtures plus owned IPv4/IPv6/listener tests; multi-owner if Windows fixture permits; same port different protocols/addresses.

### PORT-002 — Heuristics/alias defaults presented as authoritative service labels
- **Severity / status:** P2; **core policy implemented and automated; presentation acceptance pending**.
- **Phase 3 evidence:** Classification produces evidence/confidence, ports are weak hints, UDP/database rows have no web action and examples are labeled. Full provenance presentation by field remains deferred.
- **Category:** Service classification.
- **Evidence:** `IsDevelopmentServer` port/name heuristics (`ports.cpp:99–150`); aliases default assigned projectName and force dev for 5432/3306/6379/27017/11434 (`215–223`); framework detection strings (`process.cpp:66–90`); HTTP header overrides after heuristic (`ports.cpp:243–264`).
- **Source:** `src/ports.cpp:99–150,200–265`; `src/process.cpp:66–170`; `src/alias.cpp:15–25`.
- **User impact:** Database/nonweb service shown like openable website; unknown project mislabeled; dev classification drives probes/stop-all.
- **Remediation:** Separate observed kind/bind/process from inferred project/framework; provenance/confidence labels; service-kind policy prevents web URL defaults for non-HTTP.
- **Dependencies:** PORT-001; UI presentation.
- **Acceptance criteria:** Every field has provenance/confidence; defaults marked built-in; deliberate override possible; nonweb not given fake docs/URLs; tests cover collisions.
- **Required regression tests:** Classification matrix with port collisions/unknown metadata/alias overrides; UI provenance model.

### NET-001 — Root HTTP GET guesses TLS and documentation routes without verification
- **Severity / status:** P1; **Phase 3 HTTP and documentation policy implemented; live TLS matrix pending**.
- **Phase 3 evidence:** Owned loopback HTTP verifies production WinHTTP response and identity checks; fake fixtures cover certificate failure and stale shortcut removal. Content tests reject SPA titles, malformed JSON and nested lookalikes. Exact custom routes and full live TLS/timeout/redirect combinations are still unverified.
- **Category:** HTTP probing / truthfulness.
- **Evidence:** `ProbeLoopbackPort` sends plain `GET /`, limits ~8 KiB (`probe.cpp:90–197`); TLS inferred from first 0x15/0x16 byte or a 400 containing “https/ssl” (`204–230`); Swagger path guessed from framework/title/body substring, no request to route (`264–278`); `ProbeSwaggerEndpoint` only calls root (`301–303`); UI opens guessed route (`tray.cpp:489–503,1706–1715`).
- **Source:** `src/probe.cpp:90–303`; `src/ports.cpp:227–264`; `src/tray.cpp:1706–1715`.
- **User impact:** Wrong scheme, fake “Open API Docs” button, broken browser URL, false positives/negatives; sensitive app logic invoked by root GET.
- **Remediation:** Target policy/provenance; real bounded HTTP/HTTPS client/allowlisted checks; verify docs route before verified action; distinguish guess from observed.
- **Dependencies:** PORT-001/PERF-001; probe redesign.
- **Acceptance criteria:** HTTPS only on real handshake or explicit config; docs only labeled verified after successful route check; test request counts/routes; timeout/cancel/limit enforced.
- **Required regression tests:** Local HTTP/TLS/redirect/large/slow fixtures, custom docs endpoint, false-positive page, cancellation; assert exact requests.

### NET-002 — Latency/health semantics and history are misleading
- **Severity / status:** P2; **Phase 3 model and legacy projection implemented; UI labeling/manual validation pending**.
- **Phase 3 evidence:** Separate local TCP/connect and HTTP response timings, HTTP status, timestamps, and six in-memory samples per surviving service identity. No periodic measurements, transferred PID-reuse history or inferred offline state from a slow response.
- **Category:** Monitoring semantics.
- **Evidence:** latency is whole root request partial-response elapsed, truncated integer (`probe.cpp:199–209,280–288`); health thresholds <=50/<=1000/>1000 classify slow/hung while default budget 30 ms; global static `map<port,vector<int>>` six entries (`289–296`) persists across process/owner changes and closed/open scans.
- **Source:** `src/probe.cpp:199–209,280–296`; `src/ports.cpp:155–164,228–232`.
- **User impact:** “Hung”/fast/healthy claims don't represent service/ping; sparkline transfers to new process; old samples remain; no timestamp/identity.
- **Remediation:** Define metric (HTTP response vs connect), per-service identity/timestamp, honest thresholds/error states, bounded refresh policy; remove “live” claim unless implemented.
- **Dependencies:** PORT-001; NET-001; PERF scheduler.
- **Acceptance criteria:** Sample keyed to service identity/generation; new process shows empty/new history; errors distinct from slow; test clock/latency bounds; no background graph sampling without approval.
- **Required regression tests:** Fake clock/socket outcomes/cancel/timeout, owner replacement, history bound/eviction, formatter vs actual timestamps.

### NET-003 — LAN QR URL is not proven reachable by the target listener/network
- **Severity / status:** P1; **implemented & automated verified in Batch 5; physical-device reachability remains manual pending**.
- **Batch 5 evidence:** Pure `src/core/lan_policy.{h,cpp}` + `GetAdaptersAddresses(AF_UNSPEC)` in `src/lan.{h,cpp}` (classifies Wi-Fi/Ethernet/VPN/Virtual/Docker-WSL/Loopback/Disconnected, never fabricates `127.0.0.1` fallback), IPv6 bracket formatting & zone stripping, loopback-only guidance with copyable framework command only when recognized, multi-interface selector UI, HTTPS certificate notice, and crisp integer-scaled QR layout (`ComputeQrLayout`, ≥4-module quiet zone) in `src/ui/components.cpp`. Covered in `tests/batch5_tests.cpp` and `out\batch5\screenshots\01..05,20`.
- **Phase 3 evidence:** Loopback yields no candidate, wildcard uses the adapter choice, IPv6-only/scoped cases have no IPv4 QR, and the QR view labels reachability unverified. Physical-device, VPN and firewall acceptance is pending.
- **Category:** LAN sharing.
- **Evidence:** `GetPrimaryLanIpv4` selects/filtered adapters by heuristic (`lan.cpp:19–118`); `FormatLanUrl` builds URL from port/protocol (`120–126`); `entry.lanUrl` constructed before bind/address awareness (`ports.cpp:173–225`); no bind/reachability/firewall/network-change check before QR.
- **Source:** `src/lan.cpp:19–126`; `src/ports.cpp:173–225`; `src/tray.cpp:719–792,1814–1845`.
- **User impact:** Phone cannot connect to loopback-only server, wrong adapter/VPN, blocked firewall/IPv6-only; user blames scan.
- **Remediation:** Model bind/interface compatibility, select/diagnose candidate URLs and show untested status; optional reachability diagnostics; clear sharing hints.
- **Dependencies:** PORT-001; network adapter service.
- **Acceptance criteria:** Loopback-only not advertised as known LAN-reachable; no false “verified”; alternate address/candidate selection visible; scan/network change stale handled.
- **Required regression tests:** Adapter/binding model matrix; mock/loopback interfaces; manual same-LAN/firewall/VPN matrix.

### TUNNEL-001 — Tunnel readiness, pipe draining and lifecycle are unreliable
- **Severity / status:** P1; **remediated in Batch 5 (automated state machine/parser verified; live `cloudflared` reachability manual pending)**.
- **Batch 5 evidence:** Added pure `src/core/tunnel_policy.{h,cpp}` (`TunnelLifecycleState`, strict HTTPS URL validation, bounded partial-chunk `TunnelOutputParser`, endpoint eligibility, trusted exe path check, startup timeout, service-stopped/replaced transitions). Overhauled `src/tunnel.{h,cpp}` with kill-on-close Job Object (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`), owned handles, continuous bounded pipe draining, NO auto clipboard copy, and `ValidateSharedEndpoint()` hook on discovery refresh. Covered in `tests/batch5_tests.cpp` and `out\batch5\screenshots\06..12`.
- **Category:** Public tunnel management.
- **Evidence:** `StartQuickTunnel` uses global pipe/thread/state, creates worker, state `isRunning=true` immediately (`tunnel.cpp:129–208`); reader exits after first URL and stops draining output (`46–72`), shared stop flag races restart (`200` vs `104–126`); stop closes pipe, waits 200 ms and ignores result (`104–126`); `GetStatus` clears only on exit poll (`78–89`); no exit reason/timeout/retry event; no Job Object/full owned descendant guarantee; thread creation failure leaks params/state.
- **Source:** `src/tunnel.cpp:14–126,129–208`; `src/tray.cpp:943–1012,1979–2003`.
- **User impact:** Hanging provider pipe, false “active/ready”, old URL after restart, orphans after crash/stop, no reason on failure, UI stale during connect.
- **Remediation:** Per-session supervisor/state machine with owned process tree, continuous bounded drain, readiness evidence, timeouts/cancel, event delivery and bounded shutdown/fallback.
- **Dependencies:** PERF-001/scheduler, platform process ownership; UX confirmation.
- **Acceptance criteria:** Ready only after validated URL/provider health; child output never blocks; stop/exit/restart cleans verified owned tree; events/results exact; no global session races.
- **Required regression tests:** Fake CLI fixtures for bursts, delayed/no URL, crash, wrapper exit, cancel/restart, stop timeout; opt-in provider manual test.

### TUNNEL-002 — Implicit public exposure and automatic package fallback
- **Severity / status:** P1; **remediated in Batch 5 (automated + fixture UI verified; opt-in live provider manual pending)**.
- **Batch 5 evidence:** Removed silent `cmd.exe /c npx --yes localtunnel` fallback completely. `PublicTunnel` panel requires explicit confirmation displaying service, local target, provider, and exposure notice; Localtunnel is exposed strictly as an explicitly labeled manual CLI copy command; missing `cloudflared` fails cleanly with zero downloads/auto-execution; compact active-tunnel indicator shown on main flyout only while active.
- **Category:** Security/privacy / sharing UX.
- **Evidence:** `StartCloudflareTunnel` silently uses first dev/default port (`tray.cpp:1987–1992`); provider starts HTTP localhost URL (`tunnel.cpp:148–168`); if `CreateProcessW` for cloudflared fails, runs `cmd /c npx --yes localtunnel` (`166–184`) without a separate consent/install dialog; endpoint/go UI labels truncated (`987`), no target/provider exposure preview.
- **Source:** `src/tray.cpp:943–1012,1987–1995`; `src/tunnel.cpp:147–184`.
- **User impact:** A different running service or package/network artifact becomes publicly reachable; npx can download/run code; user may not know active exposure.
- **Remediation:** Explicit target/provider/visibility confirmation, dependency/install behavior with consent/error, persistent session status/Stop, no silent provider substitution.
- **Dependencies:** TUNNEL-001; UX-001; SEC-001.
- **Acceptance criteria:** No tunnel or package install starts from ambiguous target/fallback; confirmation names URL host/port and exposure; active provider/Stop visible; denied/missing dependency explained.
- **Required regression tests:** Command policy/UI confirmation state tests; provider-missing fake adapter; manual approval-only provider flow.

---

## Modules, configuration and integrations

### RADAR-001 — PATH “conflicts,” shims and versions misrepresented
- **Severity / status:** P2; **remediated in Batch 5 (automated + fixture UI verified)**.
- **Batch 5 evidence:** `src/radar.{h,cpp}` reads Machine/User/Process PATH separately, expands env vars, normalizes/dedupes case-insensitively, distinguishes Active / Multiple installs / Windows Store alias / Shadowed / Not found (multiple installs ≠ automatic conflict), keeps missing tools visible, defaults to passive PE metadata versioning with `IsSafeForVersionProbe` rejecting Store stubs and workspace binaries, and outputs emoji-free Markdown omitting sensitive env vars.
- **Category:** Toolchain diagnostics.
- **Evidence:** `ScanToolchains` checks each PATH dir for each filename (`radar.cpp:202–241`), calls multiple matching files/aliases collision (`252–260`); Store marker checks any path (`243–250`), while active is first; absent tools skipped (`238–275`) making tray Not Found branch unreachable; version uses PE or one-line CLI output with 400 ms polling/truncation and strips prefixes (`80–179,263–270`); no full cmd/alias/shell scope.
- **Source:** `src/radar.cpp:28–79,80–179,188–315`; `src/tray.cpp:1395–1478`.
- **User impact:** False conflicts between python/python3 or pnpm wrappers; misleading active version; missing runtime hidden; “clean” when none found; scanning can block/trigger programs.
- **Remediation:** Separate resolution model/shell scope, candidate kinds, missing/unknown, proxy markers and active evidence; passive metadata first; asynchronous explicit probing.
- **Dependencies:** SEC-001; PERF-001; native utility window.
- **Acceptance criteria:** Missing listed as not found; alias alternatives distinguished from separate shadowed installs; active rule documented/tested; exact command/timeout/exit evidence; no truth claim from stub output.
- **Required regression tests:** Deterministic fake PATH trees: missing, duplicate wrappers, canonical duplicates, Store shim, bad version, timeout; manual real-machine comparison.

### ALIAS-001 — Workspace aliases unwired, global/unclear marking semantics
- **Severity / status:** P2; **remediated in Batch 5 (automated + fixture UI verified; live interactive edit manual pending)**.
- **Batch 5 evidence:** Added atomic temp-file-and-replace persistence (`SaveAliasPersistent` / `RemoveAliasPersistent`), external modification conflict detection (`FileStamp`), `ManualEditRequired` refusal for commented INI/invalid JSON, workspace reload fix after save, and `PortAliases` panel separating Active aliases from Built-in examples with reload/open-location/remove actions and diagnostics.
- **Phase 3 evidence:** JSON/INI validation, scoped parent matching, workspace/user precedence and example separation have tests; legacy loader passes #32. Runtime config reading is bounded and scoped to observed projects. No alias editor.
- **Category:** Workspace/config.
- **Evidence:** `LoadAliasesFromFolder`/`Reload`/`SetAlias` exist (`alias.cpp:104–156`) but only `GetAliasForPort` called in production (`ports.cpp:215–223`); no production `LoadAliasesFromFolder` caller found. Initialize loads CWD/profile files into shared map (`alias.cpp:113–132`); defaults map stored same as configured; JSON scanner simplistic (`27–60`); no reload UI. Existing features.md:94–98 advertises workspace priority and registry overrides not implemented in source.
- **Source:** `src/alias.cpp:12–161`; `src/ports.cpp:215–223`; `src/tray.cpp:1013–1048`; `features.md:74–99`.
- **User impact:** Workspace `.portpeek` not loaded from detected project; aliases may be wrong/ignored; users cannot distinguish defaults; invalid file no feedback; duplicate pin schema from docs ignored.
- **Remediation:** Explicit project/workspace resolution and structured config with precedence, provenance/error and reload; or honestly constrain feature to supported files. Do not persist guessed labels as config.
- **Dependencies:** PORT-002/workspace discovery; config layer.
- **Acceptance criteria:** Detected active workspace file affects only matching project; precedence/root selection tested; defaults labeled; errors do not silently vanish/reload works per policy.
- **Required regression tests:** Temp project trees, malformed/oversized/escaped JSON, precedence, no workspace, multiple projects, reload/change events; UI display provenance.

### EPHE-001 — Manifest presence/TCP reachability is not session identity; block/unverified compatibility
- **Severity / status:** P2; **hardened in Batch 5 (automated fixture verified; live Ephe app manual pending)**.
- **Batch 5 evidence:** Replaced fragile substring parser with strict `PortPeekCore::JsonObjectReader` validation, added `EpheDiscoveryReport` distinguishing `NotInstalled`, `InstalledInactive`, `Active`, `StaleOnly`, `MalformedManifest`, and `UnsupportedProtocol`, added bounded `VerifyEpheHttpResponse()` helper, and made `AppDiscoveryManager` thread-safe. Separate Ephe repository was not modified.
- **Category:** Third-party integration.
- **Evidence:** Discovery reads fixtures under `%LOCALAPPDATA%\Ephe\PortPeek` (`app_discovery.cpp:223–279`), custom field parser/URL prefix checks (`129–222`), TCP reachability (`89–127`); no auth/owner identity; session open/all is tray direct browser launch (`1314–1394,1860–1891`); scan synchronous on open. Tests #11–30 exercise data fixtures not live Ephe; version compatibility not verified.
- **Source:** `src/app_discovery.cpp:89–279,283–415`; `src/tray.cpp:1314–1394,1860–1891`.
- **User impact:** Stale manifest+unrelated listener may look live; untrusted fields overtrusted; launch failures/absent dependencies not clear; slow scan blocks flyout.
- **Remediation:** Strict schema/bounds/trust level, freshness and identity evidence or clearly labeled intent, async worker, explicit launch result and provider versioning.
- **Dependencies:** PERF-001; config/health model.
- **Acceptance criteria:** Hostile/malformed manifests rejected with reasons; stale/reused port not labeled verified live; launch result reported; discovery off UI thread; compatibility matrix documented.
- **Required regression tests:** Schema fuzz/property fixtures, owner/port-reuse fake adapter, cancellation, missing Ephe, launch failure; opt-in actual Ephe manual.

### SET-001 — Preferences lack effective state and reliable error reporting
- **Severity / status:** P2; **Remediated in Batch 6.5 (automated + fixture screenshots verified; live interactive modal/non-QA tray checks pending)**.
- **Batch 6.5 status:** Completed all remaining production UI workflows and runtime preference bindings: native shortcut capture/re-registration with conflict rollback (`OpenShortcutEditorDialog` + `ApplyShortcutBindings`), editable Free Port Finder (`OpenFreePortInputDialog` + exact numeric search passthrough + owner inspection), Port Watch creation/removal/pause + coherent quiet-mode baselines + native Windows balloon delivery with multi-event grouping, Exclusions add/remove/clear + live filtering + `HideApp`/`HidePort`, native `ChooseColorW` custom accent with WCAG contrast warning and color swatches, coalesced privacy-safe history (100 identical sweeps → 1 write, opaque hashed key), live `DiscoveryCoordinator::SetIntervals`, live `SortOrder`/`ShowBackgroundServices`/`ShowUdpBindings`/`AnimationsEnabled`, editable cooldown/retention, and zero unhandled `ActionId` or emitted `SceneCommand` values. Automated: 791/791 checks, CTest 8/8. Manual pending: live modal click-through, non-QA tray balloon delivery after user `PID 58240` exits, and moved-exe AutoStart repair UI.
- **Category:** Settings/persistence.
- **Evidence:** `config.cpp:24–269` raw HKCU calls return bool ignored by tray handlers; startup path is current exe; hotkey registration result only partially used and `RegisterGlobalHotkey` called separately (`tray.cpp:221–237,2055–2074`); browser path/name may go stale; theme reads OS only; Canvas state memory-only. No UI reset/portable mode.
- **Source:** `src/config.cpp:8–269`; `src/tray.cpp:221–237,1152–1313,2055–2074`; `src/canvas.cpp:94–196`.
- **User impact:** Toggle can show on while OS rejected entry/hotkey or browser missing; permission/write failures silent; moving exe breaks startup; expectations about portability/theme unclear.
- **Remediation:** Typed settings/effective status, validation/reporting and safe migration; define portable/reset scope with owner.
- **Dependencies:** ARCH/config service; no unapproved product scope.
- **Acceptance criteria:** Every displayed setting shows actual requested/effective state or error; hotkey conflict reported; startup target verified/repair path; malformed registry handled; tests isolated.
- **Required regression tests:** Adapter fake failure/invalid values/restart/migration; manual occupied hotkey and moved exe.

---

## Performance, architecture, security and delivery

### PERF-001 — Synchronous discovery, probing and tool work block UI responsiveness
- **Severity / status:** P1; **discovery/open-path slice implemented and benchmarked; full UI performance still open**.
- **Phase 3 evidence:** Cached flyout path; worker-side collection, alias reads, probing, projection, Ephe and Radar scans. See `docs/PERFORMANCE.md` for legacy/new work timings. Canvas browser attachment and other explicit legacy utility actions still have UI-thread work.
- **Category:** Performance / concurrent architecture.
- **Evidence:** `ShowFlyout` calls `EnumerateListeningTcpPorts(true)`, Ephe discovery and maybe `ScanToolchains(false)` before `CreateWindowExW` (`tray.cpp:1554–1560`); TCP scan probes each eligible port serially 30 ms (`ports.cpp:228–240`); Radar CLI loop can poll up to 400 ms each (`radar.cpp:117–149`); Canvas sleeps 80 ms ×15 in UI call (`canvas.cpp:253–263`); action handlers Sleep 150 ms (`tray.cpp:2032,2048`).
- **Source:** `src/tray.cpp:1554–1560,1907–1913,2028–2052`; `src/ports.cpp:227–265`; `src/radar.cpp:117–149`; `src/canvas.cpp:253–263`.
- **User impact:** Delayed/frozen flyout, navigation and input; hangs amplify with many/slow services or browser/tool conditions; no usable loading/cancel.
- **Remediation:** Cached snapshot first, background coordinator/cancellation, typed partial updates/coalescing, no UI waits.
- **Dependencies:** ARCH-001; PORT-001/probe policy; platform adapters.
- **Acceptance criteria:** UI paint/input responsive while refresh/probe/tool/browser work runs; superseded work cancels; open shows cached state; measured budgets approved/recorded.
- **Required regression tests:** Fake slow adapters prove no blocking; job coalescing/cancel/shutdown; instrumented timings + manual stress with owned servers.

### PERF-002 — Periodic work/performance unknown; duplicate global cache work
- **Severity / status:** P2; **partially resolved**. Engine resources and repeated refresh measured with bounded metadata/probe history and visibility-based scheduling; multi-minute shell soak/power impact pending.
- **Phase 2 status:** Partially resolved. `src/tray.cpp` replaced stored conflict PID with bounded `m_notificationHistory` (16 records capped in tray, policy dedupe/cooldown 5 min) and notification evaluation uses `EvaluateNotificationCandidate`. The 3 s tray sync still calls full `EnumerateListeningTcpPorts(false)` + process metadata on every tick; no resource measurements were taken in Phase 2. PERF-001/PORT-001 measurement work remains open.
- **Category:** Background efficiency.
- **Evidence:** 3 s tray timer (`tray.cpp:42,185,328–360`) scans/enriches every listener and computes orphan heuristics; no persisted cache; process command line/memory per PID/tick; HTTP latency history global static; Radar cache 10 sec but flyout can scan fresh; no measured CPU/memory/leak baseline in repository. Single previous working-set/CPU sample cannot establish idle behavior.
- **Source:** `src/tray.cpp:328–360`; `src/ports.cpp:184–265`; `src/probe.cpp:289–296`; `src/radar.cpp:202–210`; `docs/PERFORMANCE.md`.
- **User impact:** Battery/background overhead with many listeners; unclear regression; stale global data.
- **Remediation:** Measure `docs/PERFORMANCE.md`; incremental cheap diff vs enriched snapshot, tuned cadence on visibility/power, bound caches/history; no speculative budget.
- **Dependencies:** PERF-001/snapshot model.
- **Acceptance criteria:** Baseline known per scenario; idle/tray sync changes documented; history/caches bounded and identity-keyed; no regression beyond approved budget.
- **Required regression tests:** Bench harness/counters, long soak handle/CPU trend, cache eviction/identity tests.

### ARCH-001 — `TrayManager` is a god class; state/render/actions/OS effects coupled
- **Severity / status:** P1; **In progress / partially resolved** (Phase 2 extracted identity/stop/notification domain + platform adapter; `TrayManager` remains a large controller).
- **Phase 2 status:** Partially resolved. New pure policy/executor code in `src/core/` compiles and is tested without `tray.cpp`/Win32 windows (via `IProcessPlatform` and deterministic fakes), and Win32 process operations are behind `src/platform/win32_process.{h,cpp}`. `TrayManager` still owns flyout view/layout/routing and most actions; `ShowFlyout` still performs synchronous discovery/Ephe/Radar work; scheduler/presentation extraction remains future phases. CMake/batch test targets compile the domain/platform sources without linking `TrayManager`.
- **Category:** Maintainability/architecture.
- **Evidence:** `tray.cpp` ~2,800 lines; `RebuildFlyoutLayout` (`362–1513`) creates every surface; `HandleItemClick` (`1686–2104`) calls services/OS directly; `FlyoutWndProc` (`2109–2714`) handles paint/input/navigation; global state in alias/probe/tunnel/radar; duplicated anchor/target/refresh/bulk logic. Tests do not compile tray.
- **Source:** `src/tray.cpp:362–2714`; `src/ports.cpp:166–271`; `src/probe.cpp:289–296`; `src/tunnel.cpp:14–18`; `run_tests.bat:13–15`.
- **User impact:** High regression risk, impossible isolated testing, UI blocking and inconsistent actions; slows every improvement.
- **Remediation:** Modular monolith boundaries/migration in `docs/ARCHITECTURE.md`; extract safety/identity first, then models/services/shell/UI.
- **Dependencies:** Native rendering decision; testing seams; not an all-at-once rewrite.
- **Acceptance criteria:** New domain/service tests link without tray; display/actions/OS accesses only via defined contracts; placement/target policies single implementation; no duplicate god-class state.
- **Required regression tests:** Architecture compile boundary test; contract tests for extracted policies/services; parity characterization during migration.

### SEC-001 — Untrusted inputs/external execution lack consistent defensive boundary
- **Severity / status:** P1; **confirmed risk / design limitation**, no exploitation attempted.
- **Category:** Security/privacy.
- **Evidence:** Raw external process invocations in Radar (`radar.cpp:80–105,263–269`), tunnel fallback (`tunnel.cpp:147–184`), browser/editor/terminal helpers (`ports.cpp:273–316`; `process.cpp:441–484`); manual JSON/manifest/config parsers (`alias.cpp:27–100`; `app_discovery.cpp:37–222`); string URL checks/HTML substring parsing; clipboard emptied/overwritten in actions and worker (`tunnel.cpp:63–65`; `canvas.cpp:395–407`); whole-window capture fallback; no telemetry found but audit/path/process metadata sensitive; unsigned binaries/no updater.
- **Source:** `src/radar.cpp`, `src/tunnel.cpp`, `src/alias.cpp`, `src/app_discovery.cpp`, `src/ports.cpp`, `src/process.cpp`, `src/canvas.cpp`.
- **User impact:** A PATH/manifest/config/proxy could trigger unexpected commands or misleading actions/public exposure; user clipboard/privacy replaced; external code trust not explicit.
- **Remediation:** Defensive input schemas/URL/bounds, pass trusted explicit program paths/consent, avoid automatic npx/runas/reverse shell, checked clipboard/capture, least privilege, signing/update plan.
- **Dependencies:** PROC-001, TUNNEL-001/002, CANVAS-003; config/workspace model.
- **Acceptance criteria:** Every trust boundary has bounds/schema/error and least-privilege proof; no untrusted input constructs a shell command; no automatic install/privilege/public exposure; clipboard/capture failures safe; tests for hostile fixtures.
- **Required regression tests:** Fuzz/bounds schema/URL cases, command-argument builder fixture, clipboard/capture failure, opt-in consent policy; security review of adopted dependencies.

### BUILD-001 — CMake definition cannot build the dirty application
- **Severity / status:** P1; **Implemented (clean configure/build + test target verified locally; CI matrix not run here)**.
- **Phase 2 status:** Implemented (automated verification locally: clean `cmake -S . -B out\cmake -G "Visual Studio 17 2022" -A x64` + `cmake --build out\cmake --config Release` exit 0; `out\cmake\Release\PortPeek.exe` and `out\cmake\Release\portpeek_tests.exe` built; CMake test runner exit 0 with 41 legacy + 188 Phase 2 checks). Evidence: `CMakeLists.txt` now shares the application source list (`canvas.cpp`, `radar.cpp`, `stop_policy.cpp`, `stop_executor.cpp`, `notification_policy.cpp`, `win32_process.cpp`), links `version.lib`, uses `/MT` (`MultiThreaded`), defines `portpeek_tests` console target, and matches `build.bat` flags/sources/libraries. `tests/test_runner.cpp` keeps assertions active in Release (`#undef NDEBUG`) and redirects config tests to a scoped `HKCU\Software\PortPeekTests\<pid>` tree. Remaining: CI workflow parity build/checks not executed in this environment; root stale `PortPeek*.exe` artifacts are intentionally untouched.
- **Category:** Build configuration.
- **Evidence:** `CMakeLists.txt:14–41` omits `canvas.cpp`/`radar.cpp`, while `tray.cpp` references both and `build.bat:44–46` includes them; CMake link list omits `version.lib` (`CMakeLists.txt:53–65`), compile option default differs from `/MT` in batch. CI runs only batch (`ci.yml:35–45`).
- **Source:** `CMakeLists.txt:14–65`; `build.bat:43–51`; `.github/workflows/ci.yml:35–45`.
- **User impact:** Clean CMake path fails or diverges; hidden configuration drift; parallel builds/tests inconsistent.
- **Remediation:** Single source of truth/configured manifest used by both paths or retire stale alternate; validate CI parity.
- **Dependencies:** None for config review; Phase 2 build work.
- **Acceptance criteria:** Clean configure/build CMake and batch both build exact sources/libraries/flags or only one supported path is documented/CI-enforced; no process-kill step.
- **Required regression tests:** Clean CI matrix build each supported config; binary flags/source list check; run test target.

### BUILD-002 — Build/installer force-stop applications; unsigned/ambiguous artifacts
- **Severity / status:** P1; **Partially resolved** (build force-kill removed and verified; installer script updated but NSIS compile/install/uninstall untested here; signing/version policy remains open).
- **Phase 2 status:** Partially resolved. Automated/local verified: `build.bat` and `run_tests.bat` contain no `taskkill`/`Stop-Process`, write only under configurable `out\` directories (`out\batch`, `out\tests`) and preserve root `PortPeek.exe`/`PortPeek-latest.exe`/installers (hashes compared before/after: unchanged); `build_installer.bat` packages `out\batch\PortPeek.exe` into `out\installer\` and fails clearly with nonzero exit when NSIS is missing. Static regression checks in `tests/phase2_tests.cpp` assert no force-kill in build/test/installer scripts, CMake parity sources and removal of process-kill helpers. Updated `installer.nsi` requests cooperative close via `FindWindow("PortPeek_Hidden_Msg_Class","PortPeek")` + `WM_CLOSE` with retry/cancel (install and uninstall), never kills by image name, and preserves `HKCU\Software\PortPeek` user settings on uninstall (removes only install metadata/Run value). Unverified here: NSIS compiler not installed (`build_installer.bat` exited 1 with clear message), so installer compilation, real install/upgrade/uninstall with a running app, and cooperative-close behavior were not executed; code signing and version/provenance policy remain Phase 13/OD-09. CI workflow now records EXE/installer SHA-256 and sizes in build provenance and uploads isolated artifacts (not run in this environment).
- **Category:** Build/distribution safety.
- **Evidence:** `build.bat:42` `taskkill /F /IM PortPeek.exe`; installer `.onInit`, uninstall, install sections execute PowerShell `Stop-Process -Name PortPeek -Force` (`installer.nsi:69–71,114–117,146–154`); all local EXE/installers checked unsigned; PE/manifest/installer all 0.2.1 while latest dirty build shares same version; two EXEs same size/different hashes; installer hashes not proven current source.
- **Source:** `build.bat:42`; `installer.nsi`; `res/resource.rc:10–35`; artifacts.
- **User impact:** A build/install can destroy unsaved running sessions or leave child/browser/tunnel work; users cannot distinguish builds/trust SmartScreen; updates confuse provenance.
- **Remediation:** Remove force-kill from build; cooperative single-instance shutdown with save/confirm in installer/uninstall; isolated artifact outputs; versioned/reproducible/signed release pipeline.
- **Dependencies:** TUNNEL/CANVAS shutdown lifecycle; signing policy.
- **Acceptance criteria:** Build never kills any user process; installer asks running app to exit cleanly and reports refusal/timeout; artifacts map to commit/version and signatures policy; uninstall cleans only owned files.
- **Required regression tests:** Build with running dummy PortPeek process proves no kill; installer lifecycle with running app/child cleanup; artifact hash/signature/version CI verification.

### TEST-001 — Automated suite misses shell and highest-risk lifecycles
- **Severity / status:** P1; **In progress / partially resolved** (Phase 2 added 188-check deterministic + owned-helper regression suite, fixed vacuous #34 and replaced legacy #33; tray UI, installer, manual matrix remain uncovered).
- **Phase 2 status:** Partially resolved. Automated verified locally: `run_tests.bat` → `out\tests\test_runner.exe` exit 0, 41 legacy tests + 188 Phase 2 checks, 0 failures; CMake `portpeek_tests` Release run exit 0 with same counts and assertions active. New coverage: identity/comparison, protection/dedupe/impact, executor matrix via deterministic fake platform, notification policy/click revalidation, build/installer/source static safety checks, and live Win32 adapter integration against owned disposable helper processes (graceful stop with hidden window, graceful-unsupported nowindow helper, identity mismatch no-op, explicit forced stop with verified listener release and bounded cleanup). Legacy test #34 now creates a real mock listener and asserts identity/probe-suppression behavior; legacy #33 replaced; config tests (#6/#35/#36) now use scoped registry keys. Remaining gaps: `tray.cpp` UI/input/keyboard/DPI not compiled into test runner, NSIS/install/uninstall lifecycle not run, shell balloon click manual, disposables/manual matrix in `docs/TESTING.md` section 7 pending, no performance/leak baseline.
- **Category:** Test architecture.
- **Evidence:** `run_tests.bat:13–15` compiles no tray/main; many tests synthetic; #33 only PID edge inputs, #41 only Canvas geometry, #34 could pass empty, #37 weak negative, #38 guess; no stop ownership, tunnel lifecycle, actual browser, tray, keyboard, DPI, installer test. Earlier 41/41 is smoke. Details `docs/TESTING.md`.
- **Source:** `run_tests.bat:13–30`; `tests/test_runner.cpp:514–679`.
- **User impact:** Green suite can coexist with broken user actions/destructive bugs; regression confidence overstated.
- **Remediation:** Domain/service test target, controlled adapter/helper tests, characterization then regression suite, opt-in integration/UI automation + manual matrix.
- **Dependencies:** ARCH-001/test seams; BUILD scripts.
- **Acceptance criteria:** P0/P1 fixes have real regression tests and manual evidence; core tests don't invoke desktop; report distinguishes mocks/actual; CI covers supported build configs.
- **Required regression tests:** Inventory in `docs/TESTING.md`; gate Phase 2/foundation slices on those suites.

### DOC-001 — Existing docs/products claims conflict with source and artifact evidence
- **Severity / status:** P2; **In progress / partially resolved** (Phase 2 engineering docs/issue statuses updated with exact evidence; legacy README/features/SECURITY/CONTRIBUTING/changes.md claims not yet reconciled).
- **Phase 2 status:** Partially resolved. Updated `AGENTS.md`, `docs/ISSUES.md`, `docs/ROADMAP.md`, `docs/ARCHITECTURE.md`, `docs/DECISIONS.md`, `docs/TESTING.md`, `docs/PERFORMANCE.md` with approved Phase 2 policy, implemented boundaries, exact automated vs pending manual evidence, artifact size/hash and unchanged root artifacts. Existing user-facing docs listed in the original evidence (README capacity/CPU/feature claims, features.md “Shipped & Verified”, SECURITY supported versions, CONTRIBUTING size goal, changes.md test counts) remain untouched and still require a dedicated documentation pass/release accuracy review.
- **Category:** Documentation/product truthfulness.
- **Evidence:** `README.md:10–12,70` ~360 KB/<8MB/0% CPU vs current artifact ~695 KB and one non-idle sample only; `README.md:69,138,163` Open All Active while no current UI action found; `README.md:110` registry alias overrides while no such alias reader found; `features.md:8,31,52,75` features “Shipped & Verified” despite unwired workspace aliases/HTTP docs guess/tunnel gaps; workspace pinned JSON schema in `features.md:80–98` not parsed/used by tray; `SECURITY.md:5–7` lists supported 1.0.x while app is 0.2.1 and hotkey/process limits not stated; `changes.md:12` 34 tests while current 41 and earlier <8MB/0.0 CPU claims; CONTRIBUTING 500 KB goal conflicts AD-10/target undecided. `changes.md` also claims auto “OpenAPI probe”/cleanup not established.
- **Source:** `README.md`; `features.md`; `SECURITY.md`; `CONTRIBUTING.md`; `changes.md`; source refs in issues above.
- **User impact:** Users make decisions from inaccurate capability/performance/security claims; support/release reviews misled; contradictions undermine trust.
- **Remediation:** Treat docs as claims requiring evidence; update only in approved documentation slices (Phase 1 did not alter unrelated existing docs), mark experimental/planned/unverified accurately, report measured conditions and agreed targets.
- **Dependencies:** Verified decisions/implementation; DOC updates can begin separately but no claim before code/test proof.
- **Acceptance criteria:** Every user-facing claim maps to implemented evidence or clearly labeled proposal; version/artifact/test counts consistent; unsupported \"verified\" removed; security/support policy accurate.
- **Required regression tests:** Documentation claim checklist in PR/release review; CI version/count/signature/provenance checks where feasible; manual source cross-reference before release.

## Closed/duplicate note

Do not create separate issues for every example of the same defect (for example every clipped label belongs to UI-002; every synchronous service call to PERF-001; every disclosure gap to TUNNEL-002/DOC-001). If future investigation disproves a mechanism or live provider behavior makes an unverified branch fail differently, update evidence/status here rather than claiming fixed. No evidence from Phase 1 changes any prior severity.
