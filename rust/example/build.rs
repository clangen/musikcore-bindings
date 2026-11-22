use std::env;

fn main() {
    /* link arguments on an rlib do not propagate to its consumers. the bindings
    crate publishes its SDK runtime path through Cargo's links metadata. */
    let runtime = env::var("DEP_MUSIKCORE_RUNTIME_DIR")
        .expect("musikcore bindings must publish their SDK runtime directory");
    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        println!("cargo:rustc-link-arg=-Wl,-rpath,{runtime}");
    }
}
