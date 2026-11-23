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

From `rust/`, use the sibling core checkout with its Windows vendor libraries:

```powershell
cmake --preset windows-x64 -S ../../musikcube -B build/core-windows -DBUILD_TESTING=OFF
cmake --build build/core-windows --config Release
cmake --install build/core-windows --config Release --prefix sdk --component musikcoreSDK
cmake --install build/core-windows --config Release --prefix sdk --component musikcorePlugins
$env:MUSIKCORE_SDK = (Resolve-Path sdk).Path
$env:Path = "$env:MUSIKCORE_SDK\bin;$env:Path"
cargo build --locked --release
cargo run --locked --release
```

You can also set `MUSIKCORE_SDK` to an existing installed Windows SDK,
such as `../dotnet/sdk`, containing `include/`, `lib/musikcore.lib`, and
`bin/musikcore.dll` with the vendor DLLs and plugins. For an Explorer launch,
copy the SDK's `bin` contents and `build/cargo/release/musikcube.exe` into the
same folder. Set `APPDATA` to an isolated directory to test without using your
normal library.

With `sqlite3` on `PATH`, run `cargo test --locked --release --workspace`
to validate the bindings and sample on Windows.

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
