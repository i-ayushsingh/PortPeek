# PortPeek Batch 6.5 Progress — Functional Completion & Production Wiring

Scope: Targeted corrective batch completing every partial Batch 6 production UI workflow, runtime preference wiring, Windows watch-notification delivery, history write coalescing & privacy sanitization, custom accent picker, shortcut reassignment with conflict rollback, exclusions creation/management, and visual polish.
Result: **COMPLETE — 791/791 automated checks passed, CTest 8/8 passed (11.11 s), 15/15 screenshots rendered & visually inspected, isolated `--qa-isolated` smoke + 10 s idle CPU verified alongside preserved user `PID 58240`.**

## Findings Confirmed & Fixed

1. **Hardcoded `RegisterHotKey` calls (`src/tray.cpp`):** Confirmed hardcoded `Win+Alt+P` / `Win+Alt+M` and missing shortcut-capture UI. Added `ApplyShortcutBindings()` (pair validation, unregister/register transition, automatic rollback on OS conflict), `OpenShortcutEditorDialog(bool isCanvas)` (subclassed `EDIT` capture — zero keyboard hooks), per-binding enable/disable and reset-default actions, and dynamic Canvas shortcut display in `BuildGlobalCommands()`.
2. **Free Port Finder fixed target `3000` (`src/tray.cpp`, `src/ui/flyout_presenter.cpp`):** Confirmed `NavFreePortFinder` defaulted to `3000`. Added `OpenFreePortInputDialog()` (editable numeric input, keyboard entry & paste, Enter to check, 1–65535 validation), exact numeric search passthrough (`CheckFreePortAction`), `InspectFreePortOwner` navigation to `ServiceDetails`, and `Copy requested port` + nearby alternatives.
3. **Port Watch hardcoded rule (`src/tray.cpp`, `src/core/port_watch.{h,cpp}`):** Confirmed `ActionId::WatchPort` silently created a hardcoded `BecomesAvailable` persistent watch. Added `OpenCreateWatchDialog()` (port, TCP/UDP, event kind, one-time/persistent, duplicate rejection), `RemovePortWatch`, and `HasWatch()`.
4. **Watch notification delivery & quiet mode (`src/tray.cpp`, `src/core/port_watch.cpp`):** Confirmed `OnDiscoveryUpdate()` only called `ShowFeedback(... notes.front().title ...)`. Now ALWAYS calls `m_watches.Evaluate(..., suppressDelivery)` so baselines stay coherent in quiet mode without stale spam or silent one-time expiration while suppressed. Delivers native Windows tray balloons via `ShowToastNotification()` even when closed, grouping simultaneous multi-port events so zero events are dropped. Balloon clicks open refreshed `NotificationReview` (never terminate processes).
5. **Exclusions missing add/clear workflows (`src/tray.cpp`, `src/core/user_preferences.{h,cpp}`, `src/ui/flyout_presenter.cpp`):** Added `NormalizeExclusionAppName()`, `AddExclusionRule()` (validation, basename normalization, duplicate prevention), `OpenAddExclusionDialog()` (app & port), `ActionId::HideApp`, `ActionId::HidePort`, confirmed `ClearAllExclusions`, live filtering in main view & search (with `"N service(s) hidden by exclusions — Manage"` banner), preserving presentation-only semantics.
6. **Custom accent color (`src/tray.cpp`, `src/ui/components.cpp`, `src/ui/flyout_presenter.cpp`):** Replaced neutral placeholder icons with real rounded color swatches (`hasColorSwatch`/`swatchRgb`) and wired `PickCustomAccent` to native `ChooseColorW` with WCAG contrast warning (< 3.0:1 against current theme background).
7. **History write amplification & privacy (`src/core/dev_history.{h,cpp}`, `src/tray.cpp`):** Confirmed Batch 6 called `SaveDevHistoryRaw()` every sweep. `RecordObservation()` now returns `bool` coalescing identical sweeps (`kTimestampCoalesceSec = 300 s`): **100 identical sweeps → exactly 1 write**. Added `MakeOpaqueAssociationKey()` (`dev-<FNV1a64>:<port>`) and `SanitizeFriendlyName()` stripping paths, schemes, credentials, and `?`/`#` tokens. Disabling history with saved entries prompts to delete.
8. **Runtime preference wiring (`src/services/discovery_coordinator.{h,cpp}`, `src/tray.cpp`, `src/ui/flyout_presenter.cpp`):**
   - `RefreshPreset` now updates `DiscoveryCoordinator::SetIntervals(visibleMs, hiddenMs)` live and on init/import/reset.
   - `SortOrder` now sorts foreground rows (`DefaultGrouping`, `PortNumber`, `ProjectName`, `RecentlyObserved`).
   - `ShowBackgroundServices` and `ShowUdpBindings` now filter displayed views live.
   - `AnimationsEnabled` now gates all animations via `EffectiveReducedMotion()`.
   - `NotificationCooldownSec` and `HistoryMaxEntries`/`MaxAgeDays` are now editable via `CycleNotificationCooldown` and `CycleHistoryRetention`.
   - `ToggleSound` syncs `m_prefs.soundEnabled`; `ApplySettingsImport` / `ConfirmResetSettings` sync theme, anchor, history, refresh intervals, and hotkeys.
