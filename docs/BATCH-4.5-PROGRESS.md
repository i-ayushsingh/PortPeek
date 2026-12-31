# Batch 4.5 Progress Checklist (Canvas Optimization & Runtime Verification)

Scope: Memory retention investigation, isolated same-executable `--canvas` process decision & implementation, viewport precision diagnosis (393 vs 394), performance optimization, real `SendInput` interactive verification, `RotateDevice` icon & tooltip polish, direct `PrintWindow` captures. No Batch 5 work started.

- [x] Measured real retention timeline (`T0` warm before, `T1` open, `T2`–`T6` close at 0/5/15/30/60 s, 10 & 25 open/close cycles) with private MB, WS, handles, threads, GDI, USER, callbacks & WebView2 child tree
- [x] Proved monotonic in-process growth (`50.82 MB` → `68.59 MB` → `100.24 MB` over 25 cycles even with `Callbacks=0`, `GDI=7`, `USER=7`, `Wv2Procs=0`)
- [x] Implemented same-executable isolated child process (`PortPeek.exe --canvas`) in `src/canvas_process.{h,cpp}` with parent watchdog, strict `WM_COPYDATA` allowlist, single-instance reuse, cooperative `WM_CLOSE`, and zero extra shipped binaries
- [x] Verified `--canvas` child watchdog auto-exit + clean `WM_CLOSE` exit code `0` without interfering with running tray (`PID 58240`)
- [x] Diagnosed exact `393` vs `394` root cause: Chromium `1.25×` fractional DPI snaps `visualViewport` to `393.6` (`innerWidth=394`, `clientWidth=394`, `mmMax393=false`, `mmMin394=false`), identical for `dontSetVisibleSize=true/false` and Fit/50%/75%/100%
- [x] Measured true launch & screenshot timings: first launch **`529.31 ms`** (`envInit=3.13 ms`, `ctrlCreate=243.08 ms`); screenshot **`91.85–154.10 ms`** (`cdp=78.42–139.52 ms`, `decode+clip=11.05–12.72 ms`) — **17× faster** than Batch 4's `1,606 ms`
- [x] Real OS `SendInput` interactive verification: TL/TR/BL/BR corner clicks (`bl,br,tl,tr`), Unicode typing (`"PortPeekOK"`), `WM_MOUSEWHEEL` scroll (`scrollY=6→71`), live reload (`v1→v2`)
- [x] Added distinct `UiIconId::RotateDevice` icon, theme-aware Direct2D toolbar hover tooltip (`TIP_WINDOW_CLASS`), cached `IWICImagingFactory`, and `g_outstandingCallbacks` tracker
- [x] Captured & inspected 5 direct native `PrintWindow(PW_RENDERFULLCONTENT)` window screenshots under `out/batch4.5/screenshots/`
- [x] Built `out/batch4.5/PortPeek-batch4.5.exe` (1,489,920 bytes = 1.42 MB) & clean CMake VS 2022 Release (`out/batch4.5-cmake/Release/PortPeek.exe`, 1,477,632 bytes) — 0 errors, 0 warnings
- [x] `run_tests.bat out\batch4.5-tests` exited 0 (547 checks, 0 failures) & `git diff --check` exited 0
- [ ] Manual spot-check after closing running Batch 3 tray (`PID 58240`): open/close Canvas from tray menu and `Win+Alt+M` to confirm end-to-end parent→`--canvas` UX, paste screenshot into Paint, and test on 100%/150% DPI monitors
