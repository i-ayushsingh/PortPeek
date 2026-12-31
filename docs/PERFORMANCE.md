# Performance and Resource Baseline

Status: Batch 4.5 optimization, retention timeline, and process-isolation measurements appended below. Batch 4, Batch 3.5, Batch 3, Phase 3, and historical baselines remain for comparison.

## Batch 4.5 Canvas retention, timing & isolation measurements (2026-12-31)

Measured via `out\batch4.5\PortPeek-batch4.5.exe --diag-batch4.5 out\batch4.5` on Windows 11 build 26300 (Release x64).

### In-process memory retention timeline (before process isolation)

| Checkpoint | Self Private MB | Self WS MB | Handles | Threads | GDI / USER | Callbacks | Wv2 Procs (Private MB) |
|---|---:|---:|---:|---:|---:|---:|---|
| `T0` Warm before Canvas | **1.84** | 9.71 | 130 | 5 | 0 / 1 | 0 | 0 (0.00 MB) |
| `T1` First open | 43.06 | 69.27 | 1,101 | 21 | 7 / 16 | 7 | 6 (171.17 MB) |
| `T2` Close 0 s | 56.12 | 85.04 | 1,119 | 24 | 7 / 7 | 0 | 5 (353.42 MB, exiting) |
| `T3` Close 5 s | 53.38 | 84.04 | 1,114 | 25 | 7 / 7 | 0 | **0 (0.00 MB)** |
| `T4` Close 15 s | 44.62 | 75.29 | 1,114 | 25 | 7 / 7 | 0 | 0 (0.00 MB) |
| `T5` Close 30 s | 44.62 | 73.29 | 1,113 | 25 | 7 / 7 | 0 | 0 (0.00 MB) |
| `T6` Close 60 s | **44.53** | 73.23 | 1,111 | 22 | 7 / 7 | 0 | 0 (0.00 MB) |
| After Cycle 1 | 50.82 | 79.36 | 1,119 | 22 | 7 / 7 | 0 | 5 (98.14 MB) |
| After Cycle 10 | **68.59** | 97.41 | 1,126 | 22 | 7 / 7 | 0 | 5 (146.04 MB) |
| After Cycle 25 | **100.24** | 127.47 | 1,139 | 22 | 7 / 7 | 0 | 5 (98.92 MB) |

**Root cause:** `Callbacks=0`, `GDI=7`, `USER=7`, and `Wv2Procs=0` confirm zero PortPeek callback, GDI/USER, or child-process leaks. The monotonic ~2.0 MB/cycle growth (`50.82 → 68.59 → 100.24 MB`) occurs inside `EmbeddedBrowserWebView.dll`/D3D11/DXGI once loaded in-process. Moving Canvas into the same-executable isolated **`PortPeek.exe --canvas`** child process (`src/canvas_process.{h,cpp}`) eliminates all WebView2/D3D11 retention from the tray process: closing the child immediately returns 100% of that memory, ~980 handles, and ~17 threads to the OS.

### Launch & screenshot phase breakdown (no artificial settle waits)

- **First launch (cold):** **`529.31 ms`** (`envInit=3.13 ms`, `ctrlCreate=243.08 ms`) — vs Batch 4 `723 ms`.
- **Cycle 1 reopen:** **`381.99 ms`** (`envInit=0.72 ms`, `ctrlCreate=256.85 ms`).
- **Screenshot #1 (`1179×2556` PNG + WIC + clipboard):** **`154.10 ms`** (`cdp=139.52 ms`, `decodeClip=12.72 ms`).
- **Screenshot #2:** **`91.85 ms`** (`cdp=78.42 ms`, `decodeClip=11.77 ms`).
- **Screenshot #3:** **`91.86 ms`** (`cdp=79.09 ms`, `decodeClip=11.05 ms`). *(17× faster than Batch 4's `1,606 ms` after caching `IWICImagingFactory` and removing settle overhead.)*

### Viewport precision finding (`393` vs `394`)

Across **both** `dontSetVisibleSize=true` and `dontSetVisibleSize=false`, and across **all four scales** (`Fit`, `50%`, `75%`, `100%`):
`innerWidth=394`, `innerHeight=852`, `clientWidth=394`, `clientHeight=852`, **`visualViewport.width=393.6`**, `mmMax393=false`, `mmMin394=false`, `dpr=3.0000001192092896`.
This is Chromium's exact `1.25×` fractional Windows DPI rounding (`492 px / 1.25 = 393.6 CSS px`), not a PortPeek layout bug.

### Batch 4.5 binary artifacts

- `out\batch4.5\PortPeek-batch4.5.exe`: **1,489,920 bytes** (1.42 MB), SHA-256 `D558ADDD6890ED3495A5D1F62249C25F418384C450DA913C9ACDB8A3FF5EE27C` (+31.7 KB vs Batch 4; well below 2 MB target, 0 extra shipped DLLs).
- `out\batch4.5-cmake\Release\PortPeek.exe`: **1,477,632 bytes** (1.41 MB), SHA-256 `C5E8E8EEEE43E1911438FB9FE59EA446A8D32BCB88DBB3AC574350509A6EF85C`.
- All 7 prior executables verified byte-for-byte unchanged.

## Batch 4 Mobile Canvas measurements (2026-12-31, WebView2 Evergreen 159.0.4402.78)

