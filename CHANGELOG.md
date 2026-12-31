# Changelog

All notable changes to PortPeek are documented in this file.

> **Early development:** PortPeek is still in early development. While its core features are functional, you may encounter bugs, unexpected behavior, or compatibility issues. Bug reports, suggestions, and contributions are always welcome on [GitHub Issues](https://github.com/i-ayushsingh/PortPeek/issues).

---

## [0.3.0] — 2027-01-01 — A Complete Overhaul

Unsigned public release built on native C++17, Win32, Direct2D 1.1, and DirectWrite.

### Added
- **Redesigned Native System-Tray Flyout:** Direct2D 1.1 + DirectWrite UI with Follow Windows, Light, Dark, and OLED Black themes; Comfortable and Compact densities; custom RGB accent color picker (with contrast check); monochrome vector icons; and smooth reduced-motion-aware animations.
- **Multi-Source Process Identification & Grouping:** Layered Windows process list, Service Control Manager service mapping, executable metadata, and packaged-app identity. Shared bindings (e.g. `svchost.exe`) are grouped truthfully and categorized under Background Services with local search.
- **Search-First Command Palette:** Live filtering, structured filters (`port:`, `pid:`, `process:`, `framework:`, `type:`, `protocol:`, `transport:`, `status:`), exact numeric port availability check, and `>` command mode.
- **Floating Mobile Canvas (`Win + Alt + M`):** Single native top-level window hosting an isolated, demand-loaded WebView2 Evergreen preview in a separate child process (`--canvas`). Includes iPhone 16, Pixel 8, and iPad responsive presets, portrait/landscape rotation, scale invariance (`50%`, `75%`, `100%`, `Fit`), always-on-top, and viewport-only clipboard screenshots.
- **Free Port Finder:** Editable local TCP port availability check (`1–65535`) with owner inspection and bounded nearby alternatives.
- **Port Watch:** Create, pause, resume, and remove persistent or one-time watches for occupied, free (`Notify when free`), and owner-change events with Windows tray balloon notifications while closed and coherent quiet-mode baselines.
- **Developer Tools & Workspace Integration:** Native Port Alias editor (`.portpeek` / `portpeek.json`), Toolchain & PATH Radar, Ephe session verification, Quick Share Details, Editor & Terminal integration (VS Code, Cursor, Antigravity, Visual Studio, Zed), opt-in privacy-safe Recent Development History (disabled by default, coalesced writes, opaque keys), and presentation-only exclusions.
- **Personalization & Safe Settings Backup:** Versioned `PreferencesV2` schema with legacy migration, customizable global shortcuts with click-to-record editor and conflict rollback, bounded JSON export/import with preview, and explicit default reset preserving workspace aliases and projects.
- **Upgraded Per-User NSIS 3.13 Installer & Uninstaller:** No Administrator required, cooperative `WM_CLOSE` shutdown (never force-kills), `IShellLinkW` shortcut ownership verification, `THIRD-PARTY-NOTICES.txt`, and explicit optional user-data removal checkbox (unchecked by default).

### Improved & Fixed
- **Safety-First Process Controls:** Every stop action validates stable process identity (`PID` + creation time) and fresh listener ownership, presents an impact preview, attempts graceful shutdown first, and requires separate explicit confirmation before forcing termination. Notifications never terminate processes.
- **Exact Tunnel Destination & Containment:** Managed `cloudflared` Quick Tunnels require explicit consent for the exact resolved endpoint, mandatory pre-launch revalidation, and Win32 Job Object containment. No silent provider fallback or automatic package installation.
- **LAN Sharing & QR Codes:** Interface selection, honest loopback-only guidance (no misleading LAN QR for `127.0.0.1`), IPv6 bracketing, and crisp integer-scaled QR rendering.
- **Asynchronous Passive Discovery:** Off-UI-thread discovery with zero hidden HTTP polling and separated dev/QA/fixture hooks excluded from distributed production builds.
- **Security Hardening:** Enabled `/DYNAMICBASE`, `/NXCOMPAT`, and `/HIGHENTROPYVA` linker protections; replaced stale README/SECURITY claims with accurate measurements and disclosures.

---

## [0.2.1] — 2026-08-18

Prior release in the `0.x` series (see [GitHub Releases](https://github.com/i-ayushsingh/PortPeek/releases/tag/v0.2.1)).

## [0.2.0] — 2026-08-18

Prior release in the `0.x` series (see [GitHub Releases](https://github.com/i-ayushsingh/PortPeek/releases/tag/v0.2.0)).

## [1.0.0] — 2026-08-15

Historical tag preserved untouched (see [GitHub Releases](https://github.com/i-ayushsingh/PortPeek/releases/tag/v1.0.0)).
