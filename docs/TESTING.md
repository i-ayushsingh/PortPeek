# Testing Strategy and Verification Matrix

Status: Batch 4.5 (Canvas Optimization & Runtime Verification) evidence appended below. Batch 4, Batch 3.5, Batch 3, Phase 3, and Phase 2 evidence remain in force.

## Batch 4.5 verification (Canvas Optimization & Runtime Verification, 2026-12-31)

- `cmd /c "build.bat out\batch4.5 PortPeek-batch4.5.exe"`: exit 0, **0 errors, 0 warnings** (1,489,920 bytes, SHA-256 `D558ADDD6890ED3495A5D1F62249C25F418384C450DA913C9ACDB8A3FF5EE27C`).
- Clean CMake VS 2022 Release build (`out\batch4.5-cmake`): exit 0 (`out\batch4.5-cmake\Release\PortPeek.exe`, 1,477,632 bytes, SHA-256 `C5E8E8EEEE43E1911438FB9FE59EA446A8D32BCB88DBB3AC574350509A6EF85C`).
- `cmd /c "run_tests.bat out\batch4.5-tests"`: exit 0 — **547 automated checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4).
- **Live real OS interactive verification** (`out\batch4.5\PortPeek-batch4.5.exe --diag-batch4.5 out\batch4.5`, real `SendInput` — zero `element.click()`):
  - All 4 corner clicks registered: `corners="bl,br,tl,tr"`.
  - Real Unicode typing registered: `text="PortPeekOK"`.
  - Real `WM_MOUSEWHEEL` scroll verified: `scrollY=6 → 71`.
  - Live reload verified: fixture updated `v1 → v2` and reloaded cleanly.
