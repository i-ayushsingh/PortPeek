# PortPeek Design Direction

Status: provisional Phase 1 concept, subject to design review and usability testing. It does not claim the current GDI flyout implements these values. The palette is an initial dark-theme direction supplied for the overhaul; light theme and contrast validation are still to be finalized.

## Design principles

- **Calm, quick, native.** The frequent path is search, select, act. Avoid dashboard density, ornamental gradients and glass where it harms legibility.
- **One primary object at a time.** A service row is the subject; actions appear in context with a clear target. Global tools are visually distinct.
- **Restraint creates hierarchy.** Mostly neutral surfaces; color communicates status or risk, not decoration. Typography, spacing and alignment should do most of the work.
- **Truth over certainty theater.** Inferred framework/project labels use subtle provenance; errors/stale targets are visible, not hidden behind a vanished row.
- **Keyboard is a first-class input.** Selection, search, commands and dismissal all work without a pointer; focus is always visible.
- **Motion serves orientation.** Short transitions explain opening, selection or panel change; honor reduced-motion preferences.

References are interaction/quality inspiration only: Raycast (search/commands/action bar), EarTrumpet (compact tray controls), Linear (typographic restraint), PowerToys (modular independent configuration), DevToys (contextual tools), LocalCan/OrbStack (service/share clarity), Responsively/Polypane (device controls), iStat/Stats (compact expandable monitoring). Do not copy branding/assets/code.

## Information hierarchy

1. **Immediate state:** search entry and a small count/state for active project services; connection/refresh state only when relevant.
2. **Active/pinned services:** the main list. Rows prioritize port, readable name, process/framework and status; secondary technical details move to details panel. Pinned items retain position across refresh.
3. **Contextual action bar:** shows actions for the selected service, with primary safe action (Open), secondary actions, and destructive action separated. Keyboard shortcut hints where established.
4. **Sections below:** running tunnels, background services and quick tools are collapsed/secondary by default. Expansion retains scroll/selection.
5. **Utilities/preferences:** open dedicated windows for Canvas, Radar and advanced settings; tray contains only quick preferences/entry points.

Tunnel state must remain visible while active even when the main list changes. Background counts may be shown without flooding the list; no equally weighted command wall.

## Navigation principles

- Surfaces are contextual panels reached from a selected service; back returns to same query, selection and scroll.
- Route depth stays shallow. Port row -> details/actions -> confirmation is a clear stack. Do not reproduce old arbitrary submenu depth.
- Esc closes transient popup/picker first, then panel, then flyout; it never destroys a service. Backspace edits search when a text field has focus, not an accidental global navigation command.
- Focus moves with the visible selection and is restored after closing a modal/detail panel. A destructive confirmation opens with Cancel focused unless the action is safe/undoable.
- Global tools are not mixed into a service's action list. A command/search palette may surface them later only under an approved capability.

## Tray anchoring and window behavior

The popover is an anchored tray utility, not a floating window that happens to appear near the taskbar.

- **Anchor source:** prefer the actual notification icon rectangle from the supported shell API; validate it belongs to the current display/tray state. A click point/cursor is fallback, not a replacement for learned icon geometry. A command/hotkey with no icon anchor uses a deliberate tray-corner policy for the display containing the pointer.
- **One layout resolver:** all flyout height changes route through the same placement computation using the retained anchor, live work area and DPI. Do not recompute with a different vertical rule for submenus.
- **Placement:** align the popover edge/arrow to the icon where space allows and clamp fully inside the monitor work area with margin. If it cannot fit, choose an alternative side; never hide labels because the window left the display. Preserve at least one visible arrow/anchor to explain position.
- **Taskbar forms:** handle bottom/top/left/right, auto-hide, multi-monitor and negative virtual coordinates. The shell icon rect, not a heuristic comparing work area, is primary evidence. Fallback must be reasonable when shell geometry is unavailable.
- **Dismissal:** outside click/focus loss and tray click both route through one state machine. Repeated synthetic select/button events are normalized by event semantics/debounce tied to the same gesture, not blind 350 ms suppression of legitimate input. Explorer restart re-registers and closes/reanchors safely.
- **Sizing:** fixed max/min widths; height fits content up to work-area cap. Width changes between related surfaces are avoided. Animations never alter stored content geometry.
- **Override menus/panels:** a context picker can open as a compact anchored surface or an in-place panel with clear Back; whichever is chosen has one position/focus/dismissal policy.

## Responsive sizing and density

- Initial flyout width target **400–420 logical pixels**, pending usability testing with real content and localization.
- Define spacing scale (for example 4/8/12/16/24 DIPs) and a small set of row paddings; do not duplicate arbitrary values per screen. Baselines are proposals, not current measurements.
- Standard list rows display essential identification and one meta line; extra values wrap or move into details. Right-side status should have a reserved, measurable column, not squeeze the name to nothing.
- Panel max height adapts to available work area; scroll is keyboard accessible with a real visual thumb/position. Do not use an overflow scrollbar as a substitute for information hierarchy.
- Long URLs, paths, labels and localized strings have an intentional policy: ellipsis with full value available in details/copy for secondary fields; never ellipsize a destructive action's target context. Technical values may wrap at safe delimiters.
- At high DPI/large text, layout measures content; row heights may grow or details relocate. No fake "DPI awareness" with unscaled pixel constants.

## Accessibility and keyboard interaction

