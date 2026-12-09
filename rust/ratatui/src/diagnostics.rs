use std::{fs::File, io, path::PathBuf};

pub struct Log {
    pub path: PathBuf,
    _file: File,
}

impl Log {
    pub fn redirect() -> io::Result<Self> {
        let nonce = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis();
        let path = std::env::temp_dir()
            .join(format!("musikcube-ratatui-{}-{nonce}.log", std::process::id()));
        let file = std::fs::OpenOptions::new().create_new(true).write(true).open(&path)?;
        redirect(&file)?;
        Ok(Self {
            path,
            _file: file,
        })
    }
}

#[cfg(unix)]
fn redirect(file: &File) -> io::Result<()> {
    use std::os::fd::AsRawFd;
    if unsafe { libc::dup2(file.as_raw_fd(), libc::STDERR_FILENO) } < 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}

#[cfg(windows)]
fn redirect(file: &File) -> io::Result<()> {
    use std::os::windows::io::{AsRawHandle, FromRawHandle, IntoRawHandle};
    use windows_sys::Win32::System::Console::{STD_ERROR_HANDLE, SetStdHandle};

    // update both the C runtime descriptor and the Win32 handle used by Rust.
    unsafe extern "C" {
        fn _open_osfhandle(handle: isize, flags: i32) -> i32;
        fn _dup2(source: i32, target: i32) -> i32;
        fn _close(fd: i32) -> i32;
    }
    const WRITE_ONLY: i32 = 1;
    const STDERR_FD: i32 = 2;
    let handle = file.try_clone()?.into_raw_handle();
    let fd = unsafe { _open_osfhandle(handle as isize, WRITE_ONLY) };
    if fd < 0 {
        drop(unsafe { File::from_raw_handle(handle) });
        return Err(io::Error::other("could not open the diagnostics output descriptor"));
    }
    if fd != STDERR_FD {
        let result = unsafe { _dup2(fd, STDERR_FD) };
        unsafe { _close(fd) };
        if result < 0 {
            return Err(io::Error::other("could not redirect the diagnostics output descriptor"));
        }
    }
    if unsafe { SetStdHandle(STD_ERROR_HANDLE, file.as_raw_handle().cast()) } == 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::process::Command;

    #[test]
    fn redirects_native_and_rust_stderr() {
        const CHILD: &str = "MUSIKCUBE_RATATUI_LOG_TEST_CHILD";
        if std::env::var_os(CHILD).is_some() {
            let log = Log::redirect().unwrap();
            eprintln!("rust stderr marker");
            let marker = b"native stderr marker\n";
            #[cfg(windows)]
            unsafe {
                unsafe extern "C" {
                    fn _write(fd: i32, buffer: *const u8, count: u32) -> i32;
                }
                assert_eq!(_write(2, marker.as_ptr(), marker.len() as u32), marker.len() as i32);
            }
            #[cfg(unix)]
            unsafe {
                assert_eq!(
                    libc::write(libc::STDERR_FILENO, marker.as_ptr().cast(), marker.len()),
                    marker.len() as isize
                );
            }
            println!("diagnostics-path={}", log.path.display());
            return;
        }

        let output = Command::new(std::env::current_exe().unwrap())
            .args([
                "--exact",
                "diagnostics::tests::redirects_native_and_rust_stderr",
                "--nocapture",
            ])
            .env(CHILD, "1")
            .output()
            .unwrap();
        assert!(output.status.success(), "{}", String::from_utf8_lossy(&output.stdout));
        assert!(output.stderr.is_empty(), "{}", String::from_utf8_lossy(&output.stderr));
        let stdout = String::from_utf8(output.stdout).unwrap();
        let path = stdout.lines().find_map(|line| line.strip_prefix("diagnostics-path=")).unwrap();
        let log = std::fs::read_to_string(path).unwrap();
        std::fs::remove_file(path).unwrap();
        assert!(log.contains("rust stderr marker"));
        assert!(log.contains("native stderr marker"));
    }
}
