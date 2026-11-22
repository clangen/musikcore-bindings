mod artwork;
mod browser;
mod catalog;
mod dialogs;
use musikcore as engine;
mod geometry;
mod model;
mod settings;
mod widgets;

use eframe::egui::{self, Color32, RichText};
use engine::{Engine, Result, Snapshot, Wake};
use std::{
    env,
    path::{Path, PathBuf},
    thread,
    time::{Duration, Instant},
};

fn state_name(state: u32) -> &'static str {
    match state {
        engine::MC_PLAYER_STOPPED => "Stopped",
        engine::MC_PLAYER_BUFFERING => "Buffering",
        engine::MC_PLAYER_PLAYING => "Playing",
        engine::MC_PLAYER_PAUSED => "Paused",
        engine::MC_PLAYER_FINISHED => "Finished",
        engine::MC_PLAYER_FAILED => "Failed",
        _ => "Unknown",
    }
}

struct PlayerWindow {
    engine: Engine,
    source: String,
    snapshot: Snapshot,
    seek: f64,
    error: Option<String>,
}

impl PlayerWindow {
    fn new(context: &egui::Context, plugins: &Path, source: String) -> Result<Self> {
        let engine = Engine::new(plugins, ui_wake(context))?;
        let snapshot = engine.snapshot()?;
        Ok(Self {
            engine,
            source,
            snapshot,
            seek: 0.0,
            error: None,
        })
    }

    fn perform(&mut self, result: Result<()>) {
        self.error = result.err();
        if let Ok(snapshot) = self.engine.snapshot() {
            self.snapshot = snapshot;
        }
    }
}

impl eframe::App for PlayerWindow {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        if let Err(error) = self.engine.dispatch() {
            self.error = Some(error);
        }
        if let Some(snapshot) = self.engine.notification() {
            self.snapshot = snapshot;
        }

        egui::CentralPanel::default().show(ui, |ui| {
            ui.add_space(12.0);
            ui.heading(RichText::new("musikcube").size(36.0));
            ui.add_space(12.0);
            ui.label("File path or URL");
            let source = ui.add_sized(
                [ui.available_width(), 28.0],
                egui::TextEdit::singleline(&mut self.source),
            );
            ui.add_space(10.0);

            let state = self.snapshot.state;
            let suspended = state == engine::MC_PLAYER_PAUSED;
            let active = suspended || state == engine::MC_PLAYER_PLAYING;
            let enter =
                source.lost_focus() && ui.input(|input| input.key_pressed(egui::Key::Enter));
            ui.horizontal(|ui| {
                let play =
                    ui.add_enabled(!self.source.is_empty(), egui::Button::new("Play source"));
                if play.clicked() || (enter && !self.source.is_empty()) {
                    self.perform(self.engine.play(&self.source));
                }
                let toggle = if suspended { "Resume" } else { "Pause" };
                if ui.add_enabled(active, egui::Button::new(toggle)).clicked() {
                    self.perform(if suspended {
                        self.engine.resume()
                    } else {
                        self.engine.pause()
                    });
                }
                if ui
                    .add_enabled(
                        active || state == engine::MC_PLAYER_BUFFERING,
                        egui::Button::new("Stop"),
                    )
                    .clicked()
                {
                    self.perform(self.engine.stop());
                }
            });

            ui.add_space(18.0);
            let color = if self.snapshot.state == engine::MC_PLAYER_FAILED {
                Color32::LIGHT_RED
            } else {
                Color32::from_rgb(116, 219, 188)
            };
            ui.label(
                RichText::new(state_name(self.snapshot.state))
                    .size(21.0)
                    .color(color),
            );
            ui.add_space(8.0);

            ui.horizontal(|ui| {
                ui.label("Seek to");
                ui.add(
                    egui::DragValue::new(&mut self.seek)
                        .speed(0.1)
                        .range(0.0..=f64::MAX)
                        .suffix(" s"),
                );
                if ui.add_enabled(active, egui::Button::new("Seek")).clicked() {
                    self.perform(self.engine.seek(self.seek));
                }
                if self.snapshot.duration > 0.0 {
                    ui.label(format!("Duration {:.1} s", self.snapshot.duration));
                }
            });
            if let Some(error) = &self.error {
                ui.colored_label(Color32::LIGHT_RED, error);
            }
        });
    }
}