9. **Visual polish (`src/ui/components.cpp`, `src/ui/flyout_presenter.cpp`):**
   - Fixed footer toast pill bleeding behind footer text by moving the toast pass **after** footer rendering with a matching opaque background mask (`05-watch-management.png` re-verified crisp).
   - Tightened `EditorPicker` subtitle right bound away from green checkmark (`12-editor-preferences.png`).
   - Real rounded color swatches on all accent preset rows (`10-custom-color.png`).

## Complete Production Wiring Matrix

| Feature | UI Entry / Panel | Command / ActionId | Production Handler | Domain / Persistence | Status |
|---|---|---|---|---|---|
| Free Port Finder | Dev Tools, `> free`, numeric search, `CheckFreePort` | `NavFreePortFinder`, `OpenFreePortInput`, `CheckFreePortAction`, `InspectFreePortOwner`, `CopyPortNumber` | `tray.cpp` + `OpenFreePortInputDialog` | `free_port.{h,cpp}` + `free_port_win32.{h,cpp}` | Complete |
| Port Watch create/manage | Dev Tools, `> watch`, `WatchPort` | `NavPortWatches`, `OpenCreateWatchDialog`, `TogglePortWatchPause`, `RemovePortWatch` | `tray.cpp` + `OpenCreateWatchDialog` | `port_watch.{h,cpp}` + `SavePortWatchesRaw` | Complete |
| Watch notifications | Passive `OnDiscoveryUpdate` | Tray balloon + `NIN_BALLOONUSERCLICK` | `ShowToastNotification` + grouped multi-event | `port_watch.cpp` (`suppressDelivery` coherent baseline) | Complete |
| History opt-in/manage | Dev Tools, `> history`, Advanced | `ToggleHistoryEnabled`, `CycleHistoryRetention`, `RemoveHistoryEntry`, `ClearDevHistory` | `tray.cpp` | `dev_history.{h,cpp}` (coalesced, opaque key, prompt-on-disable) | Complete |
| Editor & workspace | Service menu, `EditorPicker` | `OpenInVsCode`, `OpenWithEditor`, `LaunchWithEditor`, `OpenWorkspace`, `OpenInTerminal`, `CopyWorkspacePath` | `tray.cpp` | `editor_integration.{h,cpp}` + `free_port_win32.cpp` | Complete |
| Quick Share Details | Service menu | `CopyServiceDetails` | `tray.cpp` | `service_share.{h,cpp}` | Complete |
| Command Palette & filters | Main search box (`>`, numeric, `key:val`) | `BuildGlobalCommands`, `SearchServices` | `flyout_presenter.cpp` + `tray.cpp` | `search_and_actions.{h,cpp}` | Complete |
| Themes / Density / Motion | Appearance, `> theme` | `SetTheme*`, `SetDensity*`, `ToggleAnimations` | `tray.cpp` (`EffectiveReducedMotion`) | `design_tokens.{h,cpp}` + `PreferencesV2` | Complete |
| Accent & Custom RGB | Appearance | `SetAccentPreset`, `PickCustomAccent` | `tray.cpp` (`ChooseColorW` + contrast warning) | `design_tokens.cpp` + `PreferencesV2` | Complete |
| Refresh / Visibility / Sort | Discovery | `SetRefreshPreset`, `ToggleShowBackground`, `ToggleShowUdp`, `SetSortOrder` | `tray.cpp` (`SetIntervals`) + `flyout_presenter.cpp` | `discovery_coordinator.cpp` + `PreferencesV2` | Complete |
| Exclusions | Discovery, service menu (`HideApp`/`HidePort`) | `OpenAddExclusionAppDialog`, `OpenAddExclusionPortDialog`, `RemoveExclusionRule`, `ClearAllExclusions` | `tray.cpp` + `OpenAddExclusionDialog` | `user_preferences.{h,cpp}` (`AddExclusionRule`) | Complete |
| Notifications & Sound | Notifications | `ToggleWatchNotifications`, `ToggleServerNotifications`, `ToggleSound`, `ToggleQuietMode`, `CycleNotificationCooldown` | `tray.cpp` | `PreferencesV2` + legacy mirror | Complete |
| Shortcuts | ShortcutsSettings, `> shortcuts` | `EditShortcut*`, `ToggleShortcut*`, `RestoreShortcut*`, `ToggleHotkey` | `tray.cpp` (`ApplyShortcutBindings` + `OpenShortcutEditorDialog`) | `user_preferences.{h,cpp}` + Win32 `RegisterHotKey` | Complete |
| Import / Export / Reset | Advanced, `> export/import/reset` | `ExportSettingsJson`, `ImportSettingsJson`, `ApplySettingsImport`, `ConfirmResetSettings`, `CopyDiagnostics` | `tray.cpp` (`comdlg32` + preview + confirm) | `user_preferences.{h,cpp}` + `config.cpp` | Complete |

