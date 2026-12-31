# PortPeek Engineering Documentation Index

This directory contains architecture, product, safety, testing, performance, and batch-by-batch engineering records for **PortPeek** (`0.2.1`, Windows 10/11 x64, native C++17 + Win32 + Direct2D/DirectWrite).

For end-user overview and quick start, see the root [README.md](../README.md).

## Core Reference Docs

| Document | Purpose |
| --- | --- |
| [PRODUCT.md](PRODUCT.md) | Product identity, target workflows, and explicit non-goals |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Module boundaries, ownership, threading, and dependency direction |
| [DECISIONS.md](DECISIONS.md) | Approved architecture decisions vs open recommendations |
| [DESIGN.md](DESIGN.md) | Visual language, tokens, typography, spacing, and interaction model |
| [ISSUES.md](ISSUES.md) | Issue register with severity, evidence, remediation, and verification status |
| [ROADMAP.md](ROADMAP.md) | Phase plan and exit criteria |
| [TESTING.md](TESTING.md) | Automated regression suite, contract tests, and manual verification matrix |
| [PERFORMANCE.md](PERFORMANCE.md) | Measured resource, latency, memory, and discovery benchmarks |
| [../SECURITY.md](../SECURITY.md) | Least-privilege security model and vulnerability reporting |
| [../CONTRIBUTING.md](../CONTRIBUTING.md) | Contribution guidelines |
| [../THIRD-PARTY-NOTICES.txt](../THIRD-PARTY-NOTICES.txt) | Licenses and attribution for bundled SDK/library code |

## Build & Verification Commands

- **Production Release binary (no dev/QA/fixture hooks):** `build.bat out\release-candidate PortPeek.exe production`
- **Dev / QA binary (includes screenshot & Canvas verifiers):** `build.bat out\batch7-dev PortPeek-dev.exe`
- **CMake Release build (production):**
  ```cmd
  cmake -S . -B out\cmake-rc -G "Visual Studio 17 2022" -A x64 -DPORTPEEK_ENABLE_DEV_TOOLS=OFF
  cmake --build out\cmake-rc --config Release
  ctest --test-dir out\cmake-rc -C Release --output-on-failure
  ```
- **Regression test runner:** `run_tests.bat out\tests`
- **NSIS Installer (requires NSIS 3+):** `build_installer.bat out\release-candidate\PortPeek.exe out\release-candidate PortPeek-Setup.exe`

## Batch History

- [BATCH-3-PROGRESS.md](BATCH-3-PROGRESS.md) — Direct2D/DirectWrite design system, flyout redesign, search & contextual actions
- [BATCH-3.5-PROGRESS.md](BATCH-3.5-PROGRESS.md) — Multi-source process identification, grouping, enriched details, anchor modes
- [BATCH-4-PROGRESS.md](BATCH-4-PROGRESS.md) — Single-window WebView2 Mobile Canvas
- [BATCH-4.5-PROGRESS.md](BATCH-4.5-PROGRESS.md) — Same-executable isolated `--canvas` child process, real input & screenshot optimization
- [BATCH-5-PROGRESS.md](BATCH-5-PROGRESS.md) — LAN/QR engine, tunnel policy/state machine, Radar, Aliases, Ephe, Browser preferences
- [BATCH-5.5-PROGRESS.md](BATCH-5.5-PROGRESS.md) — Exact tunnel destination, Job Object containment, fake-provider tests, native Alias Editor
- [BATCH-6-PROGRESS.md](BATCH-6-PROGRESS.md) — Free Port Finder, Port Watch, Dev History, Editor Integration, Quick Share, PreferencesV2
- [BATCH-6.5-PROGRESS.md](BATCH-6.5-PROGRESS.md) — Complete production wiring matrix, shortcut editor, watch balloons, exclusions, custom accent, coalesced privacy-safe history
- [BATCH-7-PROGRESS.md](BATCH-7-PROGRESS.md) — Production hardening, NSIS installer/uninstaller, dev/QA separation, README & Release Candidate packaging
