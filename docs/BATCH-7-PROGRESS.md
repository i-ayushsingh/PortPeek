# PortPeek Batch 7 Progress — Final Production Readiness & Release Candidate

Scope: Phases 12 & 13 — Production audit, safety review, UX wording polish, dev/QA harness separation, linker hardening, NSIS 3.13 installer/uninstaller, 120 s sustained soak, full regression verification, polished `README.md` + `docs/README.md` + real screenshots, and local Release Candidate packaging under `out/release-candidate/`.
Result: **COMPLETE — Local unsigned Release Candidate `0.2.1` ready for manual user acceptance testing.**

## Milestones Completed

- **7A — Production audit:** Audited startup/shutdown, single-instance mutex, tray/Explorer recovery, discovery/identification, stop/tunnel/Canvas safety, settings/history, `installer.nsi`, `build.bat`, `CMakeLists.txt`, `SECURITY.md`, `res/resource.rc`, `third_party/`, and `README.md`.
- **7B — Safety & correctness:** Confirmed zero broad `taskkill`, mandatory `revalidateBeforeLaunch` in production `StartTunnel()`, Job Object containment, isolated same-exe `--canvas` child, privacy-safe coalesced history, and `SECURITY.md` updated from stale `1.0.x` to `0.2.1` RC.
- **7C — Sustained performance soak (120 s):** Verified `QA_PID=50592` (`out\batch7-dev\PortPeek-dev.exe --qa-isolated`):
  - `T0`: `PRIV=38.75 MB`, `WS=68.60 MB`, `H=1091`
  - Minute 1 (60 s): `CPU_MS=109.38 ms` (0.18% of 1 core), `PRIV=39.57 MB`, `WS=70.12 MB`, `H=1106`
  - Minute 2 (60 s): `CPU_MS=62.50 ms` (0.10% of 1 core), `PRIV=39.57→39.57 MB` (**0.00 MB growth**), `H=1106→1106` (**0 handle growth**), `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`.
  - *(Note: `ESC_SENT=0`, so Minute 2 ran while visible with active 5 s sweeps — even stricter than hidden idle!)*
- **7D — Visual & UX wording polish:**
  - Updated `WatchEventLabel`: `Notify when occupied`, `Notify when free`, `Notify when owner changes`.
  - Separated Port Watch row title (`TCP :4321 · Currently occupied`) from event/persistence subtitle (`Notify when free · Persistent`).
  - Replaced `"Passive snapshot driven"` with `"Uses regular refresh cycle"` / `"Notifications may be delayed until the next refresh and never terminate processes."`
  - Simplified Service Details `Evidence` labels (`Windows process list`, `Windows service list`, `Executable metadata`).
  - Updated `res/resource.rc` `FileDescription` to `"PortPeek - Native Localhost Service Inspector"` (version `0.2.1.0` unchanged).
- **7E — Build reproducibility & dev/QA separation:**
  - Gated all `--render-*-screenshots`, `--verify-batch4-canvas`, `--diag-batch4.5`, and `--qa-isolated` hooks behind `PORTPEEK_ENABLE_DEV_TOOLS`.
  - Distributed production build (`build.bat out\batch7-rc PortPeek.exe production` and CMake `-DPORTPEEK_ENABLE_DEV_TOOLS=OFF`) strips `screenshot_harness.cpp` and `canvas_verify.cpp` (**−181 KB** binary reduction!).
  - Added `/DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA` linker protections in both `build.bat` and `CMakeLists.txt`.
  - Created `THIRD-PARTY-NOTICES.txt` covering Microsoft WebView2 SDK (BSD 3-Clause) and Nayuki `qrcodegen` (MIT).
- **7F — NSIS 3.13 installer & uninstaller:**
  - Installed verified official NSIS 3.13 via `winget`.
  - Upgraded `installer.nsi` with `VIProductVersion 0.2.1.0`, `THIRD-PARTY-NOTICES.txt`, custom uninstaller checkbox (`"Also remove PortPeek settings and local application data"`, **unchecked by default**), `IShellLinkW` shortcut target ownership check before deletion, install-path-scoped Run-key removal, non-recursive `RMDir "$INSTDIR"`, and cooperative `WM_CLOSE` shutdown with Retry/Cancel (zero `taskkill`).
- **7G — Installation lifecycle:** Installer compiled cleanly (`0 errors, 0 warnings`) and portable ZIP extracted & verified outside repo (`EXIT_CODE=0`). Live install/upgrade/uninstall lifecycle against the host desktop was intentionally **not** run to avoid affecting the user's running instance (`PID 58240`) and real `HKCU\Software\PortPeek` settings; documented honestly in `out/release-candidate/MANUAL-VERIFICATION.md` for a disposable VM/Sandbox or user acceptance run.
- **7H — Regression verification:**
  - `run_tests.bat out\batch7-tests`: **791/791 passed, 0 failures**.
  - `ctest --test-dir out\batch7-cmake -C Release --output-on-failure`: **8/8 passed in 9.72 s (100%)**.
  - `git diff --check`: exit `0`.
- **7I — README & docs:**
  - Rewrote root `README.md` with honest specs, concise sections, and 8 clean screenshots in `docs/assets/screenshots/` (including a **real live production `PortPeek.exe --canvas`** screenshot rendering the responsive `Fieldnotes` demo page!).
  - Added `docs/README.md` engineering index.
- **7J — Final Release Candidate artifacts (`out/release-candidate/`):**
  - `PortPeek.exe` — **1,608,704 bytes (1.534 MB)**, SHA-256 `013F8382449056022F50DA352ADC1F85A6C792D0B47BEA6A045D78CFC18647FF`
  - `PortPeek-Setup.exe` — **739,452 bytes (722.1 KB)**, SHA-256 `024D0B79505785ED92593D919CF0C9C21F682ADEDC0B82A71D8C18279DE6C415`
  - `PortPeek-Portable-x64.zip` — **815,066 bytes (796.0 KB)**, SHA-256 `A0EEA165FD2E337A04E0D9E6970E0DE2249007E47D71F704C065AC5B8B8CBDAD`
  - `RELEASE-NOTES.md`, `MANUAL-VERIFICATION.md`, `SHA256SUMS.txt`
  - Signing status: **unsigned** (no code-signing certificate configured).
  - Public version: **`0.2.1.0`** (unchanged).
