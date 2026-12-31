<div align="center">

  <img src="appicon.png" width="104" height="104" alt="PortPeek Icon" />

  # PortPeek

  **Your localhost, one click away.**

  A lightweight, local-first Windows system-tray utility for discovering, understanding, previewing, and safely managing local development services.

  [![Platform](https://img.shields.io/badge/Platform-Windows%2011%20%7C%2010%20(x64)-0078D6?style=flat-square&logo=windows)](https://github.com/i-ayushsingh/PortPeek)
  [![Version](https://img.shields.io/badge/Version-v0.3.0-22c55e?style=flat-square)](https://github.com/i-ayushsingh/PortPeek/releases/tag/v0.3.0)
  [![Native](https://img.shields.io/badge/Built%20With-C%2B%2B17%20%2B%20Win32%20%2B%20Direct2D-27272a?style=flat-square)](docs/ARCHITECTURE.md)
  [![License](https://img.shields.io/badge/License-MIT-16a34a?style=flat-square)](LICENSE)

</div>

> [!NOTE]
> **Early development:** PortPeek is still in early development. While its core features are functional, you may encounter bugs, unexpected behavior, or compatibility issues. We are actively working to improve stability, performance, and the overall experience. Bug reports, feedback, feature suggestions, and contributions are always welcome on [GitHub Issues](https://github.com/i-ayushsingh/PortPeek/issues).

---

<p align="center">
  <img src="docs/assets/screenshots/main-dark.png" width="380" alt="PortPeek Dark Flyout" />
  &nbsp;&nbsp;
  <img src="docs/assets/screenshots/mobile-canvas.png" width="236" alt="PortPeek Isolated Floating Mobile Canvas" />
</p>

<p align="center">
  <sub><em>Left: Native Direct2D system-tray flyout (Dark theme). Right: Isolated floating Mobile Canvas previewing a local responsive site.</em></sub>
</p>

## Why PortPeek

PortPeek lives quietly in your Windows system tray and opens near your tray icon (or via `Win + Alt + P`). No dashboard window, no Electron shell, no account, no cloud sync, and no telemetry.

- **Single native x64 executable** (`~1.53 MB` production build, zero extra shipped DLLs)
- **Passive asynchronous discovery** (TCP & UDP, IPv4 & IPv6 — zero hidden HTTP polling)
- **Safety-first controls** (never terminates processes blindly by port/PID or from a notification click)
- **Per-user & local-first** (no Administrator prompt required for install or normal operation)

## Key Capabilities

- **Instant Service Discovery & Identification** — Groups shared Windows service bindings, surfaces development servers and frameworks honestly, and keeps verified facts separate from inferred hints.
- **Search-First Command Palette** — Filter live by project, port, PID, process, framework, or structured filters (`port:4321`, `framework:vite`, `protocol:tcp`). Prefix with `>` to jump straight to commands (`> free`, `> watch`, `> history`, `> radar`, `> aliases`, `> canvas`, `> settings`).
- **Safe Process Stopping** — Validates stable process identity (`PID` + creation time) and fresh listener ownership before presenting an impact preview. Prefers graceful shutdown first and requires a separate confirmation before forcing termination.
- **Floating Mobile Canvas (`Win + Alt + M`)** — Single native window hosting an isolated, demand-loaded WebView2 preview in a separate child process (`--canvas`). Includes iPhone 16, Pixel 8, and iPad responsive presets, portrait/landscape rotation, scale invariance (`50%`, `75%`, `100%`, `Fit`), always-on-top, and viewport-only screenshot copy.
- **LAN QR Sharing (`Test on Phone`)** — Generates crisp standards-compliant QR codes with interface selection and honest loopback-only guidance (never creates a misleading LAN QR for `127.0.0.1`-only servers).
- **Explicit Public Tunnels** — Supports user-consented `cloudflared` Quick Tunnels with exact local destination verification and Win32 Job Object containment. Never auto-installs packages or silently switches providers.
- **Free Port Finder & Port Watch** — Check local TCP bind availability on demand (`1–65535`) with nearby alternatives; create persistent or one-time watches for occupied, free, or owner-change events with Windows tray notifications while closed.
- **Developer Utilities** — Native Port Alias editor (`.portpeek` / `portpeek.json`), Toolchain & PATH Radar, Ephe session discovery, Quick Share Details, Editor & Terminal integration (VS Code, Cursor, Antigravity, Visual Studio, Zed), opt-in privacy-safe Recent History (disabled by default), and portable JSON settings export/import/reset.
- **Personalization** — Follow Windows, Light, Dark, and OLED Black themes; Comfortable and Compact densities; custom accent color picker; presentation-only exclusions; and customizable global shortcuts with conflict rollback.

## Screenshots

| OLED Black | Service Details | LAN QR Sharing |
| :---: | :---: | :---: |
| <img src="docs/assets/screenshots/main-oled.png" width="260" alt="OLED Black theme" /> | <img src="docs/assets/screenshots/service-details.png" width="260" alt="Service details" /> | <img src="docs/assets/screenshots/lan-qr.png" width="260" alt="LAN QR Sharing" /> |

| Free Port Finder | Port Watches | Appearance & Accents |
| :---: | :---: | :---: |
| <img src="docs/assets/screenshots/free-port-finder.png" width="260" alt="Free Port Finder" /> | <img src="docs/assets/screenshots/port-watch.png" width="260" alt="Port Watches" /> | <img src="docs/assets/screenshots/appearance.png" width="260" alt="Appearance Preferences" /> |

<sub><em>Flyout screenshots are captured via the production Direct2D renderer using isolated fixtures; the Mobile Canvas hero capture above is a live native window rendering a test-owned local demo page.</em></sub>

## Download & Installation

Download **[PortPeek v0.3.0](https://github.com/i-ayushsingh/PortPeek/releases/tag/v0.3.0)** from GitHub Releases:

> **Unsigned executable notice:** Releases are currently **unsigned** (no code-signing certificate is configured yet), so Windows SmartScreen may show *"Windows protected your PC"*. You can verify downloads against `SHA256SUMS.txt` attached to the release.

- **Installer (Recommended):** `PortPeek-Setup-v0.3.0.exe` — per-user NSIS installer under `%LOCALAPPDATA%\Programs\PortPeek`. No Administrator privileges required; preserves settings on upgrade; optional user-data removal on uninstall.
- **Portable:** `PortPeek-Portable-v0.3.0-x64.zip` — extract anywhere and run `PortPeek.exe`.
- **Standalone:** `PortPeek.exe` — single x64 executable.

## Quick Start

1. Launch **PortPeek** (tray icon appears near the clock or inside the `^` overflow menu).
2. Click the tray icon or press **`Win + Alt + P`** to open the flyout.
3. Click a web service to open it, press **`Ctrl + K`** for contextual actions, or **`Ctrl + I`** for details.
4. Type **`>`** in search to discover tools and settings, or type a port number (e.g. `5179`) to check availability.
5. Press **`Win + Alt + M`** to open Mobile Canvas for your local web service.

## Keyboard Shortcuts

Default bindings (customizable in **Settings → Keyboard shortcuts**):

| Shortcut | Action |
| --- | --- |
| `Win + Alt + P` | Toggle PortPeek flyout |
| `Win + Alt + M` | Toggle Mobile Canvas |
| `Ctrl + F` | Focus search bar |
| `Ctrl + K` | Contextual actions for selected service |
| `Ctrl + I` | Service details |
| `Ctrl + D` | Pin / unpin selected service |
| `F5` | Refresh services |
| `Enter` | Open selected web service / run command |
| `Esc` | Clear search → go back → close flyout |

## Privacy, Optional Dependencies & Public Sharing

- **Local-first privacy:** No accounts, no analytics, no telemetry, and no background HTTP probes. Recent service history is **disabled by default** and never stores paths, credentials, query strings, or command lines.
- **Optional dependencies:**
  - **Microsoft Edge WebView2 Evergreen Runtime** — optional, used **only** inside Mobile Canvas (preinstalled on Windows 11). Core PortPeek runs normally without it.
  - **`cloudflared`** — optional, user-installed CLI required only for managed Cloudflare Quick Tunnels.
- **Public sharing notice:** Managed tunnels expose the chosen local service to the public internet until stopped or PortPeek exits. Review the exact destination shown in the consent prompt before starting.

## Troubleshooting

- **Flyout doesn't show on `Win + Alt + P`:** Another app may own that hotkey. Open **Settings → Keyboard shortcuts** to pick a new combination or check the conflict notice.
- **Phone can't reach LAN QR URL:** Ensure your server binds to `0.0.0.0` (not `127.0.0.1`), both devices share the same Wi-Fi/LAN, and Windows Firewall allows inbound traffic on that port.
- **Mobile Canvas won't open:** Verify the Microsoft Edge WebView2 Evergreen Runtime is installed. PortPeek works normally without it.
- **Build or installer issues:** See [docs/README.md](docs/README.md).

## Building from Source

Requires Windows 10/11 (x64), Visual Studio 2022 Build Tools (MSVC C++17), Windows SDK 10.0.26100+, and optionally CMake 3.16+ and NSIS 3.13+:

```cmd
:: Production standalone binary (no dev/QA/fixture hooks)
build.bat out\batch PortPeek.exe production

:: Automated test suite (791 checks)
run_tests.bat out\tests

:: Per-user NSIS installer
build_installer.bat out\batch\PortPeek.exe out\installer PortPeek-Setup-v0.3.0.exe
```

## Documentation, Feedback & License

- Engineering docs & architecture index: [docs/README.md](docs/README.md)
- Changelog: [CHANGELOG.md](CHANGELOG.md)
- Report bugs or suggest features: [GitHub Issues](https://github.com/i-ayushsingh/PortPeek/issues)
- Security model & reporting: [SECURITY.md](SECURITY.md)
- Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)
- License: [MIT License](LICENSE) · [Third-Party Notices](THIRD-PARTY-NOTICES.txt)
