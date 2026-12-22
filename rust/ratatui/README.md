# musikcube-ratatui

A terminal frontend for the musikcore 4.0 C ABI. It uses the Rust bindings and the installed musikcore plugins. The local library, audio output, and saved playlists use musikcore's normal profile.

## Run from the workspace

Stage a matching musikcore SDK as described in the [bindings README](../bindings/README.md). Set `MUSIKCORE_SDK` to the staged SDK root and make libclang available to bindgen.

From the `rust` workspace on Windows:

```powershell
$env:MUSIKCORE_SDK = (Resolve-Path ../build/sdk).Path
$env:Path = "$env:MUSIKCORE_SDK\bin;$env:Path"
cargo run --locked -p musikcube-ratatui
```

On Linux and macOS:

```sh
export MUSIKCORE_SDK="$(cd ../build/sdk && pwd)"
cargo run --locked -p musikcube-ratatui
```

Use a terminal with alternate screen support. The runtime normally supplies its own plugin directory. Set `MUSIKCORE_PLUGIN_DIR` to use a different directory containing compatible plugins.

## Stage a release build

From the repository root, run `node rust/script/build.js --sdk build/sdk`.
The shared `bin/` directory receives `musikcube-ratatui`
(`musikcube-ratatui.exe` on Windows), the egui app, and their runtime files.

On Windows, launch `bin/musikcube-ratatui-desktop.exe` to try the experimental
desktop window. It draws the fixed-width grid into a double-buffered GDI
bitmap and supports keyboard navigation, mouse input, and resizing.
DirectWrite draws text at gamma 1.0. Opaque cells use ClearType, including
highlighted rows. Text over Acrylic uses grayscale antialiasing. The desktop executable
opens without a console. Enable **transparent background** in Settings to
use dark Acrylic on supported Windows 11 systems. The setting applies
immediately. Pass `--opaque` to force a solid desktop background. Use
`bin/musikcube-ratatui.exe` for the terminal frontend.
Pass `--gdi` to compare plain GDI text, `--direct2d` to use the original
Direct2D renderer, or `--software` to use its software render target.

To build just the desktop executable from the `rust/` workspace, run
`cargo build --locked --release -p musikcube-ratatui --features desktop --bin musikcube-ratatui-desktop`.

## Controls

The app opens in the artist browser. Moving the category selection updates the
track pane. The track view filters as you type and groups album-sorted tracks
under selectable album headers.

Press **n** to see the play queue. For local playback you can append tracks from
different libraries. Each row shows its library beside the title. Mark entries
with **z** and press **Delete** to remove them together. When controlling a
server queue, remove one entry at a time.

| Key | Action |
| --- | --- |
| b / f / t / n / s | Browse, filter, tracks, play queue, settings |
| 1–5 / 6 / d | Browse a category, choose a category, open the directory tree |
| Tab / Shift+Tab / Esc | Move focus forward or backward, or leave the active field or dialog |
| Ctrl+f / Alt+m | Filter browse categories or toggle regex search |
| Enter / Alt+Enter | Play the highlighted track, album, category, or playlist / open its actions |
| z / a / A | Mark tracks, append them, or play them next |
| Del / Ctrl+Up / Ctrl+Down | Remove or move queue or playlist entries |
| X / Alt+s | Clear the queue, or choose track sort order or save the queue |
| Alt+n / Alt+r | Create or rename a playlist |
| I / r | Show track information or set a rating |
| Space or Ctrl+p / Ctrl+x | Toggle playback pause or stop |
| Ctrl+l / v / Ctrl+e | Lyrics, spectrum, equalizer |
| ` / ? / Ctrl+d | View diagnostics, show shortcuts, or quit |

Settings include local folder browsing and indexing, remote connections and playback
destinations, output drivers and devices, ReplayGain, plugins, and equalizer controls.
The C++ TUI also has custom themes and hotkeys, arbitrary metadata browse fields,
plugin-specific configuration panels, Last.fm account linking, locale switching,
and mouse interaction.

## Mouse

Click a row to select it, double-click to play or open it, or right-click for
track and category actions. Use the wheel to scroll the pane under the pointer.
Click or drag a scrollbar on the right edge of a list to jump through it. The
shortcut bar and Settings labels are clickable, and the playback rails support
seeking and volume adjustment.

## Remote library

Open Settings with `s`, activate **library type**, and select **remote**. The
connection form opens automatically. Edit the hostname, metadata and audio
ports, and password. Tab and Shift+Tab move between fields. Enter or Space
toggles TLS and transcoding options or opens their choice menus. Select
**streaming** to play on this machine or **remote** to control playback on the
server. Esc saves and closes the form. Use **configure connection** in remote
Settings to reopen it.

## Diagnostics

Standard error is redirected before the alternate screen opens. The log file
is named `musikcube-ratatui-<pid>-<timestamp>.log` in the system temporary
directory. Press the backtick key to find the exact path and read the latest output.
## Windows smoke test

Build the native SDK with its ConPTY host and library seeder available. From the bindings checkout, run:

```powershell
node rust/ratatui/tests/ui/windows-smoke.cjs <musikcube-checkout> <native-build-dir> <staged-sdk> <ratatui-exe>
```

The test uses a separate profile with generated audio and the SDK's Null Output plugin.
