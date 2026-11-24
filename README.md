# musikcore bindings

Language bindings and runnable examples for musikcore's public C API. The Rust
API is experimental, with safe wrappers, raw interoperability, and native tests.

```text
rust/
  bindings/    musikcore library crate: generated C declarations and idiomatic safe APIs
  example/     musikcube egui application and its tests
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
node script/stage-sdk-macos.js
cargo run --locked --release -p musikcube
```

`MUSIKCUBE_SOURCE` selects a different core checkout for staging.
`MUSIKCORE_SDK` selects another installed SDK when building Rust. The development
executables embed the SDK runtime path, so rebuild after relocating that SDK.
SDK and build output are ignored; they are recreated locally rather than committed.

## Native Windows x64 setup

Use the x64 MSVC Rust toolchain, Visual Studio C++ build tools, and x64
libclang for bindgen. In a Visual Studio Developer PowerShell, point
`LIBCLANG_PATH` at the folder containing `libclang.dll` if bindgen cannot find it.

From `rust/`, use sibling `musikcube` and `milkdrop2-musikcube` checkouts.
The core checkout needs its Windows vendor libraries. The SDK build includes
MilkDrop, its presets, and its DirectX runtime DLLs.

```powershell
.\script\Build-WindowsSdk.ps1
node script/archive-release.js --sdk sdk --stage-only
.\build\package-stage\musikcube-0.1.0-windows-x64\musikcube.exe
```

You can also set `MUSIKCORE_SDK` to an existing installed Windows SDK,
such as `../dotnet/sdk`, containing `include/`, `lib/musikcore.lib`, and
`bin/musikcore.dll` with the vendor DLLs and plugins. Pass its location to
`--sdk` when staging. Open the staged executable directly in Explorer. The
Cargo output folder contains the executable without its runtime DLLs.
Set `APPDATA` to an isolated directory to test without using your normal
library.

For output-plugin iterations, close the staged app and run the following from
`rust/`. This rebuilds just the selected output and copies its DLL to both the
SDK and the staged release; use `directsoundout`, `waveout`, or `nullout` in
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
node example/tests/scripts/check.js
cargo clippy --locked --workspace --all-targets --all-features -- -D warnings
```

The first command covers the binding contracts and an isolated native runtime,
including real plugins, playback, and authenticated loopback remote queries. The script additionally indexes isolated tagged audio, exercises the
SDK, runs a loopback server, and drives the example UI.

See [the binding crate](rust/bindings/README.md) for the current API boundary and
[the example](rust/example/README.md) for application behavior and captures.
The Windows check covers the workspace tests and packaged startup. The desktop
UI automation workflow is described in the example README.

Each language/runtime has its own directory containing `bindings/` and `example/`.
See [binding guidance](AGENTS.md) and the [Rust API guide](rust/bindings/README.md).
The [.NET guide](dotnet/README.md) covers the C# library, native SDK staging,
and the [WinUI sample app](dotnet/example/README.md).
