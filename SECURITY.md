# Security Policy

## Supported Versions

| Version | Status |
| --- | --- |
| `0.3.0` | Current release (early development, unsigned) |
| `< 0.3.0` | Unsupported |

## Security Model

PortPeek is designed for local-first, least-privilege operation on Windows 10/11 (x64):

- Queries process metadata using `PROCESS_QUERY_LIMITED_INFORMATION` without requiring Administrator privileges.
- Does not auto-elevate, force-kill process trees, or terminate processes from tray notifications. All stop actions require verified process identity (`PID` + creation time), fresh listener ownership, and explicit user confirmation.
- Performs passive discovery only; HTTP/HTTPS verification is an explicit loopback action.
- Public sharing (`cloudflared` Quick Tunnels) requires explicit user consent for the exact resolved destination, validates endpoint ownership before launch, contains child processes inside a Win32 Job Object, and never auto-installs packages or silently switches providers.
- Optional Mobile Canvas runs inside an isolated same-executable child process (`--canvas`) using a dedicated profile under `%LOCALAPPDATA%\PortPeek\WebView2` and never touches your existing browsers or desktop screen pixels.
- Stores preferences in user-scope registry (`HKEY_CURRENT_USER\Software\PortPeek`). No accounts, no cloud sync, no telemetry.

## Reporting a Vulnerability

1. **Do not open a public issue.**
2. Open a [Private Vulnerability Advisory](https://github.com/i-ayushsingh/PortPeek/security/advisories/new) on GitHub.
3. Include reproduction steps, Windows version, PortPeek version, and potential impact.

We aim to acknowledge reports within 48 hours.
