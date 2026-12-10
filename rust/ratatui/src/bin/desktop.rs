#![cfg_attr(windows, windows_subsystem = "windows")]

#[cfg(windows)]
fn main() -> std::process::ExitCode {
    musikcube_ratatui::desktop_main()
}

#[cfg(not(windows))]
fn main() -> std::process::ExitCode {
    eprintln!("The Ratatui desktop frontend requires Windows.");
    std::process::ExitCode::FAILURE
}