- **Direct native window captures** (`PrintWindow PW_RENDERFULLCONTENT`) under `out\batch4.5\screenshots\`: `direct-portrait.png`, `direct-interacted.png`, `direct-landscape.png`, `direct-server-error.png`, `direct-service-picker.png`, `direct-clipboard.png`.
- **Isolated `--canvas` child process smoke test:** spawned `PortPeek-batch4.5.exe --canvas --parent-pid <pid> --empty`; verified watchdog auto-exit when parent exits and clean cooperative `WM_CLOSE` (`CLOSED_CLEANLY=True EXIT=0`).
- `git diff --check`: exit 0.

## Batch 4 verification (Phase 7 — Mobile Canvas, 2026-12-31)

- `cmd /c "build.bat out\batch4 PortPeek-batch4.exe"`: exit 0, **0 errors, 0 warnings** (`/W4`, Release x64, `/MT`, `/O1 /GL /Gy /LTCG`). Output: `out\batch4\PortPeek-batch4.exe` (**1,458,176 bytes**, SHA-256 `8E5258549ECCAD55CF37E268AD545EDA5ADA7F5AD33D5BB849B836DB280DC88F`, 0 extra shipped DLLs).
- Clean CMake VS 2022 Release build (`out\batch4-cmake`): exit 0 (`out\batch4-cmake\Release\PortPeek.exe`, **1,445,888 bytes**, SHA-256 `CC5F8EE8148EF92C2444BB4BBFE5045919B07DE6A272DEB9BAFAFB52115B21CA`).
- `cmd /c "run_tests.bat out\batch4-tests"`: exit 0 — **41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 = 547 automated checks, 0 failures**.
- `ctest --test-dir out\batch4-cmake -C Release --output-on-failure`: **6/6 passed** (`PortPeekRegression`, `PortPeekPhase2Tests`, `PortPeekPhase3Tests`, `PortPeekBatch3Tests`, `PortPeekBatch35Tests`, `PortPeekBatch4Tests`).
- Live WebView2 integration verifier (`out\batch4\PortPeek-batch4.exe --verify-batch4-canvas out\batch4`, WebView2 Evergreen `159.0.4402.78`, isolated loopback fixture `tests\canvas_fixture.html`, scoped temp profile & registry): **exit 0**:
  - iPhone 16 Portrait (Fit / 50% / 75% / 100%): `width=394, height=852, dpr=3.0, orientation="portrait-primary", maxTouchPoints=5, hasTouchStart=true` (CSS viewport invariant across every display scale!). Screenshot: `1179×2556 px` (`CF_DIB` + `PNG`, `121,902 bytes`).
  - Google Pixel 8 Portrait (Fit): `width=412, height=915, dpr=2.625, orientation="portrait-primary"`. Screenshot: `1082×2402 px`.
  - iPad Portrait (Fit): `width=820, height=1180, dpr=2.0, orientation="portrait-primary"`. Screenshot: `1640×2360 px`.
  - iPhone 16 Landscape (Fit): `width=852, height=394, dpr=3.0, orientation="landscape-primary"`. Screenshot: `2556×1179 px`.
- 13/13 screenshots saved and visually inspected under `out\batch4\screenshots\`. Fixed dropdown Z-order in verifier compositing and cleaned up `.host.tmp.png` temp files.
- Pending manual verification: interactive mouse corner clicks/text input/scroll at every scale, pasting clipboard screenshot into Paint, clean-VM missing WebView2 runtime flow, live HMR/reload against a running dev server, mixed-DPI multi-monitor dragging, and Narrator/NVDA accessibility traversal.

## Batch 3.5 verification (Process ID, Grouping, Polish & Reliability, 2026-12-31)

- `cmd /c "build.bat out\batch3.5 PortPeek-batch3.5.exe"`: exit 0, **0 errors, 0 warnings** (`/W4`, Release x64, `/MT`, `/O1 /GL /Gy /LTCG`). Output: `out\batch3.5\PortPeek-batch3.5.exe` (**1,294,848 bytes**, SHA-256 `E3C7E961EA9933F74CA5CE0B87627AF330956D0EAAB709B51DC29C9D42691252`).
- Clean CMake VS 2022 Release build (`out\batch3.5-cmake`): exit 0 (`out\batch3.5-cmake\Release\PortPeek.exe`, **1,280,000 bytes**, SHA-256 `872A11D0C59D1DB673184A105109BB1608239AC3FB0983A06BC2BF993F19CEF0`).
- `cmd /c "run_tests.bat out\batch3.5-tests"`: exit 0 — **41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 = 472 automated checks, 0 failures**.
- **CTest timeout fixed and verified (3 consecutive runs, 5/5 passed every time, 0 timeouts):**
  - Root cause: legacy Test #25 invoked `EpheLauncher::LaunchNewSession(cmdExe)` with `dwCreationFlags = 0`, so the spawned `cmd.exe` inherited the CTest stdout pipe and never exited (blocking CTest for 60 s after all assertions finished).
  - Fix: `EpheLauncher::LaunchNewSession` passes `DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP` (`src/app_discovery.cpp`), and Test #25 invokes `test_runner.exe --new-session` (self-exiting) instead of a persistent `cmd.exe`.
  - Run 1: **5/5 passed in 3.78 s** (`PortPeekRegression` 2.84 s, `Phase2` 0.50 s, `Phase3` 0.30 s, `Batch3` 0.05 s, `Batch35` 0.08 s).
  - Run 2: **5/5 passed in 2.45 s** (`PortPeekRegression` 1.49 s).
  - Run 3: **5/5 passed in 2.39 s** (`PortPeekRegression` 1.49 s).
- `tests\batch3_5_tests.cpp` (**51 checks, 0 failures**): Toolhelp snapshot fallback without setting `creationTime`, honest `Restricted process` / `Exited process` / `Unidentified endpoint` fallbacks (never duplicated `"Unknown process"`), `BuildStopPlan` refusal of snapshot-only identities, single vs shared SCM Windows service hosts, IPv4/IPv6 grouping preserving raw keys, distinct owners & PID reuse staying separate, owner-0 non-collapsing, missing/invalid PE metadata fallback, friendly-name precedence (alias > project > SCM > packaged app > PE > exe > fallback), weak protocol hints marked `(hint only)`, background search indexing (service names/publisher/PID/port/exe), `AnchorMode::Automatic` overflow taskbar alignment, `AnchorMode::FollowIcon`, `AnchorMode::RememberPosition` on negative-coord monitors, scoped registry persistence for `AnchorMode` and normalized coords, and live read-only desktop identification stats.
- Updated `tests\batch3_tests.cpp` Test #2 to set `req.mode = AnchorMode::FollowIcon` (matching the explicit Batch 3.5 mode split where `Automatic` aligns overflow invocations to the taskbar edge keeping horizontal X).
- Screenshot harness (`out\batch3.5\PortPeek-batch3.5.exe --render-batch3.5-screenshots out\batch3.5\screenshots`): exit 0, **13/13 PNG screenshots** visually inspected. Fixed fixture aggregate-init order, widened `SectionHeader` right-aligned count area (eliminated `"7 grou..."` truncation), dynamic `MetadataRow` label width (eliminated premature truncation in `ServiceDetails`), chevron indicators on expandable multi-binding rows, hidden redundant `HTTP status` on non-web Windows/restricted processes, and singular `"1 group · 4 bindings"` grammar.
- Pending / blocked in this session: `tests\phase3_flyout_smoke.ps1` could not run against `out\batch3.5\PortPeek-batch3.5.exe` because the user's running Batch 3 instance (`PID 58240`, `out\batch3-cmake\Release\PortPeek.exe`) owned the single-instance tray mutex (left untouched per `AGENTS.md`). Hardware vs Software Direct2D live cycle memory comparison is also pending until that tray instance is closed.

## Batch 3 verification (Phases 4–6, 2026-12-31)

- `cmd /c "build.bat out\batch3 PortPeek-batch3.exe"`: exit 0, **0 errors, 0 warnings** (`/W4`, Release x64, `/MT`, `/O1 /GL /Gy /LTCG`). Output: `out\batch3\PortPeek-batch3.exe` (**1,175,552 bytes**, SHA-256 `6E8E2DD7AB15AA2423A1FDC13485366F56FB8A9F93F2E00D4EBF4FB215F68F33`).
- `cmd /c "run_tests.bat out\batch3-tests"`: exit 0 — **41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 = 421 automated checks, 0 failures**.
- Clean CMake Release build (`out\batch3-cmake`): exit 0 (`out\batch3-cmake\Release\PortPeek.exe`, **1,160,192 bytes**, SHA-256 `53778FBBF38BDE945530CF7CC9EF37AB23890D710ED4C05F521FE8A104BDC65B`).
- CTest (`out\batch3-cmake`): `PortPeekPhase2Tests` passed (0.59 s), `PortPeekPhase3Tests` passed (0.33 s), `PortPeekBatch3Tests` passed (0.05 s). `PortPeekRegression` printed all 421 passing checks and timed out at 60 s waiting on a legacy child/handle after output completed (not yet root-caused in legacy Test #25 surrogate / Test #40 Radar subprocess).
- Live Win32 smoke test (`tests\phase3_flyout_smoke.ps1 -Executable out\batch3\PortPeek-batch3.exe`): **exit 0** after fixing rapid reopen/refresh close-timer re-arm in `TrayManager::BeginCloseFlyout()`. 11/11 open, Escape, reopen, F5, `WM_NULL` cycles passed.
- Screenshot harness (`out\batch3\PortPeek-batch3.exe --render-batch3-screenshots out\batch3\screenshots`): exit 0, **24/24 PNG screenshots** generated via production `BuildFlyoutScene` + `D2DRenderer::RenderToPng` + `DrawScene` pipeline. Visual review identified and resolved 8 polish defects (footer keycap alignment, offscreen D2D search text rendering, QR anti-aliasing grid lines, Toolchain Radar line-1 badge layout, pin icon proximity, opaque feedback toast, singular grammar, `NOMINMAX` warning).
- `tests\batch3_tests.cpp` covers: placement matrix (visible icon, overflow click, hotkey corner, negative coords, top/left/right/auto-hide edges, 100–200% DPI, icon rect validation, corner clearance, resize anchor stability), search & ranking (exact port, `:port`, structured filters `port:/pid:/process:/framework:/type:/protocol:/status:/transport:`, multi-token, alias, fuzzy, `>` command mode, 1,000-row <50 ms check), centralized action registry (web, UDP, database, loopback-only, missing identity, discovery error, destructive separation), PinStore persistence/corruption/port-reuse rejection, NavigationStack & Escape priority, elapsed-time interruptible animations & reduced motion, inline feedback fade/expiry, and WCAG AA contrast ratios.
- Pending manual verification: Narrator/NVDA live screen-reader traversal, real Windows 11 overflow popup click across mixed-DPI multi-monitor setups, Explorer restart mid-session, real Windows High Contrast & live system theme toggle while open, IME composition in search box, touchpad precision scroll, Phase 2 manual stop/notification/NSIS carry-over items.

## Phase 3 verification

- `run_tests.bat out\phase3-regression` passed all 41 legacy tests, 188 Phase 2 checks and 60 Phase 3 checks. The tests use a scoped registry and owned helper processes/sockets. Batch and CMake application builds use isolated directories.
- `tests/phase3_tests.cpp`: synthetic endpoint tuples and partial tables; same-port TCP/UDP and multiple owners; owner reuse and selection; framework/database inference; bounded INI/JSON/TOML parsing and alias scope; docs content, HTTP cache/expiry and certificate failure via controlled responses; coordinator delivery/coalescing/close cancellation; owned TCP and UDP v4/v6 sockets and production loopback HTTP with stale-owner/remote refusals; identity-checked elapsed process resource sampling.
- Clean CMake Release build in `out\phase3-final-cmake`; CTest passed all three targets (`PortPeekRegression`, `PortPeekPhase2Tests`, `PortPeekPhase3Tests`). They run from the repository root for the Phase 2 static source assertions. `portpeek_tests.exe --phase2`, `--phase3` and `--benchmark-phase3` are also available directly.
- `tests/phase3_flyout_smoke.ps1` drives the actual test-owned Win32 flyout. It checks startup visibility, Escape/reopen, F5, message responsiveness and cooperative exit; it does not exercise field labels, selection or screen readers. See the separate UI/analyzer measurements in `docs/PERFORMANCE.md`.
- The live fixture exercises plain HTTP, separate connection and response timings, credential-free request and non-following redirect. Certificate policy currently has deterministic adapter evidence only. No tunnel, installation, package download, or firewall configuration was used.

| Pending manual or extended coverage | Acceptance |
|---|---|
| Tray cache/loading/partial/error, F5, repeated clicks, mouse and keyboard focus | Visible prior state or loading immediately; no late effects after hide; no action retargets if PID/bind changes during selection. |
| Same-port different owners, IPv6 scoped/interface binding, denied and exited Windows targets | Distinct row/owner/key and accurate availability; stop and docs actions fail closed. |
| Light/dark, multiple monitors/DPI, large lists/labels, keyboard and screen reader | Clear focus and predictable scroll; accessible semantics are still constrained by the legacy renderer. |
| HTTPS, self-signed/wrong-name/expired cert, redirects/auth/truncation/slow fixtures and custom docs | No bypass or outbound follow; distinction between certificate/transport/request outcome; verified docs only. |
| Phone on same LAN, loopback/wildcard/IPv6/VPN/firewall; BrowserPicker and Canvas launch | Correct binding URL; loopback never receives a LAN QR; candidate is not described as reachable. |
| Phase 2 UI/notification/installer carry-over | Full stop confirmation, force, result, real balloon click/expiry, denied/protected/multi-owner review and cooperative NSIS installer upgrade/uninstall with preserved settings. NSIS unavailable locally. |

## 0. Phase 2 automated verification (actual results)

**Commands run locally (Windows x64, MSVC 14.44 / VS 2022 Build Tools 17.14.47; 2026-12-31):**

| Command | Result | Notes |
|---|---|---|
| `cmd /c run_tests.bat` | exit 0 | Builds `out\tests\test_runner.exe` (no process-kill, no `/MT` needed for tests) and runs 41 legacy tests + Phase 2 suite: **188 checks, 0 failures**. No compiler warnings in latest run after fixing `inet_addr` / unused helper. |
| `cmake -S . -B out\cmake -G "Visual Studio 17 2022" -A x64` then `cmake --build out\cmake --config Release` | exit 0 | Clean configure/build of `out\cmake\Release\PortPeek.exe` and `out\cmake\Release\portpeek_tests.exe`; matches batch source list/flags/libs. |
| `out\cmake\Release\portpeek_tests.exe` | exit 0 | Same 41 legacy + 188 Phase 2 checks, 0 failures; `tests/test_runner.cpp` `#undef NDEBUG` keeps legacy `assert()` active in Release. |
| `cmd /c "build.bat out\phase2 PortPeek-phase2.exe"` | exit 0 | Produces `out\phase2\PortPeek-phase2.exe` (775,680 bytes, SHA-256 `41C65DC44B449B49E41B5361356D260A059D1868E9CF577B03FD1706FB3DA30D`); root artifacts unchanged. |
| `cmd /c build_installer.bat` | exit 1 (environment) | `makensis.exe` is not installed on this machine; script reports clear missing-NSIS error. Installer compile/install/uninstall not verified. |