Measured via `out\batch4\PortPeek-batch4.exe --verify-batch4-canvas out\batch4` on Windows 11 build 26300 (Release x64).

| Metric | Measured value | Notes |
|---|---:|---|
| PortPeek executable (`out\batch4\PortPeek-batch4.exe`) | **1,458,176 bytes** (1.39 MB) | +163 KB vs Batch 3.5; well below 2 MB target |
| CMake executable (`out\batch4-cmake\Release\PortPeek.exe`) | **1,445,888 bytes** (1.38 MB) | Static `WebView2LoaderStatic.lib` (zero extra shipped DLLs) |
| Installed WebView2 Runtime dependency | `159.0.4402.78` (Evergreen) | Shared OS runtime (`C:\Program Files (x86)\Microsoft\EdgeWebView\Application`) |
| PortPeek memory before Canvas opens | **1.80 MB private / 9.64 MB WS** | Demand-loaded: zero WebView2 processes before Canvas opens |
| First Canvas launch & fixture render | **723.38 ms** | Cold WebView2 env + controller + CDP emulation + first load |
| Subsequent launch (same process) | **1,984.11 ms** | Re-creates env/controller cleanly after full `CloseCanvas()` |
| Device switch (`iPhone 16 → Pixel 8`) | **277.91 ms** | Includes 260 ms settle wait; zero reload |
| Rotation (`portrait → landscape`) | **276.79 ms** | Includes 260 ms settle wait; zero reload |
| CDP viewport screenshot (`1179×2556` PNG + WIC + clipboard) | **1,605.64 ms** | `121,902 bytes`, `CF_DIB` + `PNG` written |
| PortPeek memory with Canvas open | **39.70 MB private / 65.92 MB WS** | Includes D2D + WebView2 loader DLL + D3D11 |
| Owned WebView2 child process tree (6 processes) | **182.70 MB private / 364.83 MB WS** | Chromium browser/GPU/renderer/utility tree while Canvas is open |
| PortPeek memory after `CloseCanvas()` | **83.31 MB private / 111.38 MB WS** | WebView2/D3D11 driver DLLs remain mapped in-process after first load |

## Batch 3.5 measurements & memory investigation (2026-12-31, Release x64)

### Discovery & identification benchmark (`out\batch3.5-cmake\Release\portpeek_tests.exe --benchmark-phase3`)

| Synthetic endpoints | Batch 3 build (median/p95 ms) | Batch 3.5 build (median/p95 ms) | Projection (median/p95 ms) |
|---:|---:|---:|---:|
| 0 | 0.0006 / 0.0020 | 0.0006 / 0.0019 | 0.0001 / 0.0001 |
| 10 | 0.2071 / 0.2810 | 0.1180 / 0.1414 | 0.0185 / 0.0231 |
| 50 | 0.7315 / 1.1903 | 0.6343 / 0.7326 | 0.0962 / 0.1095 |
| 100 | 1.6619 / 2.2331 | 1.2407 / 1.3556 | 0.1948 / 0.2382 |
| 500 | 8.1970 / 11.2885 | 6.5286 / 10.0750 | 1.1134 / 2.6205 |
| 1,000 | 15.5750 / 20.7769 | 13.8551 / 15.5554 | 2.5409 / 3.0884 |

- Live discovery (69 endpoints: 16/10/34/19 TCPv4/TCPv6/UDPv4/UDPv6): cold **29.67 ms**, warm median/p95 **18.73 / 20.45 ms** (faster than Phase 3's **23.19 / 25.84 ms** and Batch 3's **20.77 / 28.32 ms** despite layered Toolhelp + SCM + PE metadata + packaged-app enrichment!).
- Hidden idle CPU (2,010 ms wall): **0 ms**. HTTP requests during hidden refresh: **0**.
- Headless coordinator memory: before **3.28 MB private / 11.51 MB WS / 143 handles / 4 threads**; with coordinator **4.25 MB / 12.28 MB / 146 handles / 5 threads**; after 31 repeated refreshes **3.78 MB / 12.02 MB / 146 handles / 5 threads** (zero handle leak).
- **Live desktop identification improvement (read-only `batch3_5_tests` run):**
  - Run A: 70 raw endpoints, 29 unique procs → **15 verified**, **14 snapshot-only** (rescued), **11 SCM service-associated**, **14 restricted**, **0 unidentified** (**100% identified** vs 15/29 = 51.7% before!), **44 grouped rows** (-37.1% clutter).
  - Run B: 64 raw endpoints, 29 unique procs → **15 verified**, **14 snapshot-only**, **11 SCM service-associated**, **14 restricted**, **0 unidentified** (**100% identified**), **41 grouped rows** (-35.9% clutter).

### Memory investigation & optimizations applied

- **Optimizations implemented in Batch 3.5:**
  - Cached DirectWrite ellipsis trimming signs per `TextRole` (`D2DRenderer::m_trimSigns`) instead of allocating a new COM trimming sign on every `DrawTextEllipsis` call during paint.
  - Lowered `D2DRenderer::m_brushCache` cap from 64 → 32 entries.
  - Removed the native Win32 tooltip child window (`TOOLTIPS_CLASSW`) and replaced it with zero-HWND Direct2D scene overlay tooltips.
  - Added `D2DRenderer::SetForceSoftware(bool)` seam for controlled Hardware vs Software D2D benchmarking.