- All rows/actions are accessible controls with role/name/state/action via UI Automation or equivalent; virtualized/custom elements expose selection/focus/expanded/busy/error states.
- Complete keyboard path: global hotkey/visible tray activation -> search focus -> arrow selection (with Page/Home/End as appropriate) -> Enter primary action -> context menu/action bar shortcut (e.g. documented `Ctrl+K` only if tested) -> Escape dismissal. Keys must not conflict with IME or text editing.
- Search is a real editable control with caret, selection, clipboard, IME and accessibility semantics. Filtering announces/indicates result count without moving focus off the field.
- Visible focus ring on every focusable surface, hover distinct from selected, pressed state, disabled reason accessible, danger action never only color-coded. Contrast checked in both themes and high contrast; minimum target sizes.
- Screen-reader test: open/close, filtered count, selected row details, action results and confirmations. Tooltips supplement, never carry essential unique information inaccessible elsewhere.
- No color-only health/status; pair icon/text/shape. No emoji as the only icon/semantic carrier where glyph coverage varies.

## States and feedback

| State | Design behavior |
|---|---|
| Empty | Concise explanation and available next step (e.g. start a dev server); keep search/refresh/settings reachable |
| Loading | Show cached values first; subtle busy treatment for refreshing work; avoid full-screen spinner or blocking the surface |
| Error | Inline, scoped to the owner of failure (probe unavailable, config invalid, port vanished), with reason and safe retry/action where useful |
| Success | Brief, quiet confirmation tied to action (copied, opened, stopped); no modal victory state |
| Stale/vanished | Explicit row state; invalidate actions and offer refresh rather than target another process |
| Destructive confirmation | Name target/process/listener impact, list shared ports, clarify forced vs graceful, describe uncertainty; Cancel default |
| Partial result | Keep failed targets visible with reasons; never summarize all as success |
| Public exposure | Persistent, unambiguous target/provider/visibility and Stop control; two-step if external exposure or installing/running package |

## Motion

Use short, restrained transitions for popover entrance, detail panel change and progress/refresh status. Avoid continuous decorative animation. Respect Windows animation/reduced-motion settings. No transition may delay keyboard activation or cause a second click to reopen a dismissed window. Reduced motion uses immediate state changes without changing layout bounds.

## Theme and color

Initial dark theme direction (from the approved brief):

| Role | Value |
|---|---|
| Background | `#111113` |
| Elevated surface | `#19191C` |
| Hover | `#232326` |
| Selected | `#29292D` |
| Border | `#303034` |
| Primary text | `#F4F4F5` |
| Secondary text | `#A1A1AA` |
| Success | `#65C98B` |
| Warning | `#E5B567` |
| Destructive | `#F87171` |

- Use a neutral light palette with equivalent roles and validate text/icon contrast (WCAG AA for normal text as a baseline; stronger for small secondary technical values). Do not assume supplied dark values pass every role/usage without checking.
- Prefer solid neutral surfaces; Windows 11 backdrop/materials are subtle window chrome, not a reason to reduce text contrast or paint opaque over them inconsistently. No excessive glass, gradients, glow or decorative cards.
- Status text/icon color may use semantic colors; primary labels stay neutral. High-contrast mode maps to system colors/semantics rather than forcing brand colors.
- Windows accent may mark focus/selection/primary interaction, but core meaning must not depend on it. Windows accent isn't yet an approved required palette source.

## Typography and iconography

- UI: **Segoe UI Variable** with reliable Segoe UI/system fallbacks; semibold for primary identifiers/section titles, regular for metadata, sparing emphasis.
- Technical values (ports, URLs, paths, PIDs, versions): **Cascadia Mono** or installed equivalent monospace (Consolas fallback), with clear size/weight hierarchy. No monospace paragraphs.
- Initial type roles are provisional: e.g. 13–15 px text/DIP equivalents, secondary 11–12 at adequate contrast, headings modest. Validate at 100–200% DPI and text scaling; don't hardcode pixel baselines without DirectWrite mapping.
- Use one coherent vector icon family (Windows UI/Segoe Fluent/MDL2 or licensed alternatives) and a small semantic mapping. Do not mix emoji, old glyphs and unrelated symbols for the same concept. Icons align optically to text and have consistent stroke/weight.

## Component inventory (initial)

| Component | Required states/behavior |
|---|---|
| Popover frame | Anchored, rounded/corners, material, resize policy, focus trap/return, min/max bounds |
| Search field | Placeholder, text/caret/selection, clear, no-results, keyboard/screen-reader |
| Service row | Primary label, port, secondary metadata, status/inferred badge, hover/selected/focus, pinned/vanished, context action bar association |
| Section/group header | Label/count, expand/collapse, keyboard state, optional status |
| Action bar | Selection-aware commands, shortcut labels, primary/secondary/destructive separation, pending/disabled reason |
| Contextual action/panel | Back, focus/selection preservation, scrolling, operation result, confirmation |
| Button/icon button | Rest/hover/pressed/focus/disabled/pending; accessible name |
| Confirmation/result surface | Target and impact, cancel/default emphasis, partial/failed details |
| Status badge | Text/glyph + semantic tone, inferred/verified distinction |
| Scrollbar/scroll container | Mouse wheel, keyboard paging, thumb visible for overflow, no hidden essential content |
| Picker (port/browser/device) | Searchable if long, selected state, cancel/back, keyboard navigation |
| Notification/balloon | Stable semantic event, safe action only; no destructive delayed target |
| Toolbar (Canvas/Radar) | Native device/window controls, integrated geometry, focus/state, no unowned orphan |
| Dedicated utility window | Standard resize/move/minimize/close, state restoration, DPI/monitor awareness |

This inventory is a starting point for design review. It does not authorize a generic framework before the first real views need shared behavior.
