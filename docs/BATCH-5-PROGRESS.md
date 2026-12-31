# PortPeek Batch 5 Progress

Scope: Phase 8 (LAN sharing, QR codes, public tunnels) + Phase 9 (existing developer tools overhaul).
Baseline: Batch 4.5 accepted — 547 automated checks, CTest 6/6, `out\batch4.5\PortPeek-batch4.5.exe` (1,489,920 bytes).
Result: **COMPLETE (automated + fixture visual verified; live physical-phone LAN, real public tunnel reachability, and live Ephe/tray-mutex smoke checks remain manual pending items).**

## Milestones

| ID | Milestone | Status | Notes |
|---|---|---|---|
| 5A | Existing implementation audit and baseline | Done | Audited `lan`, `tunnel`, `radar`, `alias`, `alias_store`, `app_discovery`, `qrcode`, `config`, `ports`, `tray_discovery`, `flyout_presenter`, `tray`. |
| 5B | LAN sharing engine and QR workflow | Done | Added pure `src/core/lan_policy.{h,cpp}`, upgraded `src/lan.{h,cpp}` (`GetAdaptersAddresses(AF_UNSPEC)`, no fake `127.0.0.1` fallback), crisp integer-scaled QR in `src/ui/components.cpp`, multi-interface selector + loopback guidance + HTTPS notice in `flyout_presenter.cpp` / `tray.cpp`. |
| 5C | Public tunnel lifecycle | Done | Added pure `src/core/tunnel_policy.{h,cpp}` (state machine, strict URL validation, untrusted-workspace exe check, bounded partial-chunk parser, eligibility), overhauled `src/tunnel.{h,cpp}` (kill-on-close Job Object, owned handles, NO auto `npx --yes`, NO silent Cloudflare→Localtunnel fallback, NO auto clipboard copy, endpoint replacement monitor), consent/starting/running/stopped/failed UI + compact active-tunnel indicator in main flyout. |
| 5D | Toolchain Radar | Done | Upgraded `src/radar.{h,cpp}` to inspect Machine/User/Process PATH, expand env vars, classify duplicates/missing/Store aliases/shims/multiple installs separately (multiple installs ≠ automatic conflict), keep missing tools visible, metadata-first passive versioning, provenance-checked CLI probe safety, emoji-free Markdown audit omitting sensitive env vars. |
| 5E | Workspace and port aliases | Done | Upgraded `src/alias.{h,cpp}` with atomic temp-file-and-replace persistence, external modification conflict detection, `ManualEditRequired` refusal for commented INI/invalid JSON, workspace reload fix after save, scope/diagnostic/reload/open-location/remove UI separating Active aliases from Built-in examples. |
| 5F | Ephe integration | Done | Hardened `src/app_discovery.{h,cpp}` with strict `JsonObjectReader` parsing, `EpheDiscoveryReport` (`NotInstalled`, `InstalledInactive`, `Active`, `StaleOnly`, `MalformedManifest`, `UnsupportedProtocol`), bounded loopback HTTP identity probe helper, thread-safe `AppDiscoveryManager`; did not modify separate Ephe repo. |
| 5G | Browser preferences and dev tool consistency | Done | `OpenUrlInBrowser()` validates HTTP/HTTPS schemes and fails honestly when a configured custom browser path is missing (no silent fallback); `AlwaysAsk`/custom/default applied consistently across Open service, Open API docs, Open with, Ephe sessions, and tunnel public URL; failure feedback surfaced via `ShowFeedback`. |
| 5H | Performance, regression and runtime verification | Done | 105 new Batch 5 checks (**652 total checks, 0 failures**); CTest **7/7 passed in 4.66 s**; 20/20 screenshots generated & inspected (4 pixel defects fixed and re-verified); batch & CMake Release builds 0 errors/0 warnings; `git diff --check` exit 0; all 8 prior executables preserved intact. |

## Artifacts

- Batch Release EXE: `out\batch5\PortPeek-batch5.exe` — **1,556,480 bytes (1.484 MB)**, SHA-256 `BCADF9195C25DD0901D277BDDD2DB08345229F1B8CD15CAF84B96581504A7177`
- CMake Release EXE: `out\batch5-cmake\Release\PortPeek.exe` — **1,543,168 bytes (1.472 MB)**, SHA-256 `46DA897AF1647828003E3B2456F42BAC9CA5ABAB8401B9EF143CD25BF27590C7`
- Screenshots (20 PNGs, fixture-based): `out\batch5\screenshots\01-lan-ready.png` through `20-light-theme.png`

## Verification Summary

- `run_tests.bat out\batch5-tests`: exit 0 — **652 checks, 0 failures** (41 legacy + 188 Phase 2 + 60 Phase 3 + 132 Batch 3 + 51 Batch 3.5 + 75 Batch 4 + 105 Batch 5).
- `ctest --test-dir out\batch5-cmake -C Release --output-on-failure`: **7/7 passed in 4.66 s**.
- `--benchmark-phase3`: 70 live endpoints (`16/10/34/20`), cold `29.81 ms`, warm median `21.87 ms` / p95 `26.36 ms`, hidden idle CPU `0 ms`, HTTP probes `0`, post-refresh private memory `4.01 MB`, `156` handles, `5` threads.
- `git diff --check`: exit 0.

## Remaining Limitations & Manual Verification Pending

- **Live external tunnel reachability**: Automated tests intentionally use deterministic state-machine/parser checks and missing-binary rejection (never starting real public tunnels or exposing user services). Opt-in manual test with installed `cloudflared` remains pending.
- **Physical mobile device LAN scan**: Real phone scanning over Wi-Fi / firewall / VPN / IPv6 requires manual verification.
- **Running tray mutex blocker**: Existing user process `PID 58240` (`out\batch3-cmake\Release\PortPeek.exe`) holds the single-instance tray mutex and was preserved untouched per `AGENTS.md`, so live tray-mutex smoke testing and repeated isolated `--canvas` parent memory soak against a newly launched tray instance remain pending.
- **Live Ephe integration**: Tested against controlled temporary JSON fixtures; testing against a real installed Ephe instance remains opt-in manual.
