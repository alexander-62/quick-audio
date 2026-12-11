# Development

## Architecture

`src/backend.cpp` owns Core Audio enumeration, IMMNotificationClient, PolicyConfig
switching, persistent preferences, and shell supervision. `src/panel.cpp` provides
native Windows.UI.Xaml controls through XAML Diagnostics. `src/manager.h` provides
standalone controls, graceful shutdown, and installer preparation.

The DLL is inserted at row 0 of Quick Settings' L1Grid. It measures the native
tile row with the QuickAudio row collapsed. Outputs and microphones share a
compact scroll viewport with a readable minimum height. Its height budget uses
the monitor work area and stays stable through temporary ShellHost resize events,
including media-card layout. QuickAudio settings use the same height budget.
Disabling restores the original row
assignments and explicit height values.

Named IPC objects include the user SID, session namespace, and protocol major
version. Requests have sequence numbers; the UI displays backend-confirmed state.
The shared protocol version is independent of the product's semantic version.
Protocol v7 carries playback state and volume for each output alongside the
backend-confirmed language. The agent lock is shared with version 0.2.7 so two
different panel DLLs cannot be loaded by concurrent agents. The native hook does not
read language preferences from ShellHost's environment or local INI cache. Language
changes increase the state revision; the UI rebuilds translated controls on its
dispatcher once the current command completes. Controls wake the backend after a
preference write so a change does not have to wait for its recovery poll.

The mirror worker owns one WASAPI loopback capture client and a render client for
each additional output on one MTA thread. Each render client uses Windows format
conversion and its own bounded queue. When it offers rate adjustment, its sample
rate follows the queue depth to account for separate clocks. A render failure
removes that output while the other render clients keep running. A default output
change restarts capture on the new endpoint.

The Sound output page places a native slider group above the mixer header when
at least two outputs are selected. Sliders write only to their own endpoint.
The agent identifies those writes with an event-context GUID. A Windows master
volume change on the default output scales the selected endpoints using stored
ratios. An individual volume change establishes a new balance.

`build/language-ipc.exe`, built by `tests/build-language.cmd`, exercises the live
agent with a client profile deliberately set to a different language. It restores
the original language and verifies unchanged audio defaults, aliases, and visibility.

Preferences are UTF-16 INI data under LocalAppData, keyed by endpoint ID. Original
system names and custom display names remain separate. Aliases are limited to 255
characters; control characters are rejected. Empty aliases restore system names.

The progress indicator occupies a fixed slot; busy/idle does not add or remove rows.
Device connections or intentional visibility changes can legitimately change height.

## Commands

| Command | Purpose |
| --- | --- |
| `--settings` (default) | Open the standalone control window |
| `--updates` | Open controls and start a user-requested update check |
| `--run` | Run the background agent without a console |
| `--stop` | Gracefully stop the agent and remove its UI |
| `--autostart` | Enable startup for the current user |
| `--remove-autostart` | Remove startup |
| `--version` | Print the product version |
| `--list` | Enumerate active endpoints and current defaults |
| `--check` | Reassign current defaults to themselves and confirm all roles |
| `--prepare-update` | Installer-only: stop and release our loaded shell DLL |

`--prepare-update` closes only same-session ShellHost processes containing a
QuickAudio.Hook DLL loaded from the invoking executable's installation directory.
This releases Windows' DLL file lock for updates and clean uninstall.

## Release procedure

1. Run `scripts/set-version.ps1 -Version X.Y.Z` and update CHANGELOG.md.
2. Build, run smoke checks, package, and complete Windows integration checks.
3. Commit reviewed source and documentation; never commit user settings or logs.
4. Add bilingual release notes at `docs/releases/X.Y.Z.md`.
5. Push a release commit to `main` with a message beginning `Release `.
   GitHub Actions builds, tests, and packages first. Its publication job creates
   a draft release at the exact commit, uploads the installer, portable ZIP, and
   SHA256SUMS.txt, verifies asset sizes and digests, then publishes it as latest.
   Ordinary commits and pull requests only build; they do not publish releases.

The manual updater in `src/updater.h` uses WinHTTP and Windows.Data.Json. It accepts
stable numeric three-part tags only, matches the exact x64 installer asset and
repository download URL, and requires the GitHub asset's SHA-256 and exact size.
Redirects are followed manually through a small HTTPS GitHub/CDN allowlist.
Requests have timeouts, total download limits, and no authentication or cookies.
SHA-256 is verified before writing and again from a read-locked file before launch.
Network work runs on worker threads; no requests occur in the audio agent's loop.
IPC request 8 opens `--updates` in a separate process so ShellHost does not make requests.
Portable installations open Releases rather than overwrite their running folder.

`tests/build-updater.cmd` and `build/updater-test.exe` test metadata and validation.
`build/updater-test.exe --live` additionally checks GitHub and downloads/verifies
the current installer without executing it; its temporary download is removed.

Keep the Inno Setup AppId stable across releases
so installing a later version updates the existing per-user product.

## Preference diagnostics

IPC request 10 refreshes `QuickAudio-diagnostics.txt` and opens the running agent's
DataDir. The report uses that process's exact SettingsFile and current endpoint
snapshot. Its absent-ID section includes inactive devices as well as possibly
changed IDs; it is not an automatic alias migration.
