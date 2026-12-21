# Testing

Run `tests/smoke.ps1` after compiling to check runtime/file/build version consistency.
For an installed, running agent, compile `tests/build-integration.cmd` and run
`build/integration.exe`. This temporarily changes one alias, visibility, and startup
state and restores the previous values. It also confirms unchanged audio defaults.
Run it while no one is editing the panel preferences.
GitHub Actions builds and packages on Windows; it does not claim to test a real
desktop Quick Settings panel or connected audio hardware.

## Desktop integration checklist

- Install as a normal user; verify Start menu and Installed apps registration.
- Open Win + A and verify that both selectors precede the standard controls.
- Change the language in controls while the panel exists. Verify translated
  selector headings, inline settings, tooltips, and language selection without
  disabling/re-enabling. Repeat the change from the inline language selector.
- Select an output and microphone; confirm Windows defaults and native selection marks.
- Check that switching does not change panel height.
- Open settings; verify that the heading and first item are reachable at your display scale.
- Rename a device using ✓ and Enter. Clear the name to restore the original.
- Verify that a settings row is single-line until its pencil is clicked, editing
  replaces the label in place, Enter/✓ save, and Esc restores the saved label.
- Hide/show an endpoint, close/reopen the panel, and restart the agent; verify persistence.
- Enable/disable startup in each UI; confirm the current-user Run entry and Windows startup behavior.
- Test communications synchronization both enabled and disabled.
- Disconnect/reconnect USB or Bluetooth endpoints and change defaults in another application.
- Stop/start the agent. Restart ShellHost and the audio service in a controlled test environment.
- Reinstall over a running version, then uninstall; verify file and startup cleanup.
- Check for updates in controls and via the inline settings entry point. Verify
  the up-to-date result, a newer version, offline recovery, and a normal installer
  handoff. Check that portable copies open Releases instead of replacing files.

The public release notes should distinguish completed tests from untested hardware
and OS variants. This project has so far been tested on x64 build 26300.9457.

## Completed for 0.1.0

- Local MSVC build and version smoke checks.
- Real per-user install, reinstall over the running application, and uninstall/reinstall.
- Confirmed removal of executable, DLL, and startup registration during uninstall.
- Preferences retained across uninstall/reinstall; prototype preferences migrated locally.
- Unicode and quoted alias roundtrip, alias restoration, visibility restoration,
  startup toggle/restoration, and unchanged audio defaults through real IPC.
- Native hook activation and row-0 insertion confirmed through diagnostics.
- The earlier prototype's output/microphone switching was confirmed by the user;
  busy-state height stability was measured on the real XAML panel.

Hardware disconnection variants, ARM64, and other Windows builds have not been verified.
The user supplied a screenshot of the contained settings page. The compact rename
interaction introduced in 0.1.1 still needs user visual confirmation.

## Completed for 0.1.1

- Local C++20 build and version smoke checks.
- Updated the running per-user installation from 0.1.0 to 0.1.1.
- Real IPC checks passed: Unicode/quoted alias roundtrip, visibility and startup
  restoration, and unchanged audio defaults.
- Compact rename code reviewed for fixed row height, single-line overflow,
  keyboard cancellation, and completion of the specific save request.

## Completed for 0.2.0

- Local build and version checks; upgrade of the running 0.1.1 per-user installation.
- Stable numeric version comparison and downgrade/prerelease rejection.
- Rejected unrelated URLs, credentials in URLs, non-HTTPS, wrong ports, missing
  SHA-256, changed bytes, and truncated downloads.
- Live GitHub API lookup and installer download with both memory and on-disk
  SHA-256 verification. The downloaded test installer was not executed.
- Cancellation rejected a download before execution.
- Real IPC alias, visibility, startup restoration, and unchanged audio defaults.

The update-window visual check and button-driven installer handoff have not yet
been exercised through UI automation: access approval for QuickAudio timed out.
The normal installer upgrade path was exercised independently and passed.

## Completed for 0.2.3

- Built and installed over the running 0.2.2 installation, preserving English.
- Isolated regression: a Russian client INI cannot override backend-confirmed English.
- Live v4 IPC regression: English → Russian → English → Automatic; verified
  published mode and increasing revision for each command, then restored English.
