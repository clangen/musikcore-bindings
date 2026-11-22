# musikcore Rust bindings

This crate contains bindgen-generated declarations in `musikcore::ffi` and the
initial `Engine` wrapper. It depends on the installed public C ABI, not private
C++ headers, and has no UI framework dependency. The surface is experimental:
raw handles and many operations still require explicit unsafe calls.

`Engine` owns a native context and optional URI player on its creating thread.
It is neither Clone nor Copy, and raw handle storage prevents Send/Sync. Call
`dispatch` from the owner thread. `Wake::Thread` signals a parked thread;
`Wake::Callback` accepts a thread-safe host-loop signal. The callback must not
dispatch or destroy services, and must not panic across the native boundary.

The egui example owns the application-specific query cache, completion inbox,
artwork, and UI state. These have not been promoted into a reusable safe API.
See [SDK observations](SDK-NOTES.md) for decisions and remaining wrapper work.

## Native SDK and linking

By default build.rs reads `../sdk`, staged by `../script/stage-sdk-macos.js`.
Set `MUSIKCORE_SDK` for another prefix. Bindings are generated in Cargo OUT_DIR;
no generated declarations or native binaries are committed.

The crate declares `links = "musikcore"` and publishes `runtime_dir` build
metadata. On macOS a dependent executable can read
`DEP_MUSIKCORE_RUNTIME_DIR` in its build.rs to add the development runtime rpath;
[the example build script](../example/build.rs) shows the complete setup. Native
link arguments from a library crate do not automatically propagate to its
consumers. This is SDK staging, not standalone application packaging.

Run `cargo test --locked -p musikcore` from the workspace to validate that the
crate loads the native library independently of the GUI. That test requests no
runtime services and does not access user preferences or a music database.
