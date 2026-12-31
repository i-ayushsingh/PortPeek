#pragma once

#include <string>

namespace PortPeekUi {

// Renders all 24 Batch 3 verification PNG screenshots using the production
// BuildFlyoutScene + D2DRenderer + DrawScene pipeline with isolated in-memory
// test fixtures. Never modifies user settings, processes, or network state.
// Returns 0 if all screenshots succeeded, nonzero otherwise.
int RenderBatch3Screenshots(const std::wstring& outputDir);

// Renders all 13 Batch 3.5 verification PNG screenshots using isolated
// multi-source identification fixtures (Windows services, restricted process,
// grouped bindings, desktop app metadata, dark/light tooltips, positioning prefs).
int RenderBatch35Screenshots(const std::wstring& outputDir);

// Renders all 20 Batch 5 verification PNG screenshots covering LAN/QR,
// Public Tunnel lifecycle states (fixture-driven), Toolchain Radar, Port Aliases,
// Ephe integration, Browser Settings, and Light theme.
int RenderBatch5Screenshots(const std::wstring& outputDir);

// Renders all 11 Batch 5.5 verification PNG screenshots covering Alias Editor,
// exact tunnel destination/consent/missing/replacement, fake-provider states, and Ephe unavailable.
int RenderBatch55Screenshots(const std::wstring& outputDir);

// Renders all 25 Batch 6 verification PNG screenshots covering OLED theme, density,
// Free Port Finder, Port Watches, Recent History, Editor Selection, Quick Share,
// Command Palette, Preferences sub-panels, Accent/Shortcuts/Exclusions, Import/Export/Reset.
int RenderBatch6Screenshots(const std::wstring& outputDir);

// Renders all 15 Batch 6.5 verification PNG screenshots covering editable Free Port Finder,
// Watch create/event/management, Exclusions create/active, Shortcut recording/conflict,
// Custom accent swatches, History management, Editor preferences, Command palette,
// Settings import preview, and OLED Compact density.
int RenderBatch65Screenshots(const std::wstring& outputDir);

} // namespace PortPeekUi
