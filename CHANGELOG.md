# Changelog

## 0.3.0 — 2026-12-21

- Select several Windows audio outputs with checkboxes in Win+A, including compatible Bluetooth speakers.
- Adjust selected speakers individually on the Sound output page. The Windows master slider scales their levels proportionally.
- Scroll outputs and microphones in one compact list while keeping the native Quick Settings tiles visible.
- Refresh the Windows list of active outputs and microphones from QuickAudio settings.

## 0.2.7 — 2026-10-13

- Reject missing settings paths instead of falling back to a relative settings.ini.
- Flush and verify device alias/visibility writes before acknowledging requests; failed writes cannot report success with a zero Win32 error.
- Detect unreadable settings rather than show all preferences as defaults.
- Log dated settings paths, executable paths, and endpoint IDs with aliases/visibility on changes.
- Generate QuickAudio-diagnostics.txt from the active agent; Settings folder opens that agent's folder and refreshes the report.
- Test Unicode/quoted names and visibility across a separate process, locked/missing files, deletions, and missing LOCALAPPDATA.

## 0.2.6 — 2026-10-12

- Roll back the adaptive layout changes from 0.2.4/0.2.5 after reports of the panel disappearing on hover.
- Remove LayoutUpdated-driven visual-tree measurement, native row-minimum changes, and the shared adaptive viewport.
- Restore the 0.2.3 sizing behavior while retaining the compact gear, settings-only Also for calls, and language synchronization.
- Native tile clipping with media playback may remain; no desktop verification is claimed.

## 0.2.5 — 2026-10-12

- Measure native child content and caption bounds instead of preserving only already-clipped row heights.
- Expand native row minima to fit visible tile captions and subtract the extra height from the audio viewport.
- Retain measured reservations across layout passes to prevent shrinking back to clipped sizes.
- Add regression tests for a two-row tile viewport with overflowing captions.

## 0.2.4 — 2026-10-12

- Move Also for calls into settings and put a smaller gear beside Output devices.
- Reserve the measured native row heights so injected controls do not squeeze system tiles.
- Bound both custom pages by a shared scroll viewport, accounting for monitor work area, scaling, and vertically adjacent cards.
- Recalculate on layout changes; restore native row minima and heights on removal.
- Add layout-budget regression checks for media-card presence, small screens, and DPI conversion.

## 0.2.3 — 2026-10-12

- Fix language synchronization between controls and the native Quick Settings panel.
- Publish the selected language through IPC rather than reading ShellHost's local settings path.
- Wake the backend immediately when controls change the language; rebuild panel labels without restarting.
- Add regression checks with different backend/client settings paths and language restoration.
- Bump the IPC protocol to v4 for the new confirmed language field.

## 0.2.2 — 2026-10-12

- Manual Automatic / Русский / English language selectors below startup in controls and panel settings.
- Persist the selected language and refresh both interfaces without restarting or changing audio defaults.
- Test language overrides, automatic fallback, persistence, external changes, and preservation of aliases.

## 0.2.1 — 2026-10-11

- Russian and English panel, controls, accessibility labels, and update messages.
- Select Russian for a Russian Windows display language; fall back to English otherwise.
- Explain the existing GPL-3.0-or-later redistribution terms in both READMEs.
- Include English and Russian documentation in installer and portable packages.

## 0.2.0 — 2026-10-11

- Manual update checking in controls and an entry point in the inline panel settings.
- Background installer download with exact release asset size and SHA-256 validation.
- Stable semantic version comparison, HTTPS GitHub/CDN restrictions, bounded requests.
- Installer handoff preserving preferences; portable copies open the release page.
- Update validation tests in CI; display scaling applied to the control window.

## 0.1.1 — 2026-10-11

- Compact, single-line device settings: visibility checkbox, display name, and pencil button.
- Rename in place; the pencil becomes a save checkmark. Enter saves and Esc cancels.
- Keep the row height unchanged while editing and retain input when saving fails.
- Use C++20 for compatibility with current MSVC and isolate portable packages by version.

## 0.1.0 — 2026-10-11

First public release.

- Native audio output and microphone lists above the Windows Quick Settings controls.
- Device visibility preferences and custom display names.
- Contained, scrollable settings page replacing the clipped popup.
- Progress indicator with no panel resize during switching.
- Per-user installer, Start menu controls, and uninstaller.
- Windows startup control in both settings surfaces.
- Visible version numbers, portable package, SHA-256 checksums, and build workflow.

The earlier experimental builds numbered 1.0/1.2 were local prototypes,
not public product releases. Product release numbering starts at 0.1.0.