fn smoke(plugins: &Path, uri: &str) -> Result<()> {
    let mut engine = Engine::new(plugins, Wake::Thread(thread::current()))?;
    engine.play(uri)?;

    /* unpark retains a wakeup that arrives before park_timeout. */
    let deadline = Instant::now() + Duration::from_secs(12);
    loop {
        engine.dispatch()?;
        if let Some(snapshot) = engine.notification() {
            println!("{}", state_name(snapshot.state));
            if snapshot.state == engine::MC_PLAYER_FINISHED {
                return engine.close();
            }
            if snapshot.state == engine::MC_PLAYER_FAILED {
                return Err("musikcore reported playback failure".into());
            }
        }
        let remaining = deadline.saturating_duration_since(Instant::now());
        if remaining.is_zero() {
            return Err("Timed out waiting for playback to finish".into());
        }
        thread::park_timeout(remaining);
    }
}

fn main() -> Result<()> {
    let plugins = env::var_os("MUSIKCORE_PLUGIN_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| engine::default_plugin_directory().to_owned());
    if !plugins.is_dir() {
        return Err(format!(
            "Plugin directory not found: {}. Set MUSIKCORE_PLUGIN_DIR to the staged SDK plugins directory.",
            plugins.display()
        ));
    }
    let mut args = env::args().skip(1);
    let source = args.next().unwrap_or_default();
    #[cfg(feature = "checks")]
    if source == "--verify-remote" {
        return remote_checks::run(&plugins);
    }
    #[cfg(feature = "checks")]
    if source == "--verify-ui" {
        return browser::desktop_checks::run(&plugins);
    }
    #[cfg(feature = "checks")]
    if source == "--verify-fixture" {
        return sdk_checks::run(
            &plugins,
            &PathBuf::from(args.next().ok_or("Expected fixture directory")?),
        );
    }
    if source == "--smoke" {
        return smoke(
            &plugins,
            &args
                .next()
                .ok_or("Expected a file path or URL after --smoke")?,
        );
    }

    let browse =
        source.is_empty() || matches!(source.as_str(), "--library" | "--indexer" | "--remote");
    let remote = if source == "--remote" {
        Some(args.next().ok_or("Expected a remote host")?)
    } else {
        None
    };
    let initial_search = if browse { args.next() } else { None };

    let options = eframe::NativeOptions {
        viewport: if browse {
            egui::ViewportBuilder::default()
                .with_inner_size(browser_window_size())
                .with_min_inner_size([800.0, 490.0])
        } else {
            egui::ViewportBuilder::default().with_inner_size([560.0, 300.0])
        },
        ..Default::default()
    };
    eframe::run_native(
        "musikcube",
        options,
        Box::new(move |cc| {
            if browse {
                Ok(Box::new(browser::Browser::new(
                    &cc.egui_ctx,
                    &plugins,
                    match source.as_str() {
                        "--indexer" => browser::Screen::Indexer,

                        _ => browser::Screen::Library,
                    },
                    remote.as_deref(),
                    initial_search.as_deref(),
                )?))
            } else {
                Ok(Box::new(PlayerWindow::new(&cc.egui_ctx, &plugins, source)?))
            }
        }),
    )
    .map_err(|error| error.to_string())
}

#[cfg(test)]
#[path = "../tests/unit/model.rs"]
mod model_tests;

#[cfg(feature = "checks")]
#[path = "../tests/integration/sdk.rs"]
mod sdk_checks;

#[cfg(feature = "ui-tests")]
#[path = "../tests/ui/capture.rs"]
mod capture;

#[cfg(feature = "checks")]
#[path = "../tests/integration/remote.rs"]
mod remote_checks;

#[cfg(feature = "checks")]
#[path = "../tests/integration/loopback.rs"]
mod loopback_checks;

/* capture builds can exercise minimum-size layouts without changing normal defaults. */
fn browser_window_size() -> [f32; 2] {
    #[cfg(feature = "ui-tests")]
    if std::env::var("MUSIKCUBE_CAPTURE_SIZE").as_deref() == Ok("minimum") {
        return [800.0, 490.0];
    }
    [1222.0, 780.0]
}

#[cfg(test)]
#[path = "../tests/ui/zoom.rs"]
mod zoom_tests;

/* keep egui out of the reusable bindings; only its wakeup signal crosses over. */
fn ui_wake(context: &egui::Context) -> Wake {
    let context = context.clone();
    Wake::Callback(Box::new(move || context.request_repaint()))
}
