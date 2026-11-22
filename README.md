# musikcore bindings

Language bindings and runnable examples for musikcore's public C API. The Rust
work is experimental infrastructure; it is not a complete safe SDK.

```text
rust/
  bindings/    musikcore library crate: generated C declarations and thin wrappers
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

## Validation

From `rust/`:

```sh
cargo test --locked --workspace
node example/tests/scripts/check.js
cargo clippy --locked --workspace --all-targets --all-features -- -D warnings
```

The first command includes a standalone native-link/lifecycle test for the
bindings. The script additionally indexes isolated tagged audio, exercises the
SDK, runs a loopback server, and drives the example UI.

See [the binding crate](rust/bindings/README.md) for the current API boundary and
[the example](rust/example/README.md) for application behavior and captures.
macOS is currently validated; native Linux/Windows validation remains separate.
