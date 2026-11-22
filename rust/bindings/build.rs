use std::{env, path::PathBuf};

fn main() -> Result<(), Box<dyn std::error::Error>> {
    println!("cargo:rerun-if-env-changed=MUSIKCORE_SDK");
    let sdk = env::var_os("MUSIKCORE_SDK").map(PathBuf::from).unwrap_or_else(|| {
        PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").unwrap()).join("../sdk")
    });
    let sdk = sdk.canonicalize()?;
    let includes = sdk.join("include");
    let header = includes.join("musikcore/musikcore.h");
    if !header.is_file() {
        return Err(format!("Installed C header missing: {}", header.display()).into());
    }

    let bindings = bindgen::Builder::default()
        /* bindgen cannot evaluate this function-like C macro directly. let
        Clang evaluate the installed header's version rather than duplicating it. */
        .header_contents(
            "musikcore-rust.h",
            "#include <musikcore/musikcore.h>\nstatic const uint32_t MC_BINDINGS_ABI_VERSION = MC_ABI_VERSION;\n",
        )
        .clang_arg(format!("-I{}", includes.display()))
        .allowlist_function("mc_.*")
        .allowlist_var("MC_.*")
        .derive_default(true)
        .parse_callbacks(Box::new(bindgen::CargoCallbacks::new()))
        .generate()?;
    bindings.write_to_file(PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("musikcore.rs"))?;

    let runtime = sdk.join("share").join("musikcube");
    /* plugin discovery must use the same staged SDK as linking, regardless of
    the directory from which the development executable is launched. */
    println!("cargo:rustc-env=MUSIKCORE_DEFAULT_PLUGIN_DIR={}", runtime.join("plugins").display());
    /* Cargo passes native SDK metadata to dependent packages' build scripts. */
    println!("cargo:runtime_dir={}", runtime.display());
    println!("cargo:rustc-link-search=native={}", runtime.display());
    println!("cargo:rustc-link-lib=dylib=musikcore");
    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        /* let cargo run find the staged SDK without a shell-specific loader
        environment variable. this is a development SDK path, not app bundling. */
        println!("cargo:rustc-link-arg=-Wl,-rpath,{}", runtime.display());
    }
    Ok(())
}
