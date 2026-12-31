# Contributing to PortPeek

Thank you for your interest in contributing to PortPeek.

> **Early development:** PortPeek is still in early development. While its core features are functional, you may encounter bugs, unexpected behavior, or compatibility issues. We welcome bug reports, documentation improvements, feature suggestions, and pull requests to help improve stability, performance, and the overall experience.

---

## Reporting Bugs & Suggesting Features

Please open an issue on **[GitHub Issues](https://github.com/i-ayushsingh/PortPeek/issues)**.

For useful bug reports, please include:

- **PortPeek version** (e.g. `v0.3.0`) and install type (Installer / Portable / Standalone).
- **Windows version & display setup** (e.g. Windows 11 24H2, 125% DPI, single/multi-monitor).
- **Steps to reproduce** and what you expected vs what actually happened.
- **Screenshots** (please crop out personal usernames, credentials, private paths, or tokens).

For security vulnerabilities, please follow [SECURITY.md](SECURITY.md) instead of opening a public issue.

---

## Engineering Principles

- Native **C++17 + Win32 + Direct2D 1.1 / DirectWrite** (no Electron, Tauri, or mandatory WebView in the primary interface).
- **Safety before capability** — never terminate processes blindly by port/PID/name or from a notification click.
- **Local-first & least privilege** — no accounts, no telemetry, no hidden background HTTP probes, no mandatory Administrator elevation.
- Detailed architecture and operating contract live in [AGENTS.md](AGENTS.md) and [docs/README.md](docs/README.md).

---

## Development Setup

### Prerequisites

- **Windows 10 / 11 (x64)**
- **Visual Studio 2022** (Community or Build Tools) with *Desktop development with C++* and Windows SDK 10.0.26100+
- **CMake 3.16+** (optional)
- **NSIS 3.13+** (optional, for building the installer)

### Build & Test

```cmd
:: Build production binary (dev/QA/fixture hooks excluded)
build.bat out\batch PortPeek.exe production

:: Run full regression suite
run_tests.bat out\tests

:: CMake Release build & CTest
cmake -S . -B out\cmake -G "Visual Studio 17 2022" -A x64 -DPORTPEEK_ENABLE_DEV_TOOLS=OFF
cmake --build out\cmake --config Release
ctest --test-dir out\cmake -C Release --output-on-failure

:: Build per-user NSIS installer
build_installer.bat out\batch\PortPeek.exe out\installer PortPeek-Setup-v0.3.0.exe
```

---

## Pull Request Checklist

1. Fork the repository and create a branch from `main`.
2. Keep changes focused and warning-clean (UTF-8 encoding, C++17).
3. Add or update automated tests for behavior changes and confirm `run_tests.bat` and CTest pass.
4. Update affected documentation under `docs/` (and avoid committing build outputs, generated binaries, or private data).
5. Submit a Pull Request clearly describing the problem solved and verification performed.
