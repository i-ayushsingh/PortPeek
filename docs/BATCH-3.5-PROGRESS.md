# Batch 3.5 Progress Checklist

Scope: Process Identification, Background Service Intelligence, UI Polish, Tray Positioning Refinement, CTest Timeout Fix, and Memory Investigation. Phase 7 (Mobile Canvas) NOT started.

- [x] Fix `Unknown process` root cause (Sources A–I in `win32_discovery_source.{h,cpp}`, `discovery_model.{h,cpp}`, `discovery_engine.cpp`, `discovery_projection.cpp`)
- [x] Keep snapshot-only filenames strictly display-only (`creationTime == 0`, non-actionable for stop policy)
- [x] Pure domain background grouping & categorization (`src/core/background_grouping.{h,cpp}`)
- [x] Background services categories, grouped rows, inline expandable bindings, local background search (`src/ui/flyout_presenter.cpp`, `src/tray.{h,cpp}`)
- [x] Enriched `ServiceDetails` (Overview, Process, Network + weak hint, Windows Services w/ on-demand SCM description, Resources, Identification evidence, click-to-copy metadata, Reveal in Explorer)
- [x] Tray anchoring refinement (`AnchorMode`: `Automatic` default fixing overflow gap, `FollowIcon`, `RememberPosition` + header drag & config persistence) & removed resize-handle bottom indicator
- [x] UI polish (theme-aware Direct2D tooltips clear of footer, neutral non-actionable status indicators, omitted redundant `0` count, tighter empty state, dynamic `MetadataRow` & wide `SectionHeader` widths, singular `"1 group"` grammar, scrollbar gutter)
- [x] Fix CTest 60 s timeout (`DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP` + self-exiting Test #25 `--new-session`) — verified 3 consecutive CTest runs, 5/5 passed in 2.39–3.78 s
- [x] Memory optimizations (cached DirectWrite trimming signs, brush cache cap 32, removed native tooltip HWND, `SetForceSoftware` seam) & headless/benchmark profiling
- [x] 51 new Batch 3.5 checks (`tests/batch3_5_tests.{h,cpp}`), 472 total automated checks passing (0 failures)
- [x] 13/13 Batch 3.5 PNG screenshots generated & visually inspected (`out/batch3.5/screenshots/`)
- [x] Release x64 (`out/batch3.5/PortPeek-batch3.5.exe`) & clean CMake VS 2022 Release build (`out/batch3.5-cmake/Release/PortPeek.exe`) — 0 errors, 0 warnings
- [x] Prior executables preserved unchanged & `git diff --check` exited 0
- [ ] Live `tests/phase3_flyout_smoke.ps1` + Hardware vs Software D2D live cycle memory comparison against `out/batch3.5/PortPeek-batch3.5.exe` (blocked by user's running Batch 3 instance `PID 58240` holding tray mutex; left untouched per `AGENTS.md`)
- [ ] Real Windows 11 shell overflow popup verification across mixed-DPI monitors & Narrator/NVDA screen-reader pass (manual)