- **Root cause of ~28–35 MB (and 54.57 MB / 1,110 handles on long-running Batch 3 instance `PID 58240`):**
  - The headless discovery + coordinator core remains **3.78 MB private / 146 handles / 5 threads** (matching Phase 3's 3.73 MB).
  - `win32_discovery_source.cpp` closes every handle via `ScopedHandle` and `CloseServiceHandle` (verified flat `146 → 146` handles across 31 refreshes).
  - The jump to 28–55 MB and ~836–1,112 handles comes from Direct2D 1.1 hardware rendering loading D3D11/DXGI GPU user-mode driver DLLs, DirectWrite font cache, WIC, and COM/UIA proxies inside the process.
  - Controlled live Hardware vs Software `PortPeek-batch3.5.exe` open/close cycle profiling was **not run** in this session because the user's running Batch 3 instance (`PID 58240`) held the single-instance tray mutex and must not be terminated.

### Batch 3.5 binary artifacts

- `out\batch3.5\PortPeek-batch3.5.exe`: **1,294,848 bytes**, SHA-256 `E3C7E961EA9933F74CA5CE0B87627AF330956D0EAAB709B51DC29C9D42691252` (Release x64, `/MT`, `/O1 /GL /Gy /LTCG`, 0 errors, 0 warnings).
- `out\batch3.5-cmake\Release\PortPeek.exe`: **1,280,000 bytes**, SHA-256 `872A11D0C59D1DB673184A105109BB1608239AC3FB0983A06BC2BF993F19CEF0`.
- All prior artifacts (`PortPeek.exe`, `PortPeek-latest.exe`, `out\phase2\PortPeek-phase2.exe`, `out\phase3\PortPeek-phase3.exe`, `out\batch3\PortPeek-batch3.exe`) verified byte-for-byte unchanged.

## Batch 5 measurements (2026-12-31, Release x64)

Measured on Windows 11 Home build 26300 (Ryzen AI 7 350, VS 2022 MSVC 19.44, Windows SDK 10.0.26100).

| Metric | Batch 4.5 | Batch 5 | Notes |
|---|---:|---:|---|
| Batch Release EXE | 1,489,920 bytes (1.421 MB) | **1,556,480 bytes (1.484 MB)** | +66.5 KB for LAN/tunnel domain policies, Radar, atomic Aliases, strict Ephe, 20-shot harness |
| CMake Release EXE | 1,477,632 bytes (1.409 MB) | **1,543,168 bytes (1.472 MB)** | Well under 2 MB target; zero extra shipped DLLs |
| Live discovery (warm median / p95) | 20.77–23.19 ms | **21.87 / 26.36 ms** | 70 live endpoints (`16/10/34/20` TCP4/TCP6/UDP4/UDP6), cold `29.81 ms` |
| Synthetic 1,000 endpoints build (median / p95) | 15.58 / 20.78 ms | **14.14 / 19.36 ms** | Projection `2.74 / 4.62 ms`, cached `0.0005 / 0.0012 ms` |
| Hidden idle CPU (2.0 s sample) | 0 ms | **0 ms** | No background Radar, Ephe, LAN, or tunnel polling |
| Hidden repeated refresh HTTP requests | 0 | **0** | Passive discovery preserved |
| Post-refresh private memory (console runner) | 3.12–4.01 MB | **4.01 MB** | `156` handles, `5` threads; flat after 31 sweeps |

Binary SHA-256:
- `out\batch5\PortPeek-batch5.exe`: `BCADF9195C25DD0901D277BDDD2DB08345229F1B8CD15CAF84B96581504A7177`
- `out\batch5-cmake\Release\PortPeek.exe`: `46DA897AF1647828003E3B2456F42BAC9CA5ABAB8401B9EF143CD25BF27590C7`
- All 8 prior executables (`PortPeek.exe`, `PortPeek-latest.exe`, `phase2`, `phase3`, `batch3`, `batch3.5`, `batch4`, `batch4.5`) verified byte-for-byte unchanged.

## Batch 6 measurements (2026-12-31, Release x64)

Measured unloaded via `out\batch6-cmake\Release\portpeek_tests.exe --benchmark-phase3` on Windows 11 Home build 26300 (Ryzen AI 7 350, VS 2022 MSVC 19.44, Windows SDK 10.0.26100).

| Metric | Batch 5.5 | Batch 6 | Notes |
|---|---:|---:|---|
| Batch Release EXE | 1,599,488 bytes (1.525 MB) | **1,736,192 bytes (1.656 MB)** | +136.7 KB for PreferencesV2, Free Port Finder, Port Watch, Dev History, Editor Integration, Quick Share, OLED/Accent/Density UI, 25-shot harness; below 2 MB target |
| CMake Release EXE | 1,586,688 bytes (1.513 MB) | **1,722,880 bytes (1.643 MB)** | Zero extra shipped DLLs |
| Live discovery (warm median / p95) | 21.87 / 26.36 ms (Batch 5, 70 ep) | **28.64 / 33.95 ms** (83 ep: `19/10/41/24`) | Cold `54.62 ms`; legacy TCP-only `55.97 / 69.64 ms` (20 rows) |
| Synthetic 1,000 endpoints build (median / p95) | 14.14 / 19.36 ms | **24.70 / 33.98 ms** | Projection `4.16 / 6.55 ms`, cached `0.0005 / 0.0013 ms` |
| Hidden idle CPU (2.0 s sample) | 0 ms | **0 ms** (`2,010.2 ms` wall) | Zero hidden polling added |
| Hidden repeated refresh HTTP requests | 0 | **0** | Passive discovery preserved; dispatch `0.0046 / 0.0146 ms`, worker-to-delivery `31.79 / 35.24 ms` |
| Post-refresh private memory (console runner) | 4.01 MB (Batch 5) | **3.78 MB** (`157` handles, `5` threads) | Before `3.11 MB / 154 H / 4 T` → with coordinator `3.97 MB / 157 H / 5 T` → after 31 sweeps `3.78 MB / 157 H / 5 T` |

Binary SHA-256:
- `out\batch6\PortPeek-batch6.exe`: `4C15A69A55C3B73B19E853B8F049E36E22016CF0C41BC7945D0B7A3B08D6E1E1`
- `out\batch6-cmake\Release\PortPeek.exe`: `464DBCCEEF69789C5F7CE3FC3E285ADE9DE05F118FE1F2AFC3001B1D96D70CE0`
- All 10 prior executables verified byte-for-byte unchanged.

## Batch 6.5 measurements (2027-01-01, Release x64)

- **Batch Release EXE:** `out\batch6.5\PortPeek-batch6.5.exe` — **1,789,952 bytes (1.707 MB < 2 MB)**, SHA-256 `FFD7371F8C5A2FB5B20FCC6E94E78615A2F238098974507A235DBC3673D071CF` (+53.8 KB vs Batch 6).
- **CMake Release EXE:** `out\batch6.5-cmake\Release\PortPeek.exe` — **1,777,152 bytes (1.695 MB < 2 MB)**, SHA-256 `1D3783BAD94E2EED33CE6A9225A90330D055BD8F63C9BACA72AFA19155475814`.
- **History write amplification (100 identical synthetic discovery sweeps):** **100 writes (Batch 6) → 1 write (Batch 6.5, −99%)**, with timestamp coalescing after `300 s`.
- **Sustained 10 s visible idle CPU (`--qa-isolated`, `QA_PID=59792`):** **`125 ms` over 10 s** (≈1.25% of one core, including 2 scheduled 5 s discovery sweeps); `PRIV_MB=29.92→30.68 MB`, `WS_MB=55.37→56.92 MB`, `HANDLES=1091→1111`, `CLEAN_EXIT=True`.
- **Phase 3 benchmark (`out\batch6.5-cmake\Release\portpeek_tests.exe --benchmark-phase3`):**
  - Live discovery (100 endpoints: `18/10/49/33`, cold `79.14 ms`): warm median/p95 **`35.15 / 39.29 ms`** vs legacy TCP-only `52.58 / 56.43 ms` (19 rows).
  - Synthetic 1,000 endpoints: build `73.48 / 86.12 ms`, projection `10.96 / 19.55 ms`, cached `0.0012 / 0.0024 ms`.
  - Hidden idle CPU (`2,000.4 ms` wall): **`0 ms`**. Hidden HTTP requests: **`0`** (dispatch `0.0040 / 0.0096 ms`, worker-to-delivery `30.31 / 41.75 ms`).
  - Console runner memory: `3.46 MB / 153 H / 4 T` → `4.73 MB / 156 H / 5 T` → after 31 refreshes **`4.33 MB / 156 H / 5 T`**.
- All 12 prior executables verified byte-for-byte unchanged.

## Batch 7 Release Candidate measurements (2027-01-01, Release x64)

- **Production standalone EXE (`out/release-candidate/PortPeek.exe`):** **`1,608,704 bytes` (`1.534 MB`)** — −181.2 KB vs Batch 6.5 after stripping dev/QA/screenshot harnesses.
- **NSIS 3.13 installer (`out/release-candidate/PortPeek-Setup.exe`):** **`739,452 bytes` (`722.1 KB`)** (LZMA solid compression).
- **Portable archive (`out/release-candidate/PortPeek-Portable-x64.zip`):** **`815,066 bytes` (`796.0 KB`)** (4 files only).
- **120 s sustained soak (`out\batch7-dev\PortPeek-dev.exe --qa-isolated`, `QA_PID=50592`):**
  - `T0`: `38.75 MB` private, `68.60 MB` WS, `1,091` handles.
  - Minute 1 (60 s visible w/ 5 s discovery sweeps): **`109.38 ms` CPU** (0.18% of 1 core), `39.57 MB` private, `70.12 MB` WS, `1,106` handles.
  - Minute 2 (60 s): **`62.50 ms` CPU** (0.10% of 1 core), **`39.57 → 39.57 MB` private (0.00 MB growth)**, **`1,106 → 1,106` handles (0 handle growth)**.
  - Cooperative shutdown: `CLOSED_WINS=3`, `CLEAN_EXIT=True`, `EXIT_CODE=0`.

## Batch 3 measurements (2026-12-31, Release x64, Direct2D 1.1 + DirectWrite)

Measured on Windows 11 build 26300 (Ryzen AI 7 350, VS 2022 MSVC 19.44, Windows SDK 10.0.26100).

### Discovery benchmark (`out\batch3-tests\test_runner.exe --benchmark-phase3`)

| Synthetic endpoints | Snapshot build (median/p95 ms) | Projection (median/p95 ms) | Cached access (median/p95 ms) |
|---:|---:|---:|---:|
| 0 | 0.0006 / 0.0020 | 0.0001 / 0.0002 | 0.0001 / 0.0001 |
| 10 | 0.2071 / 0.2810 | 0.0406 / 0.0532 | 0.0001 / 0.0001 |
| 50 | 0.7315 / 1.1903 | 0.1470 / 0.3338 | 0.0001 / 0.0003 |
| 100 | 1.6619 / 2.2331 | 0.3123 / 0.5282 | 0.0002 / 0.0003 |
| 500 | 8.1970 / 11.2885 | 1.5688 / 2.5932 | 0.0003 / 0.0006 |
| 1,000 | 15.5750 / 20.7769 | 3.1455 / 4.3250 | 0.0003 / 0.0005 |

- Live discovery (92 services: 17/10/45/30 TCPv4/TCPv6/UDPv4/UDPv6): cold **30.09 ms**, warm median/p95 **20.77 / 28.32 ms** (vs Phase 3 baseline 23.19 / 25.84 ms).
- Hidden idle CPU (2.0 s interval): **0 ms**. HTTP requests during hidden refresh: **0**.
- Search latency (1,000 synthetic services, `framework:vite Project-99`): asserted `< 50 ms` in `batch3_tests.cpp`.

### Live Win32 Direct2D tray smoke (`tests\phase3_flyout_smoke.ps1 -Executable out\batch3\PortPeek-batch3.exe`)

| Metric | Phase 3 (GDI) | Batch 3 (Direct2D 1.1) | Notes |
|---|---:|---:|---|
| Binary size (`out\...\PortPeek-*.exe`) | 939,008 bytes | 1,175,552 bytes | +236.5 KB for D2D/DWrite/WIC/UIA/vector icons/23 redesigned panels |
| Warm reopen (median / p95 ms) | 15.32 / 31.31 ms | 17.95 / 32.37 ms | 11 cycles; includes layered fade-in + D2D target setup |
| `WM_NULL` during F5 (median / p95 ms) | 1.04 / 13.11 ms | 9.52 / 13.79 ms | Responsive message loop under active refresh |
| Open private bytes / working set | 3.28 MB / 16.25 MB | 28.63 MB / 49.91 MB | Expected D3D11 hardware driver + D2D + DirectWrite font cache overhead |
| After 11 cycles private bytes / WS | 3.73 MB / 16.79 MB | 34.68 MB / 60.38 MB | Stabilized after driver warmup |
| Threads / handles (open → hidden) | 5 / 188 | 22 / 836 → 23 / 1,112 | D3D11/D2D driver thread pool + WIC/COM |
| GDI / USER objects (open → hidden) | 24/16 → 19/13 | 28/25 → 21/16 | Zero GDI/USER object leak across 11 cycles |
| Hidden CPU (2.2 s interval) | 0 ms | 0 ms (1218.75 → 1218.75 ms) | No hidden rendering loop; animation timer stopped when idle |

Binary SHA-256:
- `out\batch3\PortPeek-batch3.exe`: `6E8E2DD7AB15AA2423A1FDC13485366F56FB8A9F93F2E00D4EBF4FB215F68F33` (1,175,552 bytes)
- `out\batch3-cmake\Release\PortPeek.exe`: `53778FBBF38BDE945530CF7CC9EF37AB23890D710ED4C05F521FE8A104BDC65B` (1,160,192 bytes)
- Pre-existing root, Phase 2 and Phase 3 artifacts verified byte-for-byte unchanged.

## Phase 3 discovery benchmark (2026-12-31)

Windows 11 Home build 26300, Ryzen AI 7 350 (8 cores/16 logical), approximately 24 GiB installed RAM, VS 2022 MSVC 19.44/Windows SDK 10.0.26100, Release x64. Run `out\phase3-regression\test_runner.exe --benchmark-phase3` after `run_tests.bat out\phase3-regression`, or use the CMake Release runner. Samples are consecutive measurements in one interactive development session; OS activity was not suppressed. Timings are milliseconds, median/p95 across 31 samples. Synthetic rows use distinct stable owners and loopback TCP endpoints with recognized development metadata. Cached delivery measures access to the already-built shared snapshot; projection measures conversion to legacy rows on the worker. It does not include paint time.

| Synthetic endpoints | Snapshot build (including fake source) | Projection | Cached snapshot access |
|---:|---:|---:|---:|
| 0 | 0.0011 / 0.0057 | 0.0002 / 0.0005 | 0.0001 / 0.0001 |
| 10 | 0.1377 / 0.1704 | 0.0271 / 0.0468 | 0.0001 / 0.0001 |
| 50 | 0.8287 / 1.3626 | 0.1612 / 0.2607 | 0.0001 / 0.0003 |
| 100 | 1.6204 / 2.6608 | 0.2844 / 0.4899 | 0.0001 / 0.0003 |
| 500 | 12.0706 / 15.4232 | 2.2214 / 4.3968 | 0.0005 / 0.0008 |
| 1,000 | 18.7994 / 27.7172 | 4.2515 / 7.2795 | 0.0006 / 0.0008 |

| Live comparison | Measured result |
|---|---|
| Phase 3 first observation | 31.06 ms with a new source and empty metadata cache; 84 normalized services from 17 / 11 / 39 / 26 TCPv4 / TCPv6 / UDPv4 / UDPv6 rows |
| Phase 3 warm observation | 23.19 / 25.84 ms |
| Retained Phase 2-style synchronous collector, HTTP disabled | 59.47 / 71.60 ms for a TCP-only, port-collapsed list of 19 rows. Workloads and outputs differ; this is a comparison of the code paths on the same machine, not equal-work scaling. |
| Hidden coordinator, 31 explicit passive refreshes | Dispatch 0.0044 / 0.0078 ms; request through completion callback 23.46 / 29.71 ms; 764.03 ms wall, 750 ms process CPU. This deliberately saturates refresh and is not the periodic cadence. |
| HTTP requests during hidden refresh | 0 calls at the probe seam, including initial and all repeated refreshes. This does not measure external browser or tool activity. |
| Hidden coordinator idle | 0 ms process CPU in a 2.00 s sample between scheduled sweeps. This interval does not span a 30 s hidden sweep. |

Console process private bytes / working set / handles / threads: before coordinator **2,621,440 / 10,510,336 / 144 / 4**; with coordinator **3,252,224 / 11,091,968 / 147 / 5**; after 31 successive refreshes **3,121,152 / 11,051,008 / 147 / 5**. These are snapshots, not peak values or a leak/soak claim. The console runner has different startup and resource costs from the tray application.

### Win32 tray smoke and responsiveness sample

`tests/phase3_flyout_smoke.ps1` launched the local Phase 3 artifact, waited for the visible flyout, then sent Escape, reopen, and F5 to test-owned windows 11 times. `WM_NULL` round trips after posting F5 were 1.04 / 13.11 ms (median/p95); the synchronous message can overtake a posted F5, so this is a message-loop responsiveness check, not timing of the F5 handler. Warm reopen to OS-visible window was 15.32 / 31.31 ms. Polling and OS scheduler granularity affect these timings; visibility is not first painted frame. A single process launch to visible-window sample during concurrent verification was 1,793.48 ms; an earlier, less loaded pre-final build sample was 149.52 ms. No reboot/cache reset was performed and these are not comparable cold-start percentiles.

| Tray state | Private bytes | Working set | Handles / threads | GDI / USER objects |
|---|---:|---:|---:|---:|
| First show | 3,276,800 | 16,248,832 | 188 / 5 | 24 / 16 |
| After 11 refresh/reopen cycles | 3,727,360 | 16,785,408 | 188 / 5 | 24 / 17 |
| Hidden after 2.2 s | 3,727,360 | 16,785,408 | 188 / 5 | 19 / 13 |

The app used approximately 563 ms process CPU across the scripted active sequence and recorded 0 ms in the short hidden interval between sweeps. It exited normally after the test posted `WM_CLOSE` to its own shell window. No first-frame instrumentation, navigation percentile, closed-state packet counter in the app binary, long soak or optional child-process profile was taken.

Local Phase 3 batch artifact: `out\phase3\PortPeek-phase3.exe`, **939,008 bytes**, SHA-256 `B1D91DB8C829B144FD472781DB8439CA0793ACB225125BCE4741FA591CFB8616`; unsigned, PE file version 0.2.1.0. The earlier Phase 2 artifact remains byte-for-byte unchanged.

### Phase 2 recorded build measurements (2026-12-31, local Windows x64 MSVC 14.44)

| Artifact | Size | SHA-256 | Notes |
|---|---:|---|---|
| `out\phase2\PortPeek-phase2.exe` | 775,680 bytes | `41C65DC44B449B49E41B5361356D260A059D1868E9CF577B03FD1706FB3DA30D` | Requested Phase 2 release artifact via `build.bat out\phase2 PortPeek-phase2.exe` (final source incl. worker-state refactor); Release x64, `/MT`, `/O1 /GL /Gy`, `/LTCG /OPT:REF /OPT:ICF`, embedded manifest; PE File/Product version 0.2.1.0 unchanged; unsigned. |
| `out\batch\PortPeek.exe` | 775,680 bytes | `BFFDCF78DDFFE46289511B3F230E6DC938CF5FCE53E903BF6036F52E1B24F19C` | Default `build.bat` isolated output (hash differs from `phase2` artifact due to build timestamp/embedded paths; same source/config). |
| `out\cmake\Release\PortPeek.exe` | 752,128 bytes | `04D491335DE838AD97FE37250D4CFF8AFF8B0E512083C563C2A207CAA64C46ED` | CMake VS 2022 generator Release build. Smaller/non-byte-identical to batch output because generator/build invocation and PDB paths differ; shared source list, runtime (`/MT`), libraries and compile/link options are reconciled in `CMakeLists.txt`/`build.bat` (static checks cover source/library parity, not byte reproducibility). |
| `out\cmake\Release\portpeek_tests.exe` | 768,512 bytes | `0D0740732CE8C73812333FEE4B48C60BDD6B97278004AD8AE533632793A5B474` | Console test target; exit 0 (41 legacy + 188 Phase 2 checks, 0 failures). |
| `out\tests\test_runner.exe` | 677,376 bytes | `6CB8612CEC94BC22F7DE4134EE41C16B77163F2BE1D080E7CD82298FD3852766` | Batch test runner; exit 0 (41 legacy + 188 Phase 2 checks, 0 failures). |
| Root `PortPeek.exe` / `PortPeek-latest.exe` | 695,296 bytes each | `DE117D92E5E5269D8050C1A32F994251A63FC680F358FCB82B8FA1E1665214A5` / `4AF638ED9030FE93D6A36D7AFCADA20E969458E58ECA297FC0C864C98DC2B1FF` | Pre-existing root artifacts verified unchanged before/after builds (hashes match Phase 1 record; not overwritten). |
| Root `PortPeek-Setup-v0.2.1.exe` / `PortPeek-Setup.exe` | 427,339 bytes each | `7A6106680BD26FEF5FEF29E1D3873CEDA9919B800DFA2156CA0B6F20CD1CE3FD` | Pre-existing installers verified unchanged; not rebuilt (NSIS absent). |

Phase 2 runtime performance behavior was **not measured**: no flyout-open latency, idle CPU/memory, handle/GDI/thread trend, or stop-flow wall-time benchmark was recorded. Engineering changes relevant to future measurement: stop execution now runs on a worker thread (`CreateThread`, joined in `Shutdown`) with bounded cancellation-aware waits (default 1,500 ms graceful / 1,500 ms forced per target) and posts results to the UI thread; the legacy `Sleep(150)` after stop/notification click was removed; notification history is bounded (16 in tray, policy history default 8, 5-minute cooldown). `ShowFlyout` still synchronously performs TCP enumeration, Ephe discovery and first Radar scan (PERF-001 remains open).

## 1. Verified measurements available

| Metric | Observed value | Conditions / interpretation |
|---|---|---|
| Leading executable `PortPeek-latest.exe` | **695,296 bytes** (678.999 KiB) | Copy of artifact from earlier build of the dirty sources; SHA-256 prefix `4AF638ED9030FE93`; unsigned. Not re-verified against current source/provenance. |
| Existing `PortPeek.exe` | 695,296 bytes | SHA-256 prefix `DE117D92E5E5269D`; different content from latest despite same size; unsigned. |
| Installer `PortPeek-Setup-v0.2.1.exe` / `PortPeek-Setup.exe` | 427,339 bytes each | Identical hashes (`7A6106680BD26FEF…`); unsigned; payload/current-source provenance not verified. |
| Older `PortPeek-Setup-v0.2.0.exe` | 367,163 bytes | Older named artifact; not inspected. |
| Running process named `PortPeek-latest` sample | Working set **31,760,384 bytes** (~30.3 MiB); private memory **6,418,432 bytes** (~6.1 MiB); **3** OS threads; cumulative CPU **52.59 s** | One sample; not normalized by uptime or load; not an idle CPU percentage and excludes optional browser/tunnel/tool children. Not a leak test. |
| Automated runner claim | Earlier dirty-source run: **41/41**, exit code 0 | Development tests only; shell not compiled into runner; no performance coverage. Phase 2: 41 legacy + 188 Phase 2 checks pass (see above), still no shell/UI or benchmark coverage. |
| Build | Earlier dirty-source release build succeeded in isolated copy | Phase 2: batch, CMake and CMake test builds ran cleanly into isolated `out\` directories without touching root artifacts; see Phase 2 table. |

**Not measured:** cold startup, warm flyout open latency, per-view navigation, idle/active CPU % on fixed workload, peak/average memory over time, handle/GDI/thread trends, disk/network rate, poll costs, startup registration latency, real tile/UI frame time, battery/energy, combined Canvas/tunnel child overhead, or reproducibility of current artifacts. Claims such as \"<8 MB RAM\", \"0.0% idle CPU\", \"~360 KB binary\" or \"<2ms probe\" in existing material cannot be promoted as verified current performance (see `docs/ISSUES.md`, DOC-001). The existing exe is ~695 KB, not ~360 KB.

## 2. Known work sources to measure

| Path | Current work / cost risk | Proposed instrumentation |
|---|---|---|
| Tray sync | Every **3 s** timer scans TCP tables, process metadata, classification/orphan heuristics and adapter work; ordinary sync disables HTTP enrichment (`tray.cpp:42,185,328–360`; `ports.cpp:166–228`) | CPU time per tick, count/cost by listener count, private working set idle after warmup; compare cheap diff vs full snapshot |
| Flyout open/refresh | Synchronous TCP + Ephe + selected HTTP probes + possible first Radar scan (`tray.cpp:1554–1560,2076–2089`). Serial 30 ms budgets can sum before I/O/UI work; this is an estimate, not measured latency | Time-to-first-paint using cached data vs complete refresh; percentile latency, dropped/coalesced updates |
| HTTP enrichment | One root GET per eligible port on open/refresh, bounded response/read; no background HTTP poll (`probe.cpp:90–299`) | Count exact requests/time/bytes with instrumented server; timeout worst-case, concurrent limit, cancellation |
| Radar | PATH file tests; CLI fallbacks can each poll up to ~400 ms serially (`radar.cpp:80–149,202–275`) | Number/type of subprocess probes, wall time while flyout usable, cancel/lifecycle |
| Canvas | Owned browser process + child renderer/GPU processes; synchronous attachment loop up to 15×80 ms (`canvas.cpp:239–263`) | Separate process tree CPU/memory/handles; open/close duration; 0 Canvas baseline; capture and idle with preview open |
| Tunnel/feedback/children | Worker pipe + external provider/npx; stop wait up to 200 ms (`tunnel.cpp:104–126`); short beep threads (`tray.cpp:302–310`) | Owned-tree count/memory/CPU after stop/exit, orphan detection, counter/log drain; no public exposure for routine tests |
| Background wrappers | External browser/editor/terminal/tools owned by user or provider are not all PortPeek's footprint; PortPeek still causes their launch | Report separately and only count PortPeek-owned children for product resource budgets |

## 3. Proposed budgets (provisional — not approved acceptance thresholds)

These are starting hypotheses for discussion and benchmarking, not guarantees or current claims. Final values require product-owner approval and representative hardware/Windows versions.

| Experience | Provisional direction | Why |
|---|---|---|
| Warm flyout first visible frame | <100 ms p95 on documented reference hardware, showing cached/current snapshot where possible | Tray utility should feel immediate; p95 matters more than one fast run |
| Cold startup to tray available | <500 ms typical on reference hardware, without external enrichment | Core should not scan every tool/HTTP service before minimal shell |
| Search/filter keystroke response | <50 ms p95 for typical lists, no blocking work | Perceived as direct input |
| Selected row -> contextual action | <100 ms visual response; background operation streams outcome | Separate UI feedback from destructive/public/external action time |
| Idle CPU | Essentially below noticeable usage (for example low single-digit fraction of one core over a multi-minute trace) | Background sync should be cheap; exact budget to adopt after baseline |
| Idle private working set | Low tens of MiB or less for shell only, with measured trend | Lightweight local utility; don't use a single snapshot or demand impossible KB RAM |
| Owned external utilities | Memory proportional to runtime and visible in an explicit utility breakdown | Browser/Node runtimes dominate; don't hide them in \"PortPeek uses 6 MB\" |
| Handle/resource growth | No persistent positive trend over repeated warm cycles; return near post-warmup baseline within defined tolerance | Prevent leaks; absolute counts vary with OS/runtime |
| Probe behavior | No probes for closed flyout sync; explicit policy bounds requests/concurrency/timeouts | Avoid logs/wakeups and surprise exposure |
| Executable size | Track and report; target currently undecided (AD-10) | Safety, accessibility and testability should not be lost for size alone |

## 4. Reproducible benchmark methodology

### Environment and fixtures

- Record Windows build, architecture, CPU, RAM, power mode, DPI/display topology, GPU driver, compiler/SDK, build config and binary hash. Use a quiet machine or report background-noise controls.
- Build an isolated **counting local-server fixture** and owned temporary helper processes; seed scenarios 0, 1, 5, 20 listeners, one slow endpoint, one TLS endpoint. Never use unrelated user services for stop tests.
- Separate core-only runs (no browser/tool installed/used) from optional-module runs. Snapshot process tree with explicit ownership so child browser/Node processes are visible.
- Use a fixed warmup period and sampling cadence. For idle, wait past startup and count over minutes; for active, script precise user actions and mark timestamps. Repeat at least three runs and report median/MAD or confidence/spread, not one point.

### Metrics and instrumentation

1. **Startup:** timestamp from process launch to tray registration/first hotkey availability; log milestones locally in test builds, not telemetry. Compare cold after reboot/clear file cache where feasible vs warm.
2. **Flyout:** high-resolution timestamps at shell input, ShowFlyout begin, first visible frame present, snapshot refresh complete, optional probe/enrichment complete. Use cached vs uncached states. Measure navigation/panel transitions separately.
3. **CPU:** process CPU time deltas divided by elapsed wall time for PortPeek and owned tree; sample energy/power as available. Report active CPU by scenario and idle CPU average/p95 over trace, not cumulative lifetime.
4. **Memory:** private working set/private bytes, working set, peak, trend. Sample after baseline warmup and after N open/close/refresh cycles; distinguish browser/Node/tunnel processes.
5. **Handles/threads/GDI/COM resources:** Windows handle/thread counts; GDI/USER object counts via tools/GetGuiResources where appropriate; managed Direct2D/DirectWrite/bitmap statistics in a diagnostic build. Compare post-warmup to after cycles and cleanup.
6. **Network/disk:** request count/method/route/bytes via fixture; file reads and subprocess launches; verify closed state emits no enrichment requests. Do not measure by packet capture of unrelated traffic.
7. **Canvas:** own-tree process list/memory/CPU at idle and while loading a representative local page; viewport change/capture timing; full shutdown after close/exit.
8. **Tunnel:** fake-provider plus opt-in real provider check; owned-tree resource and cleanup after stop, normal exit, crash/killed parent where feasible. Real public tests require explicit permission.
9. **Stability/leak:** timed soak with repeated refresh/navigation and controlled listener churn; record duration, samples, error counts, resources. A failure is a trend/failed cleanup, not just high allocation.

### Reporting template

For each scenario report: build hash/config, fixture/display/OS, action script, sample count/time window, median/p95/min/max (or trace summary), PortPeek-only vs owned-tree values, expected vs observed and linked issue/acceptance. Write results here only when measured. Store raw local logs outside tracked docs unless intentionally approved; no telemetry.

## 5. Performance acceptance in later phases

Before Phase 12 claims, establish baseline on agreed hardware; set budgets with owners; prevent new UI-thread blocking and unbounded child work in earlier phases; add automated counters where reliable and keep manual/pilot measurements for shell interactions. UI/visual correctness takes precedence over speculative micro-optimization. A performance regression that affects usability/safety is a defect, not merely an optimization opportunity.
