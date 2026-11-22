use std::path::{Path, PathBuf};

/* follow the dynamic loader's runtime order. stop at the first library so a
missing plugin folder cannot silently mix that core with another SDK's plugins. */
fn locate(executable: &Path, staged_plugins: &Path) -> Result<PathBuf, String> {
    let directory = executable.parent().ok_or("Executable directory is unavailable")?;
    let library =
        format!("{}musikcore{}", std::env::consts::DLL_PREFIX, std::env::consts::DLL_SUFFIX);
    let mut candidates: Vec<PathBuf> = crate::runtime_layout::RELATIVE_RUNTIME_DIRS
        .iter()
        .map(|parts| parts.iter().fold(directory.to_owned(), |path, part| path.join(part)))
        .collect();
    if let Some(runtime) = staged_plugins.parent() {
        candidates.push(runtime.to_owned());
    }

    for runtime in candidates {
        if runtime.join(&library).is_file() {
            let plugins = runtime.join("plugins");
            return if plugins.is_dir() {
                Ok(plugins)
            } else {
                Err(format!(
                    "musikcore found at {}, but its plugins directory is missing",
                    runtime.display()
                ))
            };
        }
    }
    Err("No musikcore runtime found beside the executable, in its musikcore/ directory, or in the development SDK. Set MUSIKCORE_PLUGIN_DIR to select plugins explicitly.".into())
}

/* an explicit override remains useful for development and custom deployments.
normal discovery uses the executable location rather than the working directory. */
pub fn plugins() -> Result<PathBuf, String> {
    if let Some(directory) = std::env::var_os("MUSIKCORE_PLUGIN_DIR") {
        return Ok(directory.into());
    }
    let executable = std::env::current_exe().map_err(|error| error.to_string())?;
    locate(&executable, ::musikcore::default_plugin_directory())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicU64, Ordering};
    static NEXT: AtomicU64 = AtomicU64::new(0);

    struct Fixture(PathBuf);
    impl Fixture {
        /* private directories keep discovery tests independent of installed SDKs. */
        fn new() -> Self {
            let path = Path::new(env!("CARGO_MANIFEST_DIR"))
                .join("../build/runtime-path-tests")
                .join(format!("{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)));
            std::fs::create_dir_all(path.join("bin")).unwrap();
            Self(path)
        }
        /* only filenames matter here; no native library is loaded by these tests. */
        fn runtime(&self, relative: &str, plugins: bool) -> PathBuf {
            let root = self.0.join(relative);
            std::fs::create_dir_all(&root).unwrap();
            std::fs::write(
                root.join(format!(
                    "{}musikcore{}",
                    std::env::consts::DLL_PREFIX,
                    std::env::consts::DLL_SUFFIX
                )),
                [],
            )
            .unwrap();
            if plugins {
                std::fs::create_dir(root.join("plugins")).unwrap();
            }
            root
        }
    }
    impl Drop for Fixture {
        /* remove the private fixture after every test, including assertion failures. */
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    #[test]
    fn adjacent_runtime_works_without_the_development_sdk() {
        /* distribution puts the native runtime inside binary-dir/musikcore. */
        let fixture = Fixture::new();
        let bundled = fixture.runtime("bin/musikcore", true);
        assert_eq!(
            locate(&fixture.0.join("bin/musikcube"), &fixture.0.join("absent/plugins")).unwrap(),
            bundled.join("plugins")
        );
    }

    #[test]
    fn parent_runtime_precedes_bundle_and_bundle_precedes_staged_sdk() {
        /* match loader precedence so libraries and plugins cannot cross versions. */
        let fixture = Fixture::new();
        let staged = fixture.runtime("sdk", true);
        let bundle = fixture.runtime("bin/musikcore", true);
        let executable = fixture.0.join("bin/musikcube");
        assert_eq!(locate(&executable, &staged.join("plugins")).unwrap(), bundle.join("plugins"));
        let parent = fixture.runtime(".", true);
        assert_eq!(
            locate(&executable, &staged.join("plugins")).unwrap().canonicalize().unwrap(),
            parent.join("plugins").canonicalize().unwrap()
        );
    }

    #[test]
    fn missing_plugins_does_not_fall_through_to_another_core() {
        /* a partial runtime must report its missing assets, not use another SDK. */
        let fixture = Fixture::new();
        fixture.runtime("bin/musikcore", false);
        let staged = fixture.runtime("sdk", true);
        assert!(
            locate(&fixture.0.join("bin/musikcube"), &staged.join("plugins"))
                .unwrap_err()
                .contains("plugins directory is missing")
        );
    }
}
