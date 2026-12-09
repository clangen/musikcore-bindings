#[cfg(unix)]
#[rustfmt::skip]
#[path = "../egui/runtime-layout.rs"]
mod runtime_layout;

fn main() {
    #[cfg(unix)]
    {
        use std::{env, path::PathBuf};

        let runtime = env::var("DEP_MUSIKCORE_RUNTIME_DIR")
            .expect("musikcore bindings must publish their SDK runtime directory");
        let origin = match env::var("CARGO_CFG_TARGET_OS").as_deref() {
            Ok("macos") => "@executable_path",
            Ok("linux" | "freebsd") => "$ORIGIN",
            _ => return,
        };
        for parts in runtime_layout::RELATIVE_RUNTIME_DIRS {
            let relative: PathBuf = parts.iter().collect();
            println!("cargo:rustc-link-arg=-Wl,-rpath,{origin}/{}", relative.display());
        }
        println!("cargo:rustc-link-arg=-Wl,-rpath,{runtime}");
    }
}