**Phase 2 suite structure (`tests/phase2_tests.cpp`, wired through `RunPhase2Tests()`):**

1. **Identity model** — `(pid, creationTime)` equality, reused PID mismatch, missing/unknown identity not stable, case-insensitive image/name comparison.
2. **Stop policy** — system/self/PortPeek-named/explorer protected refusals, missing creation time refusal, dedupe same-process multi-row merging listeners, other-listener PIDs preserved, generation-change does not refuse (fresh executor revalidates), human-readable impact preview (PID/port/other listener/no parent-child expansion/refused list/force warning).
3. **Executor matrix with deterministic `FakeProcessPlatform`** — graceful success + port release, graceful unsupported (no auto-force), explicit forced success, graceful timeout, identity mismatch no-op, access denied open/graceful/force, ownership changed at fresh check, port already released while process alive (`PortReleased`), port still occupied after exit (`PortStillOccupied`, not success), already exited (completed/no-op), forced timeout, cancellation before/during, per-target partial mixed batch, duplicate row merge, cancellation of remaining batch targets, open failure mapping.
4. **Notification policy** — possible-orphan wording (“inferred orphan heuristic”, “not a confirmed conflict”, no “Click to free port”), dedupe same identity/cooldown, new ID after cooldown/gap, missing identity not notifiable, unverified inference not notifiable, confirmed conflict wording; click decisions fresh/changed/reused-PID/gone/expired-still-present/expired-stale/missing identity with explanations.
5. **Build/installer/source static checks** — `build.bat`/`run_tests.bat`/`build_installer.bat`/`installer.nsi` contain no `taskkill`/`Stop-Process`, isolated `out\` paths present, cooperative `RequestPortPeekClose` present; CMake contains Canvas/Radar/core/platform sources, `version`, `MultiThreaded`; `process.cpp` has no tree-kill/`taskkill`/`runas`; `tray.cpp` has no `TerminateProcessByPid`/`m_lastNotifiedConflictPid`; `tunnel.cpp` has no tree-kill/`taskkill`.
6. **Live owned-helper integration (Win32 adapter)** — spawns `test_runner.exe --owned-graceful-helper <free loopback port>` (owned helper with hidden window + listener): inspects stable identity, graceful stop via `WM_CLOSE`, verifies exit + listener release. Spawns `--owned-nowindow-helper`: graceful returns `GracefulShutdownUnsupported` and process alive; wrong creation time in forced mode returns `IdentityMismatch` and no stop; explicit forced stop on verified identity succeeds with listener release. Helper handles/processes cleaned via owned handles only; never targets unrelated machine processes.

**Important limits of the automated evidence:** the legacy and Phase 2 tests do **not** compile or drive `src/tray.cpp` / the flyout UI, so confirmation/result view layout, keyboard/focus/DPI/screen-reader behavior, real Windows balloon clicks, shell notification lifetime, and real Windows permission-denied/protected targets are not automated. Installer/uninstaller compilation and lifecycle were not run. Config tests (#6/#35/#36) now use scoped `HKCU\Software\PortPeekTests\<pid>` keys and clean them up, so they no longer touch real user preference/Run values.

## 1. Existing coverage — what the 41 legacy cases establish (updated Phase 2 notes)

## 1. Existing coverage — what the 41 cases actually establish

`run_tests.bat:13–30` compiles `tests/test_runner.cpp`, core/service implementations and libraries, but **not `src/tray.cpp` or `src/main.cpp`**. It executes a console test binary. Many tests call production parsers/probes with fixtures, but the primary shell and operation wiring are not compiled into that target. Test #34 can complete vacuously if its loop has no rows. Earlier output showed a heading without its own PASS line.

| Cases | Area | Actual evidence and limits |
|---|---|---|
| 1 | Theme init | Calls `ThemeManager::Initialize`, reports OS dark preference. No rendering, theme change or contrast. |
| 2 | Process metadata | Reads own process name, PID, memory. No command-line identity assertion or foreign/protected process. |
| 3 | Framework heuristic | Known command/name strings -> labels. No live framework/container. |
| 4 | HTTP probe | Synthetic loopback response verifies status/header/title parsing. Happy path only. |
| 5 | Markdown summary | Synthetic rows output expected URLs/labels. No clipboard/escaping. |
| 6 | Config registry | Startup/hotkey setting round trip and restore attempt scoped to `HKCU\Software\PortPeekTests\<pid>` (Phase 2 test seam; no real user preferences touched). No OS startup/hotkey activation. |
| 7 | TCP enumeration | Sorted numeric port list; may omit actual bindings by design. No endpoint identity. |
| 8 | QR | Matrix exists/min size. Not independently decoded or scanned. |
| 9 | LAN URL | Formatted URL contains port. No adapter reachability. |
| 10 | Alias lookup | Loads/queries map without strong authoritative expected mapping for observed row. |
| 11–22 | Ephe manifests/discovery | Empty/missing/malformed/schema/URL filtering, valid/multiple/fallback/stale/aggregation/refresh fixtures. Synthetic files and one reachability socket; no live Ephe/browser. |
| 23–25 | Ephe executable/launch | Discovery agrees with availability (absence passes), bad path failure, surrogate process launch. Not a real Ephe integration. |
| 26 | Ephe lifecycle simulation | Manifest fixture end-to-end at data level, not collaboration or launch verification. |
| 27 | Port baseline | Final port inventory nonempty if baseline nonempty. Very weak invariant. |
| 28–30 | Ephe compatibility/URL security | Legacy fallback, unsafe example stripped, exact `hostUrl` query preserved. Representative URLs, not exhaustive parser security. |
| 31 | LAN selection | Nonempty non-APIPA IP and URL format. Test name does not prove filtering logic broadly. |
| 32 | Alias INI/JSON | Selected fixture values parsed. No precedence/workspace/live reload/error diagnostics. |
| 33 | Process identity seam | Legacy PID-edge-only test replaced: verifies `ProcessUtil::GetProcessIdentity(GetCurrentProcessId())` returns stable PID, non-zero creation time, non-empty name and that legacy bare-PID/tree termination helpers no longer exist. Live owned helper stop behavior is covered by Phase 2 suite case 6. |
| 34 | Probe suppression | Fixed vacuous case: creates a real loopback mock listener on port 39891, enumerates with `probeHttp=false`, asserts the listener row is present with own PID/creation time/non-empty listener endpoints and no probed title; does not count requests or run the 3-second timer. |
| 35 | Browser settings/discovery | Mode/path/name round trips (scoped registry) and print discovered browsers. No launch; list completeness not asserted. |
| 36 | Sound preference | Toggle and restore (scoped registry). No playback or success gating (gating covered by stop executor `AllSucceeded()` unit test, not UI sound path). |
| 37 | Orphan helper | Own parent PID nonzero; negative non-orphan sanity check. No positive/edge/misclassification fixture. |
| 38 | Swagger inference | Fixture root response gives `/docs` guess. Does not request or validate that endpoint. |
| 39 | Sparkline formatting | Synthetic latency history becomes bracketed text with `ms`. No sampling/timing/identity. |
| 40 | Radar smoke | Actual machine PATH yields some tools and audit string. Does not assert resolution precedence/version correctness. |
| 41 | Canvas geometry | State defaults/rotation/scale/topmost calculations. Does not open browser, attach HWND, emulate viewport, capture or close. |

## 2. Missing coverage before release confidence

- **Shell/UI:** tray click/overflow, anchoring, resize navigation, focus/outside dismiss, hotkeys, keyboard editing/selection, tabs/accessibility, DPI, themes and Explorer restart. None of the runner exercises `tray.cpp`.
- **Process safety (Phase 2 covered the deterministic policy/executor matrix and live owned single-process graceful/forced/identity-mismatch cases):** still missing live parent/child tree behavior (policy intentionally does not expand to parent/child), real Windows access-denied/protected live cases, multi-owner live port case, concurrent UI actions, UI result/focus/sound path. See Phase 2 section 0.
- **Tunnel lifecycle:** provider missing/exits/crash, URL bursts, stderr flooding, timeout/retry, stop/restart race, package installation consent and PortPeek exit. No end-to-end tests; never start public tunnels as default CI.
- **Canvas:** host unavailable, attach/lifecycle, isolated profile, viewport metrics/DPR/touch/UA, capture bounds/privacy, external close, resource/process cleanup. Geometry test is not enough.
- **Discovery/probing:** multi-bind same port/IPv4/IPv6/LAN/loopback, PID identity reuse, new scheme/TLS/redirect/docs validation, timeout/cancel/size bounds, probe count and history identity.
- **Build/distribution:** CMake parity, process-neutral build scripts, installer upgrade/uninstall/signing/manifest and single instance.
- **Performance/leaks:** no reproducible baseline or trend tests for idle CPU, handle/GDI/Direct2D counts, threads, working set, requests or startup.

## 3. Characterization tests before refactoring

Add tests around existing behavior that must stay stable, without blessing known defects:

1. **Legacy-to-new adapters:** representative TCP rows, aliases/defaults, classification, title parsing and Markdown export preserved while model/results gain provenance. Explicitly capture known limitations so they are not accidentally presented as new guarantees.
2. **Build graph:** a console target compiles domain/services without `tray.cpp`/Win32 windows. Record CMake/build differences before choosing authoritative build definition.
3. **Process metadata fixture:** normalize own-process and controlled-helper name/command line/memory/creation time; verify inaccessible fields become unknown, not guessed.
4. **Ephe manifest compatibility:** preserve #11–30 valid cases and unsafe URL rejection, with schema bounds and hostUrl safety extended.
5. **Configuration round trip:** current startup/hotkey/browser/sound keys and future typed settings migration; use isolated test key/cleanup rather than user settings where possible.
6. **Probe fixtures:** current #4/#38 plus malformed/oversized/slow/connection-refused/redirect/HTTPS fixtures defining desired behavior (not merely snapshotting current guesses).

Record expected behavior in tests and `docs/ISSUES.md`; do not write a passing test that asserts an unsafe notification kills a PID.

## 4. Unit tests (fast, deterministic, no desktop dependency)

- Identity construction/validation and `StaleTarget` logic; shared process/listener impact.
- Target selection per selection/search/pinned state and bulk stop de-duplication.
- Classification with observed vs inferred fields; binding/protocol/kind rules.
- Tray placement geometry on synthetic monitor rects, taskbars, DPI scales, overflow anchors and negative coordinates. This tests math, not actual shell integration.
- Search/filter/navigation state and focus restoration; selected key preservation/vanishing.
- Config/alias parsing with valid/invalid/oversized files, precedence and structured error reporting.
- HTTP response parser and probe policy: budgets, cancellation, bounds, redirects, TLS verification model, docs route verification and latency keyed by identity.
- PATH model: scope/order/canonicalization, missing tools, shim vs alternative install, unknown version; no execution.
- Typed operation results: success/partial/failure/denied/stale and feedback gating.
- Tunnel state machine and Canvas session policy using fake clocks/hosts; no actual provider/browser.

## 5. Integration tests (controlled Windows adapters)

- **TCP/process:** create owned loopback listeners on chosen ephemeral ports (include IPv4/IPv6 and duplicate owner cases where OS allows), snapshot, verify bindings; spawn/close helper and assert identity/generation/port transition. Never target system/other-user processes.
- **Process stop:** owned root spawns owned children, with modes: ignores graceful stop, creates grandchildren, exits before action, denies access or exits after confirmation. Assert only intended owned tree, partial outcomes, bounded time and released ports. Use synthetic fake adapter for PID reuse (a real PID changing between UI and action without acting on the new process).
- **Probe:** scripted local server for size/timeout/cancel/redirect/TLS, assert exact requests and no off-policy sidebar requests.
- **Tunnel supervisor:** owned fake CLI executable emits controlled stdout/stderr/exit/delay; assert URL readiness, continued drain, no orphan after stop/exit, restart races. Real provider test is opt-in, manual/controlled, never default CI; it exposes a local service publicly temporarily and requires explicit authorization.
- **Canvas host:** verify runtime capability, session identity, isolated profile, close/reopen/cancel. Browser behavior needs actual host test environments, likely opt-in due size/availability.
- **Config/files:** scoped temp files and test registry keys; corrupted/missing/read-only cases, migration preserves prior values.
- **Notifications:** test semantic target/action policy and callback state; actual balloon click/position is manual shell validation.

## 6. UI automation and accessibility feasibility

Custom Win32/Direct2D UI requires a deliberate UI Automation provider and deterministic test hooks; it is not free like native control accessibility. Feasible automated checks: view/scene model/DOM, placement math, logical row/action mapping, key event dispatch, accessible-name/state/action enumeration, screenshots at set DPI/theme (WARP/compositor virtual display if available) and contrast/overflow heuristics. Actual shell tray behavior, Explorer overflow, Windows DPI transitions, screen readers and real input are environment-dependent—preserve a manual matrix and record exact Windows/build/display config. Playwright/WebView is not a test platform for the primary native interface.

## 7. Manual verification matrix

| Area | Required scenario | Evidence to record |
|---|---|---|
| Tray/anchor | Visible icon, hidden overflow, bottom/top/side/auto-hide taskbar, nearest edge, open -> details -> back, resize during navigation, rapid real clicks, outside click, Explorer restart | Windows build, display layout/DPI, expected vs actual rect/anchor, no reopen/flicker |
| Multi-monitor | Primary/secondary/negative-coordinate monitors, mixed DPI, different taskbar edges, hotkey and second-instance activation | Popover stays on intended display/work area; focus behavior |
| DPI/text | 100/125/150/200%, large text, long QR/tunnel/path/URLs/localized-like labels | No clipped essential content/overlap; focus/accessible values accessible |
| Keyboard/a11y | Full search/edit/navigate/action/confirm/dismiss path, IME, high contrast, Narrator/NVDA | Focus order, announcements, visible focus and contrast |
| Themes | Windows light/dark toggle while open/closed, accent/high contrast, materials supported/unsupported | Readability, state clarity, fallback |
| Search/navigation | 0/1/2/20 services, filtered/no match, refresh while selected, vanish/pin/group/stale | Correct target and preserved selection; no wrong action |
| Port actions | Default/custom/ask browsers, missing path, copy/clipboard busy, VS Code/terminal unavailable, docs valid/invalid | Successful launch/copy feedback; failures actionable |
| Process controls (Phase 2 automated covered policy/fake matrix + owned single-helper live graceful/forced/identity mismatch; remaining manual) | Owned disposable servers only; UI confirmation/progress/result views and keyboard/focus/DPI; graceful/forced, one vs shared-owner, child tree (must not be expanded), denied, stale row/confirmation cancel, notification click, sound only on verified success | No unintended process stopped; per-target result and port release verified |
| Build/installer safety (Phase 2 manual pending) | Build/test while a benign PortPeek/helper instance runs (no kill); installer/upgrade/uninstall with running instance cooperative close + retry/cancel; uninstall preserves `HKCU\Software\PortPeek` settings; NSIS compile | No process killed by name; root artifacts untouched; isolated outputs contain current-source artifact; settings preserved |
| Sharing | No provider, installed provider, consent/fallback, timeout/no URL, start/stop/restart, PortPeek exit | Explicit exposure/target; URL only called ready after evidence; children gone |
| Canvas | Closed/running browser/runtime, attach fail, reload, hot reload, device/rotation/scale/DPR/touch/UA, capture background, external crash/close | Real target only; actual CSS metrics match tested contract; no desktop capture |
| LAN/QR | Loopback-only vs LAN bind, VPN/WSL/Docker/multiple adapters, phone same LAN, firewall block, network change | Honest eligibility/diagnosis; not merely QR pixel success |
| Radar/workspace/Ephe | DUPLICATE PATH fixtures, Store shim, no tools, aliases precedence/invalid/reload, Ephe absent/stale/live | Correct provenance/unknowns, no blocking/no stale launch |
| Lifecycle/resources | Startup/exit, second instance, runaway child, repeated open/close, long idle soak, crash/kill cleanup | Handle/GDI/thread/private memory trend and no leftover owned children |
| Distribution | Install/upgrade/uninstall/portable, startup path moved, SmartScreen/signature, x64/ARM if supported | Clean cleanup and accurate version/provenance |

Manual tests must use disposable servers/processes and never terminate unrelated applications. The last audit did not perform this matrix; statuses remain unverified until evidence is recorded against a version.

## Batch 5 automated evidence (2026-12-31)

- `run_tests.bat out\batch5-tests`: exit 0 — **652 checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 + 105 Batch 5).
- `ctest --test-dir out\batch5-cmake -C Release --output-on-failure`: **7/7 passed in 4.66 s** (`PortPeekRegression`, `PortPeekPhase2Tests`, `PortPeekPhase3Tests`, `PortPeekBatch3Tests`, `PortPeekBatch35Tests`, `PortPeekBatch4Tests`, `PortPeekBatch5Tests`).
- New `tests/batch5_tests.cpp` coverage (105 checks):
  - **LAN**: interface classification (Wi-Fi/Ethernet/VPN/WSL/Disconnected/Loopback), ranking excluding loopback/link-local/down, IPv4 & IPv6 loopback-only rejection + honest headline + framework guidance (only when recognized), wildcard & preferred interface selection, HTTPS certificate notice, `NetworkUnavailable` (no fake `127.0.0.1`), `InterfaceUnavailable`, RFC 3986 IPv6 bracketing/zone stripping, integer QR scaling & ≥4-module quiet zone.
  - **Tunnels**: endpoint eligibility (rejects UDP/DB/system/non-web/port 0), strict HTTPS URL validation (rejects HTTP, wrong domain, `@`, `?`, control chars, cross-provider), untrusted workspace-local exe rejection, incremental partial-chunk parser + >32 KiB bounded flood test + connection-established tracking, full state machine lifecycle (Unavailable → Ready → WaitingForUrl → timeout/Running/service-replaced), manual-only Localtunnel enforcement, missing `cloudflared` fails cleanly with zero silent `npx --yes` fallback.
  - **Radar**: Machine/User scope PATH normalization & duplicate detection, Store alias vs shim detection, probe safety rejecting Store stubs/workspace binaries/non-exe/traversal, missing tool visibility & sensitive-env-free audit Markdown.
  - **Aliases**: invalid port/empty label/missing workspace rejection, atomic save/reload/remove using isolated temp directories, workspace-over-user precedence (caught & fixed reload bug in `src/alias.cpp`), external modification conflict detection, `ManualEditRequired` refusal for commented INI files.
  - **Ephe & Browser**: strict `JsonObjectReader` manifest validation (malformed JSON, unsupported schemaVersion, non-Ephe app, remote URL), `DiscoverDetailed` status reporting (`MalformedManifest`, `UnsupportedProtocol`), `OpenUrlInBrowser` rejecting non-HTTP/HTTPS schemes and failing honestly on missing custom browser path.
- Visual verification: 20/20 fixture PNGs rendered & inspected in `out\batch5\screenshots\`. Live external tunnel reachability, physical phone LAN scan, live Ephe app check, and live tray-mutex smoke test (blocked by preserved user `PID 58240`) remain manual pending.

## Batch 5.5 corrective evidence (2026-12-31)

- `run_tests.bat out\batch5.5-tests`: exit 0 — **700 checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 + 153 Batch 5/5.5).
- `ctest --test-dir out\batch5.5-cmake -C Release --output-on-failure`: **7/7 passed in 10.79 s** (includes real `fake_tunnel_provider.exe` integration suite).
- Isolated `--qa-isolated` live runtime smoke test alongside preserved user `PID 58240`: `PRIV_MB=30.11`, `WS_MB=50.92`, `HANDLES=1089`, `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`.
- Screenshots: 11/11 PNGs rendered & inspected in `out\batch5.5\screenshots\`.

## Batch 6 verification (Phases 10 & 11, 2026-12-31)

- `run_tests.bat out\batch6-tests`: exit 0 — **771 checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 + 153 Batch 5/5.5 + 71 Batch 6).
- `ctest --test-dir out\batch6-cmake -C Release --output-on-failure`: **8/8 passed in 12.77 s** (`PortPeekRegression`, `PortPeekPhase2Tests`, `PortPeekPhase3Tests`, `PortPeekBatch3Tests`, `PortPeekBatch35Tests`, `PortPeekBatch4Tests`, `PortPeekBatch5Tests`, `PortPeekBatch6Tests`).
- New `tests/batch6_tests.cpp` coverage (71 checks): versioned `PreferencesV2` migration/validation/export/strict bounded JSON import (rejects oversized/invalid/secrets), Free Port Finder validation & boundary search near `65535` with fake bind checker, passive Port Watch baseline suppression/partial-snapshot ignore/cooldown/one-time auto-expiry/serialization, opt-in Dev History default-disabled/query stripping/20-entry & 7-day pruning (`PruneExpired` verified explicitly), Editor integration safe quoting & metachar rejection, Quick Share Details omission/non-web format, enhanced `>` command palette matching/ranking, and scoped registry round-trip/reset preserving AutoStart/pins/workspace aliases.
- Screenshots: **25/25 PNGs** rendered & visually inspected in `out\batch6\screenshots\` (`01-main-dark.png` through `25-reset-confirmation.png`). Visual review caught `GetDensityMetrics()` not wired into `BuildFlyoutScene()`, fixed in `src/ui/flyout_presenter.cpp`, rebuilt both EXEs, re-rendered, and confirmed `04-compact-density.png` tightened from `416×541` to `416×497`.
- Isolated `--qa-isolated` live runtime smoke test alongside preserved user `PID 58240` (prior to presenter-only compact-density edit; `tray.cpp` unchanged): `QA_PID=56212`, `PRIV_MB=38.77`, `WS_MB=67.57`, `HANDLES=1091`, `POSTED_CLOSE=True`, `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`.
- `git diff --check`: exit `0`.
- Pending manual verification: live `cloudflared`, physical phone LAN scan, live Ephe app, interactive custom shortcut conflict against another app's hotkey, live native JSON import/export dialog click-through, full non-QA tray mutex smoke after user `PID 58240` exits, Narrator/NVDA accessibility traversal, and mixed-DPI multi-monitor dragging.

## Batch 6.5 verification (Functional Completion & Production Wiring, 2027-01-01)

- `run_tests.bat out\batch6.5-tests`: exit 0 — **791 checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 + 153 Batch 5/5.5 + 91 Batch 6/6.5).
- `ctest --test-dir out\batch6.5-cmake -C Release --output-on-failure`: **8/8 passed in 11.11 s**.
- New Batch 6.5 regression checks (20 checks in `tests/batch6_tests.cpp`): `ValidateShortcutPair` duplicate/disabled rules, isolated test-owned hidden-HWND `RegisterHotKey` conflict & re-registration check (`Ctrl+Alt+Shift+F11`), `BuildGlobalCommands` reflecting custom Canvas shortcut, `AddExclusionRule` basename normalization/quote-stripping/duplicate rejection, `PortWatchManager` duplicate rejection + `suppressDelivery=true` coherent baseline + non-expiring one-time watches during quiet mode + simultaneous multi-event delivery, `DevHistoryStore` **100 identical sweeps → 1 write** + 300 s coalesce window + sensitive path/credential/token privacy test, and Dark/OLED/Light accent contrast checks.
- Screenshots: **15/15 PNGs** rendered & visually inspected in `out\batch6.5\screenshots\` (`01-free-port-editable.png` through `15-oled-compact.png`); fixed footer toast draw order so `05-watch-management.png` cleanly replaces footer labels with zero bleed.
- Isolated `--qa-isolated` live smoke + 10 s idle sample (prior to components-only toast-order edit): `QA_PID=59792`, `PRIV_MB=29.92→30.68`, `WS_MB=55.37→56.92`, `HANDLES=1091→1111`, `IDLE_10S_CPU_MS=125` (incl. 2 visible 5s sweeps), `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`.
- `git diff --check`: exit `0`.

## Batch 7 Release Candidate verification (2027-01-01)

- `run_tests.bat out\batch7-tests`: exit 0 — **791 checks, 0 failures**.
- `ctest --test-dir out\batch7-cmake -C Release --output-on-failure`: **8/8 passed in 9.72 s (100%)** against clean `-DPORTPEEK_ENABLE_DEV_TOOLS=OFF` CMake Release build.
- Production batch build `build.bat out\batch7-rc PortPeek.exe production`: exit 0 (**1,608,704 bytes = 1.534 MB**; dev/QA/screenshot harnesses stripped). 1 harmless `C4127` warning on `const bool qaIsolated = false` in `src/main.cpp:242`.
- NSIS 3.13 installer `build_installer.bat out\batch7-rc\PortPeek.exe out\release-candidate PortPeek-Setup.exe`: exit 0 (**739,452 bytes**; 0 errors, 0 warnings).
- Portable ZIP extraction test outside repository: `PortPeek.exe --canvas --empty` launched and exited cleanly (`CLOSED_WINS=3`, `CLEAN_EXIT=True`, `EXIT_CODE=0`).
- Live production Mobile Canvas hero capture: `out\batch7-rc\PortPeek.exe --canvas` rendered `tests\readme_demo_site.html` cleanly at `491×1090` (125% DPI) into `docs/assets/screenshots/mobile-canvas.png`.
- 120 s sustained soak (`out\batch7-dev\PortPeek-dev.exe --qa-isolated`, `QA_PID=50592`): Minute 1 `CPU=109.38 ms`, Minute 2 `CPU=62.50 ms`, `PRIV=39.57→39.57 MB` (0 growth), `H=1106→1106` (0 growth), `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`.
- Pending manual acceptance: see `out/release-candidate/MANUAL-VERIFICATION.md` (live installer/upgrade/uninstall in disposable VM/Sandbox, modal dialog click-through, non-QA tray balloon delivery, phone LAN QR scan, live `cloudflared`, Narrator/NVDA, High Contrast, mixed-DPI dragging).

## 8. Resource and benchmark test protocol

Use `docs/PERFORMANCE.md`. Automate repeated samples with process IDs limited to PortPeek and its owned children, report median/spread and environment, and use isolated fixtures. Probe count can be asserted with a counting local server (all methods/routes) rather than only inspecting UI titles. Leak checks compare after warm-up and repeated cycles to baseline, not a single reading. No acceptance budget is finalized until product owner approves baseline hardware/scenarios.

## 9. Exit criteria for releasing critical fixes

P0/P1 test claims require: failing regression reproduced under controlled conditions, fix verified, automated suite runs clean, manual matrix sign-off for affected Windows paths, and issue acceptance criteria met. If only a mock/fake path was tested, report that and leave end-to-end status unverified. Do not mark an issue Fixed from code review alone.