## Enum Audit

- **Unhandled `ActionId` values in `src/tray.cpp`:** `0`
- **Unhandled emitted `SceneCommand` values in `src/tray.cpp`:** `0` (7 unemitted legacy/alias names remain in `components.h`: `FocusSearch`, `OpenServiceDocs`, `ExecuteGlobalCommand`, `AddPortWatch`, `SetPreferredEditor`, `CopyServiceDetailsAction`, `CopyWorkspacePathAction`)

## Artifacts

- Batch Release EXE: `out\batch6.5\PortPeek-batch6.5.exe` — **1,789,952 bytes (1.707 MB < 2 MB)**, SHA-256 `FFD7371F8C5A2FB5B20FCC6E94E78615A2F238098974507A235DBC3673D071CF`
- CMake Release EXE: `out\batch6.5-cmake\Release\PortPeek.exe` — **1,777,152 bytes (1.695 MB < 2 MB)**, SHA-256 `1D3783BAD94E2EED33CE6A9225A90330D055BD8F63C9BACA72AFA19155475814`
- Screenshots (15/15 PNGs, fixture-based): `out\batch6.5\screenshots\01-free-port-editable.png` through `15-oled-compact.png`
- Isolated `--qa-isolated` live smoke (prior to components-only toast-order edit): `QA_PID=59792`, `PRIV_MB=29.92→30.68`, `WS_MB=55.37→56.92`, `HANDLES=1091→1111`, `IDLE_10S_CPU_MS=125` (incl. 2 visible 5s sweeps), `CLOSED_WINS=3`, `CLEAN_EXIT=True`, `EXIT_CODE=0`, `USER_58240_ALIVE=True`
- All 12 prior executables verified byte-for-byte unchanged
- `git diff --check`: exit `0`
- Public version unchanged: `0.2.1.0`

## Remaining Manual Checks (Genuinely Requiring Human / Live OS Environment)

- Live modal dialog click-through in interactive desktop (`OpenFreePortInputDialog`, `OpenCreateWatchDialog`, `OpenAddExclusionDialog`, `OpenShortcutEditorDialog`, `ChooseColorW`, `GetSaveFileNameW`/`GetOpenFileNameW`)
- Live tray balloon delivery & `NIN_BALLOONUSERCLICK` while flyout is closed (requires non-QA tray icon after user `PID 58240` exits)
- Live `cloudflared` public tunnel against an authorized disposable server
- Physical phone LAN QR scan across Wi-Fi/VPN/firewall
- Live Ephe application session detection & launch
- Narrator/NVDA accessibility traversal, mixed-DPI multi-monitor dragging, and real Windows High Contrast toggle
