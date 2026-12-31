# Batch 4 Progress Checklist (Phase 7 — Floating Mobile Canvas)

Scope: Replace external-browser + detached toolbar Mobile Canvas with a single integrated native Win32/Direct2D window hosting demand-loaded Microsoft Edge WebView2 Evergreen Runtime + CDP emulation. Batch 5 NOT started.

- [x] Official `Microsoft.Web.WebView2 1.0.4443.33` static SDK acquired under `third_party/webview2/` (BSD-3-Clause `LICENSE.txt` & `NOTICE.txt`, `WebView2LoaderStatic.lib` — zero extra shipped DLLs)
- [x] Pure domain model `src/core/canvas_model.{h,cpp}` (3 presets, Fit/50%/75%/100% scale math, coordinate mapping, toolbar overflow layout, URL/service eligibility, CDP JSON builders, Base64/JSON/PNG IHDR parser)
- [x] Config persistence (`CanvasDevice`, `CanvasLandscape`, `CanvasScaleMode`, `CanvasTopmost`) in `src/config.{h,cpp}`
- [x] Replaced `src/canvas.{h,cpp}` with single top-level Win32/Direct2D host window + WebView2 controller + integrated toolbar + owned theme-aware dropdown popups
- [x] Privacy & security hardening (`IsWebMessageEnabled=FALSE`, `AreHostObjectsAllowed=FALSE`, `IsStatusBarEnabled=FALSE`, `IsBuiltInErrorPageEnabled=FALSE`, `IsZoomControlEnabled=FALSE`, dedicated `%LOCALAPPDATA%\PortPeek\WebView2` profile, blocked external protocols/popups/downloads/permissions)
- [x] CDP emulation (`Emulation.setDeviceMetricsOverride`, `setTouchEmulationEnabled`, `setUserAgentOverride`) preserving CSS viewport across preview scales & without reloading on rotate/scale
- [x] Viewport-only CDP screenshot (`Page.captureScreenshot`) → WIC → `CF_DIB` + `PNG` clipboard formats with zero `BitBlt` desktop fallback
- [x] Native overlay states (`Initializing`/`Loading`, `RuntimeMissing` w/ explicit official link, `EmptyNoServices`, `ServicePicker`, `ServerError`, `CertError`, `ProcessFailed`)
- [x] Wired `TrayManager` (`ActionId::OpenMobileCanvas` + `Win+Alt+M` + live theme updates)
- [x] Responsive HTML test fixture `tests/canvas_fixture.html`
- [x] 75 new Batch 4 domain/contract tests (`tests/batch4_tests.{h,cpp}`) + updated Test #41 — **547 total automated checks, 0 failures**
- [x] Live WebView2 integration verifier (`src/ui/canvas_verify.{h,cpp}`, `--verify-batch4-canvas`) — verified viewport metrics, DPR, touch, orientation, scale invariance, clipboard `CF_DIB`+`PNG` readback, timings & process-tree memory
- [x] 13/13 PNG screenshots generated & visually inspected (`out/batch4/screenshots/`) — fixed dropdown Z-order & cleaned up `.host.tmp.png`
- [x] Release x64 (`out/batch4/PortPeek-batch4.exe`, 1,458,176 bytes) & clean CMake VS 2022 Release (`out/batch4-cmake/Release/PortPeek.exe`, 1,445,888 bytes) — 0 errors, 0 warnings
- [x] CTest 6/6 passed in 4.36 s & `git diff --check` exited 0
- [ ] Manual interactive tests: mouse click/drag corner targets at 50%/75%/100%/Fit, keyboard form typing & scrolling, pasting screenshot into Paint, missing-runtime clean-VM test, live HMR dev-server test, real multi-monitor mixed-DPI drag & Narrator accessibility pass
