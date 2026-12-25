# musikcore bindings

> **HERE BE DRAGONS.** The contents of this repository were largely generated
> with the assistance of AI to demonstrate and test musikcube's C API.

Language bindings and runnable examples for musikcore's public C API. The Rust
API is experimental, with safe wrappers, raw interoperability, and native tests.

## Build bindings and examples

From the repository root, run `node build.js`. This builds and stages the sibling
`musikcube` SDK once, then builds the Rust, .NET, and C++ examples against it.
Build the [Swift package](#swift-on-macos) separately on macOS.
The WinUI and WTL examples require Windows. The Windows build also requires the
Visual Studio C++ tools with ATL, the .NET SDK, the x64 MSVC Rust toolchain,
libclang, and the WTL headers. Initialize the pinned WTL submodule from the
repository root with `git submodule update --init -- cpp/wtl/build-deps/wtl`.
Set `WTL_ROOT` to use a different WTL checkout.

To use an existing installed SDK, run `node build.js --sdk C:/path/to/sdk` or
set `MUSIKCORE_SDK`. Each language can also be built separately with
`node rust/script/build.js`, `node dotnet/script/build.js`, or
`node cpp/script/build.js`. The .NET and C++ scripts use `build/sdk` by default;
pass `--sdk <path>` or set `MUSIKCORE_SDK` to choose another SDK. The Rust
script builds the sibling core when no SDK is specified. On Windows, the shared `bin/` directory contains `musikcube-egui.exe`, `musikcube-ratatui.exe`, `musikcube-ratatui-desktop.exe`, `musikcube-wtl.exe`, `musikcube-winui.exe`, and their runtime files.

```text
rust/
  bindings/    musikcore library crate: generated C declarations and idiomatic safe APIs
  egui/        musikcube egui application and its tests
  ratatui/     musikcube terminal application and its tests
  script/      native SDK staging
  sdk/         ignored native headers, runtime, and plugins
  build/       ignored Cargo output, fixtures, captures, and local profiles
```

The example depends on the sibling library through
`musikcore = { path = "../bindings" }`. The bindings have no egui dependency.
Both packages belong to one Cargo workspace and share its checked-in lockfile.

## Native macOS setup

Rust, Xcode Command Line Tools, Node.js, and a sibling `../musikcube` checkout
with vendor libraries built are required. Test audio generation also uses ffmpeg.

```sh
cd rust
node script/stage-musikcore-sdk.js
cargo run --locked --release -p musikcube-egui
```

`MUSIKCUBE_SOURCE` selects a different core checkout for staging.
`MUSIKCORE_SDK` selects another installed SDK when building Rust. The development
executables embed the SDK runtime path, so rebuild after relocating that SDK.
SDK and build output are ignored; they are recreated locally rather than committed.

### Swift on macOS

With Swift 6.2 or later and a staged SDK, run these from the repository root.
The script checks formatting, builds the Swift package and example, then runs
native tests with temporary profiles, a local test server and silent output.

```sh
node swift/script/build.js --sdk build/sdk
build/swift/debug/musikcore-swift inspect /path/to/library "search text"
build/swift/debug/musikcore-swift remote music.example.org "search text"
MUSIKCORE_HOST=music.example.org build/swift/debug/musikcore-swift play build/sdk/share/musikcube/plugins "search text"
```

`inspect` opens a directory containing `musik.db` read-only. `remote` lists
matches. `play` replaces the local queue with **all** matches and plays them
through the configured output. Omit `MUSIKCORE_HOST` to play the configured
local library. Use `MUSIKCORE_PASSWORD`, `MUSIKCORE_PORT`, `MUSIKCORE_AUDIO_PORT`
and `MUSIKCORE_TLS=1` for the server password, WebSocket port, HTTP port and TLS
on both connections. Set `XDG_CONFIG_HOME` to isolate playback settings.

Add the local package in `swift/` and link the `Musikcore` product. Supply the
native SDK include and library paths to the build. The C module imports the SDK
headers directly. Keep a strong reference to the playback service in your app.

```swift
import Foundation
import Musikcore

@MainActor
func stream(host: String, password: String, plugins: URL) async throws -> Playback {
    let playback = try Playback(plugins: plugins)
    let remote = try await Library.connect(host: host, password: password, tls: true)
    let tracks = try await remote.search()
    if tracks.count > 0 {
        try playback.play(tracks)
    }
    return playback
}
```

For server-side playback, use `Playback(server: remote)` and wait for a ready
state before sending commands. Observe `playback.changes` from one task and
read `try playback.state()` when notified. Sample position while playing for a
smooth progress indicator. Use `tracks.read(offset:limit:)` for paged metadata.
Cancelling a search or page read throws `CancellationError`.

#### iOS playback requirements

The Swift package declares an iOS target. The current build script links a
macOS SDK. Device and Simulator each need a native build of musikcore and its
playback dependencies. For streaming original files with the current recipes,
include curl, OpenSSL, the HTTP data stream plugin and the FFmpeg decoder
(avformat, avcodec, avutil, swresample, Ogg, Vorbis and Opus). The client
can omit the embedded server, tag reader and encoders for remote streaming.
The native port still needs bundled plugin registration, an iOS audio output
using RemoteIO, and audio session handling. The macOS tests exercise queue
transitions through null output. Hardware timing and gapless audio continuity
need separate verification on device.

### Carbon settings

Run `node cpp/script/build.js` from the repository root to stage
`bin/musikcube.app` and `bin/musikcube-carbon`. Both use
`~/.config/musikcube/apps/carbon.json` for appearance, pane layout, window
position and track columns. Carbon and egui share saved connections, streaming
options, open tabs and the selected library in `apps/connections.json`.
Passwords are plain text. Both files are created with owner-only access.
Restart the other frontend to pick up changes.

On first use, Carbon imports the command-line build’s preferences, falling
back to the bundle’s preferences. It keeps Carbon’s selection and adds any
other named egui connections as closed tabs. The original files stay in place.
Set `XDG_CONFIG_HOME` to use a separate config root without importing macOS
preferences. `MUSIKCUBE_GUI_CONFIG` overrides just the frontend directory
and uses `server.conf` for connections.

### Arranging panes in Carbon

Drag **Library**, **Genres**, **Artists**, **Albums**, or **Equalizer** by its
heading. Drop on an arrow in the middle of another pane or near its edge to
split that pane. The four outer arrows dock across the whole library area.
The highlight shows where the pane will land. Drag the gap between panes to
resize them. Tracks stays in the main window.

Drag empty space on the library tab bar to move it to the top or bottom, or
choose **Settings → Layout → Dock Tabs at Bottom**. Dragging an individual tab
still reorders libraries. The tab bar stays attached to the window.

Drag the song title to dock playback at the top or bottom. When playback and
tabs share an edge, the tabs sit on the outside. Drag a pane outside
the window to float it. Drag its title bar back to a target to redock it, or
close the floating window to return it to its previous position. Press Escape
to cancel a drag.

Carbon remembers the docked layout and divider positions. Use **Settings →
Layout → Reset Layout** to bring back all floating panes and restore the default
arrangement.

### Now Playing in Carbon

Drag tracks, genres, artists, albums or playlists onto **Now Playing** in the
sidebar. Category drops respect the search and other filters. A playlist drop
adds the entire playlist, including duplicate entries. You can also right-click
a playlist and choose **Add to Queue**.

**Now Playing** stays open as you switch tabs. Local and streaming tabs share
one queue that can mix tracks from different libraries. When **Control playback
on server** is enabled for a connection, its tab shows that server's queue and
controls playback there. Switching tabs leaves playback running on each device.
If that server disconnects, reconnect to use its queue and controls again.
The **Library** column identifies each track's source.
Offline tracks appear as tinted rows with dashes. You can move or delete them
while disconnected. Playback skips them until their library reconnects.
To add queue entries to a playlist, switch to that library's tab and select
only tracks from that library.

Drag rows to reorder the local queue or a regular playlist. Server-controlled
queues support moving one row at a time. Click a sorted column heading until
its arrow disappears to restore the original order. Press Delete to remove
selected rows, or right-click **Now Playing** and choose **Clear Queue**.

**Settings → Activity Log** shows playback errors and warnings. Select messages
and press Command+C to copy them. Scroll up to pause automatic scrolling.

### Carbon UI tests

After building the C++ examples on macOS, run the AppKit checks in the background.

```sh
cmake --build build/carbon --target carbon-check
ctest --test-dir build/carbon -R '^carbon.library$' --output-on-failure
```

Set `CARBON_TEST_INTERACTIVE=1` on the CTest command to include macOS window
focus changes and the external projectM window. This brings Carbon to the front.

## Native Windows x64 setup

Use the x64 MSVC Rust toolchain, Visual Studio C++ build tools, and x64
libclang for bindgen. In a Visual Studio Developer PowerShell, point
`LIBCLANG_PATH` at the folder containing `libclang.dll` if bindgen cannot find it.

From `rust/`, use a sibling `musikcube` checkout with its Windows vendor
libraries built. The SDK build includes projectM and its presets.

```powershell
node script/build.js
.\bin\musikcube-egui.exe
```

You can also set `MUSIKCORE_SDK` to an existing installed Windows SDK,
such as `../dotnet/sdk`, containing `include/`, `lib/musikcore.lib`, and
`bin/musikcore.dll` with the vendor DLLs and plugins. Pass its location to
`--sdk` when using `archive-release.js`. Open the staged executable directly
in Explorer; `script/build.js` places its runtime DLLs beside it in `bin/`.
Set `APPDATA` to an isolated directory to test without using your normal
library.

For output-plugin iterations, close the staged app and run the following from
`rust/`. This rebuilds just the selected output and copies its DLL to both the
SDK and the staged release; use `directsoundout` or `nullout` in
place of `wasapiout` as needed. Restage the full SDK and app when the core ABI
or runtime dependencies change.

```powershell
.\script\Update-WindowsOutput.ps1 -Output wasapiout
```

For tests, point `MUSIKCORE_SDK` at the SDK and add its `bin` directory to
`PATH`. With `sqlite3` also on `PATH`, run
`cargo test --locked --release --workspace`.

## Validation

From `rust/`:

```sh
cargo test --locked --workspace
node egui/tests/scripts/check.js
cargo clippy --locked --workspace --all-targets --all-features -- -D warnings
```

The first command covers the binding contracts and an isolated native runtime,
including real plugins, playback, and authenticated loopback remote queries. The script additionally indexes isolated tagged audio, exercises the
SDK, runs a loopback server, and drives the example UI.

See [the binding crate](rust/bindings/README.md) for the current API boundary and
[the example](rust/egui/README.md) for application behavior and captures.
The Windows check covers the workspace tests and packaged startup. The desktop
UI automation workflow is described in the example README.

Each language/runtime has its own directory containing bindings and runnable applications.
See [binding guidance](AGENTS.md) and the [Rust API guide](rust/bindings/README.md).
The [.NET guide](dotnet/README.md) covers the C# library, native SDK staging,
and the [WinUI sample app](dotnet/example/README.md).