- Confirmed unchanged audio defaults, aliases, and device visibility throughout.
- Confirmed the hook no longer reads or refreshes language from ShellHost's INI path.

The live IPC checks verify state transport and translation selection. They do not
claim interactive visual confirmation of the native panel's language controls.

## Russian and English interface

On Windows with Russian and English display languages, restart QuickAudio and check
the Win + A panel, device settings, accessibility names/tooltips, control window,
and update success/error messages. Other display languages should fall back to English.
Device names from Windows and user aliases must remain unchanged. Check long messages
and labels at 100%, 150%, and 200% scaling, and recovery after the audio service reconnects.
The existing 0.2.0 release binaries remain Russian-only.


## Manual language selection

Run `tests/build-language.cmd` and `build/language-test.exe` for isolated Windows
profile tests (the real account preferences are not changed).
In both controls and Win + A settings, choose Automatic, Русский, and English.
Confirm labels change without restarting, the settings page stays open, the other
window follows, and relaunching preserves the choice. Automatic follows the Windows
display language. Confirm device aliases, hidden devices, audio defaults, and startup
remain unchanged. Check keyboard operation, screen reader labels, scaling, a failed
settings write, and language changes during an update or audio-service reconnection.

## Device preference persistence

Run `tests/build-preferences.cmd` and `build/preferences-test.exe`.
The test uses a temporary UTF-16 settings file, writes Unicode and quoted names
and visibility for both device flows, then launches a separate reader process.
The child verifies persisted values, clears one alias and hidden flag, and the
parent verifies unrelated microphone values survived. Locked/missing files,
invalid flows, zero Win32 error handling, and missing LOCALAPPDATA are checked.
No real audio defaults or account preferences are modified.

On a desktop, rename/hide devices, click Settings folder, verify the report matches
the displayed state and exact settings file, then reboot and compare endpoint IDs.

## Multiple outputs in Win + A

Run `tests/build-mirror.cmd` and `build/mirror-test.exe` to check frame order,
buffer wraparound, overflow, silent frames, and rejection of the source as a
mirroring target.

With at least three outputs and one microphone, compare the height of the stock
Quick Settings tiles before and after enabling QuickAudio. Scroll over the device
list to reach the microphone, then scroll over the stock tiles. Verify each
viewport moves independently. Repeat at a larger display scale or on a smaller
monitor, and check that opening QuickAudio settings keeps the tile row visible.
Start media playback and reopen Win + A with the media card shown. Verify device
rows remain visible and scrollable as the card appears and disappears.

Connect or disconnect a Bluetooth audio device, then use **Refresh device list**
from QuickAudio settings. Compare the output and microphone lists with the active
devices in Windows Sound settings. Verify QuickAudio confirms the scan and
preserves device aliases, visibility settings and existing active routes.

1. Connect the outputs in Windows. Test two Bluetooth devices, a mixed
   wired/Bluetooth pair, and at least three simultaneous outputs. Confirm that
   Windows and the adapter can stream to the Bluetooth devices concurrently.
2. Play audio on the default output. Use Win + A to check two additional outputs,
   one at a time. Verify that every checked output plays the same audio. Uncheck
   one additional output and verify the other outputs keep playing.
3. Uncheck the Windows default with at least one other output playing. Verify
   Windows moves playback to a remaining checked output and the microphone
   selection is preserved. Uncheck the last output and verify it stays checked
   with a visible explanation. Check Tab, Space and focus after both operations.
4. Disconnect an additional output. Verify the remaining selections keep playing
   and reconnect it. Verify long device names, light and dark mode, high
   contrast, and display scaling at 100%, 150% and 200%.
5. Record a track of isolated clicks with an external recorder near the speakers.
   Compare acoustic separation at the start and after 30 minutes. Include a
   pause/resume and, for Bluetooth headsets with a mic, entering and leaving a call.

## Speaker volume in the sound-output mixer

Run `tests/build-volume.cmd` and `build/volume-test.exe` for ratio, saturation
and zero-level recovery checks. Select two speakers, open `Win + Ctrl + V`, and
check that the speaker sliders appear above the Windows app mixer. Give the
speakers different levels, then move each slider and verify that the other keeps
its level. Move the Windows master and compare both levels to the same scaling
factor. Uncheck a speaker and verify that the remaining device retains its level.
