#pragma once

// Deterministic Batch 6 automated test suite covering:
// - Free Port Finder (fake checker + live ephemeral Win32 bind check)
// - Port Watch (transitions, suppression, cooldown, partial failure, persistence)
// - Local Dev History (opt-in default, retention, age expiry, privacy stripping)
// - Editor & Terminal integration (Unicode/spaced paths, safe quoting)
// - Quick Share Details formatting
// - Enhanced Command Palette discovery & ranking
// - Preferences, OLED theme contrast, density, accents, shortcuts, exclusions
// - Settings JSON Import/Export/Reset safety & validation
// - Carry-forward mandatory production tunnel revalidation

int RunBatch6Tests();
