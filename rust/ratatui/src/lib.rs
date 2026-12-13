mod app;
mod catalog;
mod daemon;
#[cfg(all(windows, feature = "desktop"))]
mod desktop;
mod diagnostics;
mod hotkeys;
mod mouse;
mod remote;
mod schema;
mod screen;
mod server;
mod setting_keys;
mod settings;
mod ui;

use crossterm::event::{self, Event, KeyEventKind};
use musikcore::{Context, Wake};
use std::{
    io,
    sync::mpsc::{self, SyncSender, TrySendError},
    thread,
    time::Duration,
};

enum Message {
    Input(io::Result<Event>),
    Wake,
}

fn notify(sender: &SyncSender<Message>) {
    let _ = sender.try_send(Message::Wake);
}

#[cfg(any(not(target_os = "windows"), test))]
#[rustfmt::skip]
#[path = "../../egui/runtime-layout.rs"]
mod runtime_layout;
#[rustfmt::skip]
#[path = "../../egui/src/runtime_paths.rs"]
mod runtime_paths;

fn run(
    terminal: &mut ratatui::DefaultTerminal,
    diagnostics_path: std::path::PathBuf,
) -> Result<app::App, Box<dyn std::error::Error>> {
    let (sender, receiver) = mpsc::sync_channel(64);
    let wake = sender.clone();
    let plugins = runtime_paths::plugins().map_err(io::Error::other)?;
    let session = daemon::SessionGuard::enter()?;
    let context = Context::builder()
        .plugin_directory(&plugins)
        .wake(Wake::Callback(Box::new(move || notify(&wake))))
        .build()?;
    let mut app = app::App::new(context, diagnostics_path)?;
    drop(session);
    app.restore_playback_destination();
    let mut screen = screen::Screen::default();
    let mut mouse = mouse::Mouse::default();
    let _capture = MouseCapture::enable()?;

    let running = std::sync::atomic::AtomicBool::new(true);
    thread::scope(|scope| {
        let running_ref = &running;
        let input = scope.spawn(move || {
            while running_ref.load(std::sync::atomic::Ordering::Relaxed) {
                let input = match event::poll(Duration::from_millis(50)) {
                    Ok(false) => continue,
                    Ok(true) => event::read(),
                    Err(error) => Err(error),
                };
                let failed = input.is_err();
                let mut message = Message::Input(input);
                loop {
                    match sender.try_send(message) {
                        Ok(()) => break,
                        Err(TrySendError::Full(pending))
                            if running_ref.load(std::sync::atomic::Ordering::Relaxed) =>
                        {
                            message = pending;
                            thread::park_timeout(Duration::from_millis(5));
                        }
                        Err(_) => return,
                    }
                }
                if failed {
                    return;
                }
            }
        });
        let stop_input = StopInput {
            running: &running,
            thread: input.thread().clone(),
        };
        let result = (|| -> Result<(), Box<dyn std::error::Error>> {
            loop {
                let area: ratatui::layout::Rect = terminal.size()?.into();
                app.height = ui::track_height(area.height, &app);
                app.update()?;
                screen.draw(terminal, area, |frame| ui::draw(frame, &app, &mut mouse))?;
                let message = if let Some(timeout) = app.wait_timeout() {
                    receiver.recv_timeout(timeout).ok()
                } else {
                    Some(receiver.recv()?)
                };
                match message {
                    Some(Message::Input(Ok(Event::Key(key))))
                        if key.kind != KeyEventKind::Release =>
                    {
                        if app.key(key) {
                            break;
                        }
                    }
                    Some(Message::Input(Ok(Event::Mouse(event)))) => {
                        if let Some(action) = mouse.event(event)
                            && app.mouse(action)
                        {
                            break;
                        }
                    }
                    Some(Message::Input(Err(error))) => return Err(error.into()),
                    _ => {}
                }
            }
            Ok(())
        })();
        drop(stop_input);
        input.join().expect("terminal input thread panicked");
        result
    })?;
    Ok(app)
}

struct MouseCapture;

impl MouseCapture {
    fn enable() -> io::Result<Self> {
        crossterm::execute!(io::stdout(), event::EnableMouseCapture)?;
        Ok(Self)
    }
}

impl Drop for MouseCapture {
    fn drop(&mut self) {
        if let Err(error) = crossterm::execute!(io::stdout(), event::DisableMouseCapture) {
            eprintln!("disable mouse capture: {error}");
        }
    }
}

struct StopInput<'a> {
    running: &'a std::sync::atomic::AtomicBool,
    thread: thread::Thread,
}

impl Drop for StopInput<'_> {
    fn drop(&mut self) {
        self.running.store(false, std::sync::atomic::Ordering::Relaxed);
        self.thread.unpark();
    }
}

#[cfg(all(windows, feature = "desktop"))]
pub fn desktop_main() -> std::process::ExitCode {
    use std::{process::ExitCode, ptr};
    use windows_sys::{
        Win32::UI::WindowsAndMessaging::{MB_ICONERROR, MessageBoxW},
        w,
    };

    let error = match diagnostics::Log::redirect() {
        Ok(log) => match desktop::run(log.path.clone(), std::env::args().nth(1).as_deref()) {
            Ok(()) => return ExitCode::SUCCESS,
            Err(error) => {
                eprintln!("{error}");
                format!("{error}\n\nDiagnostics: {}", log.path.display())
            }
        },
        Err(error) => format!("Could not open the diagnostics log: {error}"),
    };
    let message: Vec<u16> = error.encode_utf16().chain([0]).collect();
    unsafe {
        MessageBoxW(
            ptr::null_mut(),
            message.as_ptr(),
            w!("musikcube Ratatui Desktop"),
            MB_ICONERROR,
        );
    }
    ExitCode::FAILURE
}

pub fn terminal_main() -> Result<(), Box<dyn std::error::Error>> {
    match std::env::args().nth(1).as_deref() {
        Some("--version") => {
            println!("musikcube-ratatui {}", env!("CARGO_PKG_VERSION"));
            Ok(())
        }
        Some("--help" | "-h") => {
            println!("musikcube-ratatui\nOpen the TUI, then press ? for keyboard shortcuts.");
            Ok(())
        }
        Some(argument) => Err(io::Error::other(format!("unknown argument: {argument}")).into()),
        None => {
            let log = diagnostics::Log::redirect()?;
            /* restore the terminal before dropping the app starts the audio fade. */
            let result = ratatui::run(|terminal| run(terminal, log.path.clone())).map(drop);
            if let Err(error) = &result {
                eprintln!("{error}");
                println!("musikcube-ratatui: {error}\nDiagnostics: {}", log.path.display());
            }
            if result.is_err() {
                std::process::exit(1);
            }
            Ok(())
        }
    }
}
