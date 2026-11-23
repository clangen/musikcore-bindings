/* modal editors own their drafts. closing an editor cannot leave references into
an SDK callback, and slow platform dialogs/settings storage run off the UI thread. */
use crate::{
    catalog::Catalog,
    musikcore::Result,
    settings::{self, Output, Plugin, Server, Setting, Value},
    widgets::*,
};
use eframe::egui::{self, RichText, vec2};
use std::sync::mpsc;

pub enum Editor {
    Remote {
        draft: Server,
        identity: String,
    },
    NewPlaylist(String),
    Rename(i64, String),
    Delete(i64, String),
    AddToPlaylist {
        track: i64,
        selected: Option<i64>,
    },
    Folders {
        selected: Option<usize>,
        path: String,
    },
    Equalizer {
        state: Box<::musikcore::EqualizerState>,
        preset: usize,
    },
    Visualizers {
        names: Vec<String>,
        selected: usize,
    },
    Settings(Box<SettingsEditor>),
}
pub struct SettingsEditor {
    output: Output,
    plugins: Vec<Plugin>,
    plugin: usize,
    settings: Vec<Setting>,
    enabled: bool,
    tab: usize,
}
enum Background {
    Loaded(Result<Option<settings::LoadedServer>>),
    Saved(Result<()>),
    #[cfg(target_os = "macos")]
    Folder(Result<Option<String>>),
    #[cfg(target_os = "macos")]
    PasswordLoaded(u64, Result<String>),
}
#[cfg(any(target_os = "macos", test))]
struct PasswordRequest {
    token: u64,
    editor_generation: u64,
    identity: String,
    password: String,
}
#[cfg(any(target_os = "macos", test))]
impl PasswordRequest {
    fn accepts(&self, token: u64, editor_generation: u64, draft: &Server) -> bool {
        self.token == token
            && self.editor_generation == editor_generation
            && self.identity == draft.identity()
            && self.password == draft.password
    }
}
pub struct Dialogs {
    pub open: Option<Editor>,
    first_frame: bool,
    pub server: Server,
    pub saved: bool,
    credential_notice: Option<String>,
    tx: mpsc::Sender<Background>,
    rx: mpsc::Receiver<Background>,
    pending_save: Option<Server>,
    status: Option<String>,
    picking_folder: bool,
    source_revision: u64,
    editor_generation: u64,
    #[cfg(target_os = "macos")]
    next_password_request: u64,
    #[cfg(target_os = "macos")]
    password_request: Option<PasswordRequest>,
}
impl Dialogs {
    pub fn new(ctx: &egui::Context) -> Self {
        let (tx, rx) = mpsc::channel();
        let sender = tx.clone();
        let wake = ctx.clone();
        std::thread::spawn(move || {
            let _ = sender.send(Background::Loaded(Server::load_for_ui()));
            wake.request_repaint();
        });
        Self {
            open: None,
            first_frame: false,
            server: Server::default(),
            saved: false,
            credential_notice: None,
            tx,
            rx,
            pending_save: None,
            status: None,
            picking_folder: false,
            source_revision: 0,
            editor_generation: 0,
            #[cfg(target_os = "macos")]
            next_password_request: 0,
            #[cfg(target_os = "macos")]
            password_request: None,
        }
    }
    pub fn open(&mut self, editor: Editor) {
        self.editor_generation += 1;
        self.open = Some(editor);
        self.first_frame = true;
        self.status = None;
    }
    pub fn remote(&mut self) {
        self.open(Editor::Remote {
            draft: self.server.clone(),
            identity: self.server.identity(),
        });
        self.status = self.credential_notice.clone();
    }
    #[cfg(target_os = "macos")]
    fn load_password(&mut self, draft: &Server, ctx: &egui::Context) {
        self.next_password_request += 1;
        let token = self.next_password_request;
        self.password_request = Some(PasswordRequest {
            token,
            editor_generation: self.editor_generation,
            identity: draft.identity(),
            password: draft.password.clone(),
        });
        let mut server = draft.clone();
        server.password.clear();
        let tx = self.tx.clone();
        let ui = ctx.clone();
        self.status = Some("Waiting for Keychain authorization…".into());
        std::thread::spawn(move || {
            let result = server.load_password_interactive();
            let _ = tx.send(Background::PasswordLoaded(token, result));
            ui.request_repaint();
        });
    }
    pub fn folders(&mut self) {
        self.open(Editor::Folders {
            selected: None,
            path: String::new(),
        });
    }
    pub fn settings(&mut self, musikcore: &::musikcore::Context) -> Result<()> {
        let plugins = settings::plugins(musikcore)?;
        let entries = plugins
            .first()
            .map_or(Ok(Vec::new()), |p| settings::plugin_settings(musikcore, &p.id))?;
        let enabled = plugins.first().is_some_and(|p| p.enabled);
        self.open(Editor::Settings(Box::new(SettingsEditor {
            output: Output::read(musikcore)?,
            plugins,
            plugin: 0,
            settings: entries,
            enabled,
            tab: 0,
        })));
        Ok(())
    }
    pub fn equalizer(&mut self, musikcore: &::musikcore::Context) -> Result<()> {
        let state = musikcore.equalizer().state().map_err(|e| e.to_string())?;
        self.open(Editor::Equalizer {
            state: Box::new(state),
            preset: 0,
        });
        Ok(())
    }

    pub fn visualizers(&mut self, musikcore: &::musikcore::Context) -> Result<()> {
        let names = musikcore.visualizers().list().map_err(|e| e.to_string())?;
        self.open(Editor::Visualizers {
            names,
            selected: 0,
        });
        Ok(())
    }

    pub fn poll(&mut self, catalog: &mut Catalog, ctx: &egui::Context) {
        while let Ok(event) = self.rx.try_recv() {
            match event {
                Background::Loaded(Ok(Some(loaded))) => {
                    self.saved = loaded.credential_error.is_none();
                    self.credential_notice = loaded.credential_error;
                    if let Some(Editor::Remote {
                        draft,
                        identity,
                    }) = &mut self.open
                        && *draft == Server::default()
                    {
                        *draft = loaded.server.clone();
                        *identity = draft.identity();
                        self.status = self.credential_notice.clone();
                    }
                    self.server = loaded.server;
                }
                Background::Loaded(Err(error)) => catalog.report(error, true, false),
                #[cfg(target_os = "macos")]
                Background::PasswordLoaded(token, result) => {
                    if !self.password_request.as_ref().is_some_and(|request| request.token == token)
                    {
                        continue;
                    }
                    let request = self.password_request.take().unwrap();
                    if let Some(Editor::Remote {
                        draft,
                        ..
                    }) = &mut self.open
                    {
                        if request.accepts(token, self.editor_generation, draft) {
                            self.status = Some(match result {
                                Ok(password) if !password.is_empty() => {
                                    draft.password = password;
                                    "Saved password loaded. Select Connect when ready.".into()
                                }
                                Ok(_) => "No saved password found. Enter it manually.".into(),
                                Err(error) => error,
                            });
                        } else if request.editor_generation == self.editor_generation {
                            self.status = Some(
                                "Connection details changed; saved password was not applied."
                                    .into(),
                            );
                        }
                    }
                }
                Background::Saved(result) => {
                    if let Err(error) = result {
                        catalog.report(error, true, false);
                    } else {
                        self.saved = true;
                    }
                }
                #[cfg(target_os = "macos")]
                Background::Folder(result) => {
                    self.picking_folder = false;
                    match result {
                        Ok(Some(path)) if matches!(self.open, Some(Editor::Folders { .. })) => {
                            let result = catalog.index_path(&path, true);
                            catalog.action(result);
                        }
                        Err(error) => self.status = Some(error),
                        _ => {}
                    }
                }
                _ => {}
            }
        }
        if catalog.connected_successfully {
            catalog.connected_successfully = false;
            if let Some(server) = self.pending_save.take() {
                let tx = self.tx.clone();
                let ui = ctx.clone();
                std::thread::spawn(move || {
                    let result = server.save();
                    let _ = tx.send(Background::Saved(result));
                    ui.request_repaint();
                });
            }
        }
        if self.picking_folder {
            ctx.request_repaint_after(std::time::Duration::from_millis(100));
        }
    }
    pub fn connect_saved(&mut self, catalog: &mut Catalog) -> Result<()> {
        self.server.validate()?;
        catalog.connect(&self.server)
    }
    pub fn show(&mut self, ctx: &egui::Context, catalog: &mut Catalog) {
        if self.source_revision != catalog.source_revision() {
            self.source_revision = catalog.source_revision();
            /* playlist IDs are source-scoped. never confirm an old editor against
            a newly selected library after an asynchronous disconnect. */
            if matches!(
                self.open,
                Some(
                    Editor::NewPlaylist(_)
                        | Editor::Rename(..)
                        | Editor::Delete(..)
                        | Editor::AddToPlaylist { .. }
                )
            ) || catalog.using_remote && matches!(self.open, Some(Editor::Folders { .. }))
            {
                self.open = None;
            }
        }
        let Some(mut editor) = self.open.take() else {
            return;
        };
        let title = match &editor {
            Editor::Remote {
                ..
            } => "Connect to a library",
            Editor::NewPlaylist(_) => "New playlist",
            Editor::Rename(..) => "Rename playlist",
            Editor::Delete(..) => "Delete playlist?",
            Editor::AddToPlaylist {
                ..
            } => "Add to playlist",
            Editor::Folders {
                ..
            } => "Music folders",
            Editor::Equalizer {
                ..
            } => "Equalizer",
            Editor::Visualizers {
                ..
            } => "Visualizers",
            Editor::Settings(_) => "Settings",
        };
        let width: f32 = match editor {
            Editor::Settings(_)
            | Editor::Folders {
                ..
            } => 500.0,
            Editor::Equalizer {
                ..
            } => 312.0,
            Editor::Remote {
                ..
            } => 314.0,
            _ => 270.0,
        };
        let mut close = false;
        let first = self.first_frame;
        let enter = ctx.input(|i| i.key_pressed(egui::Key::Enter)) && !first;
        let max_width = (ctx.content_rect().width() - 70.0).max(250.0);
        let modal = egui::Modal::new(egui::Id::unique("editor"))
            .frame(
                egui::Frame::new()
                    .fill(BASE)
                    .stroke(egui::Stroke::new(1.0, LINE))
                    .corner_radius(8)
                    .inner_margin(24),
            )
            .backdrop_color(egui::Color32::from_black_alpha(80))
            .show(ctx, |ui| {
                ui.set_width(width.min(max_width));
                ui.label(RichText::new(title).font(crate::widgets::bold(20.0)));
                ui.add_space(16.0);
                let body_height = (ctx.content_rect().height() - 180.0).max(100.0);
                egui::ScrollArea::vertical()
                    .id_salt("dialog-body")
                    .max_height(body_height)
                    .auto_shrink([false, true])
                    .show(ui, |ui| {
                        match &mut editor {
                            Editor::Remote { draft, identity } => {
                                ui.label("Host");
                                let response = ui.add(
                                    egui::TextEdit::singleline(&mut draft.host)
                                        .hint_text("music.example.net")
                                        .desired_width(f32::INFINITY),
                                );
                                if first {
                                    response.request_focus();
                                }
                                ui.add_space(8.0);
                                ui.label("Password");
                                ui.add(
                                    egui::TextEdit::singleline(&mut draft.password)
                                        .password(true)
                                        .desired_width(f32::INFINITY),
                                );
                                #[cfg(target_os = "macos")]
                                ui.horizontal(|ui| {
                                    let pending = self.password_request.is_some();
                                    if ui.add_enabled(!pending && draft.validate().is_ok(),
                                        egui::Button::new("Load saved password…"))
                                        .on_hover_text("Allow macOS to ask for permission to read this server's saved password.")
                                        .clicked()
                                    {
                                        self.load_password(draft, ctx);
                                    }
                                    if pending {
                                        ui.label("Waiting for macOS…");
                                    }
                                });
                                ui.add_space(8.0);
                                ui.columns(2, |columns| {
                                    columns[0].label("Metadata port");
                                    let width = columns[0].available_width();
                                    columns[0].add_sized(
                                        vec2(width, 32.0),
                                        egui::DragValue::new(&mut draft.metadata_port)
                                            .range(1..=65535),
                                    );
                                    columns[1].label("Audio port");
                                    let width = columns[1].available_width();
                                    columns[1].add_sized(
                                        vec2(width, 32.0),
                                        egui::DragValue::new(&mut draft.audio_port)
                                            .range(1..=65535),
                                    );
                                });
                                ui.add_space(8.0);
                                ui.checkbox(&mut draft.tls, "Use TLS");
                                ui.add_enabled_ui(draft.tls, |ui| {
                                    ui.checkbox(
                                        &mut draft.allow_untrusted,
                                        "Allow an untrusted or expired audio certificate",
                                    );
                                });
                                if !draft.tls {
                                    draft.allow_untrusted = false;
                                }
                                if draft.identity() != *identity {
                                    if draft.password == self.server.password {
                                        draft.password.clear();
                                    }
                                    draft.allow_untrusted = false;
                                    *identity = draft.identity();
                                }
                            }
                            Editor::NewPlaylist(name) | Editor::Rename(_, name) => {
                                ui.label("Name");
                                let field = ui.add(
                                    egui::TextEdit::singleline(name)
                                        .hint_text("Playlist name")
                                        .desired_width(f32::INFINITY),
                                );
                                if first {
                                    field.request_focus();
                                }
                            }
                            Editor::Delete(_, name) => {
                                ui.label(format!("Remove “{name}” from your library?"));
                            }
                            Editor::AddToPlaylist { selected, .. } => {
                                ui.label("Playlist");
                                if catalog.playlists.is_empty() {
                                    ui.label("Create a playlist first.");
                                } else {
                                    if selected.is_none() {
                                        *selected = Some(catalog.playlists[0].id);
                                    }
                                    egui::ComboBox::from_id_salt("playlist-target")
                                        .selected_text(selected.map_or_else(String::new, |id| {
                                            catalog.playlist_name(id)
                                        }))
                                        .show_ui(ui, |ui| {
                                            for playlist in &catalog.playlists {
                                                ui.selectable_value(
                                                    selected,
                                                    Some(playlist.id),
                                                    &playlist.name,
                                                );
                                            }
                                        });
                                }
                            }
                            Editor::Folders { selected, path } => {
                                ui.label("Folders indexed by this computer");
                                ui.add_space(8.0);
                                egui::ScrollArea::vertical()
                                    .id_salt("folders")
                                    .auto_shrink([false, false])
                                    .min_scrolled_height(180.0)
                                    .max_height(215.0)
                                    .show(ui, |ui| {
                                        for (i, folder) in catalog.paths.iter().enumerate() {
                                            if ui
                                                .add_sized(
                                                    vec2(ui.available_width(), 30.0),
                                                    egui::Button::new("")
                                                        .left_text(folder)
                                                        .selected(*selected == Some(i))
                                                        .truncate(),
                                                )
                                                .on_hover_text(folder)
                                                .clicked()
                                            {
                                                *selected = Some(i);
                                            }
                                        }
                                    });
                                ui.horizontal(|ui| {
                                    if ui
                                        .add_enabled(
                                            !self.picking_folder,
                                            egui::Button::new("Add folder"),
                                        )
                                        .clicked()
                                    {
                                        self.pick_folder(ctx);
                                    }
                                    if ui
                                        .add_enabled(
                                            selected.is_some_and(|i| i < catalog.paths.len()),
                                            egui::Button::new("Remove folder"),
                                        )
                                        .clicked()
                                        && let Some(folder) =
                                            selected.and_then(|i| catalog.paths.get(i)).cloned()
                                    {
                                        let result = catalog.index_path(&folder, false);
                                        catalog.action(result);
                                        *selected = None;
                                    }
                                    let scanning = catalog.index_state == ::musikcore::IndexerState::Indexing;
                                    if ui
                                        .add_enabled(
                                            scanning || !catalog.paths.is_empty(),
                                            egui::Button::new(if scanning { "Stop scan" } else { "Scan now" }),
                                        )
                                        .clicked()
                                    {
                                        let result = if scanning { catalog.cancel_scan() } else { catalog.scan() };
                                        catalog.action(result);
                                    }
                                });
                                #[cfg(not(target_os = "macos"))]
                                ui.horizontal(|ui| {
                                    ui.add(
                                        egui::TextEdit::singleline(path)
                                            .hint_text("Absolute folder path"),
                                    );
                                    if ui.button("Add").clicked() {
                                        let result = catalog.index_path(path, true);
                                        catalog.action(result);
                                        path.clear();
                                    }
                                });
                                #[cfg(target_os = "macos")]
                                let _ = path;
                                ui.add_space(8.0);
                                let running = catalog.index_state == ::musikcore::IndexerState::Indexing
                                    || catalog.index_state == ::musikcore::IndexerState::Stopping;
                                ui.label(if self.picking_folder {
                                    "Choosing a folder…".into()
                                } else if running {
                                    format!("Scanning… {} processed", catalog.index_updates)
                                } else {
                                    format!("{} configured.", catalog.paths.len())
                                });
                            }
                            Editor::Equalizer { state, preset } => {
                                ui.horizontal(|ui| {
                                    if ui.checkbox(&mut state.enabled, "Enabled").changed() {
                                        let result = catalog.core().equalizer().set_enabled(state.enabled).map_err(|e| e.to_string());
                                        catalog.action(result);
                                    }
                                    let old = *preset;
                                    egui::ComboBox::from_id_salt("eq-preset")
                                        .selected_text(
                                            ["Custom", "Flat", "Warm", "Bright"][*preset],
                                        )
                                        .show_ui(ui, |ui| {
                                            for (i, name) in ["Custom", "Flat", "Warm", "Bright"]
                                                .iter()
                                                .enumerate()
                                            {
                                                ui.selectable_value(preset, i, *name);
                                            }
                                        });
                                    if old != *preset && *preset != 0 {
                                        for (i, band) in state.bands.iter_mut().enumerate() {
                                            band.gain_db = match *preset {
                                                2 => {
                                                    if i < 5 {
                                                        4.0
                                                    } else if i < 10 {
                                                        1.0
                                                    } else {
                                                        -2.0
                                                    }
                                                }
                                                3 => {
                                                    if i < 8 {
                                                        -2.0
                                                    } else if i < 13 {
                                                        1.0
                                                    } else {
                                                        4.0
                                                    }
                                                }
                                                _ => 0.0,
                                            };
                                        }
                                        let result = apply_eq(catalog.core(), state);
                                        catalog.action(result);
                                    }
                                });
                                ui.add_space(8.0);
                                let mut changed = false;
                                for bank in state.bands.chunks_mut(9) {
                                    ui.horizontal(|ui| {
                                        ui.spacing_mut().item_spacing.x = 2.0;
                                        for band in bank {
                                            ui.vertical(|ui| {
                                                ui.set_width(32.0);
                                                changed |= ui
                                                    .add_sized(
                                                        vec2(26.0, 80.0),
                                                        egui::Slider::new(
                                                            &mut band.gain_db,
                                                            -20.0..=20.0,
                                                        )
                                                        .step_by(0.5)
                                                        .show_value(false)
                                                        .vertical(),
                                                    )
                                                    .on_hover_text(format!(
                                                        "{} Hz: {:.1} dB",
                                                        band.frequency_hz, band.gain_db
                                                    ))
                                                    .changed();
                                                let label = if band.frequency_hz >= 1000 {
                                                    format!(
                                                        "{:.1}k",
                                                        band.frequency_hz as f64 / 1000.0
                                                    )
                                                } else {
                                                    band.frequency_hz.to_string()
                                                };
                                                ui.add_sized(
                                                    vec2(26.0, 14.0),
                                                    egui::Label::new(
                                                        RichText::new(label).size(10.0),
                                                    )
                                                    .halign(egui::Align::Center),
                                                );
                                            });
                                        }
                                    });
                                    ui.add_space(6.0);
                                }
                                if changed {
                                    *preset = 0;
                                    let result = apply_eq(catalog.core(), state);
                                    catalog.action(result);
                                }
                            }
                            Editor::Visualizers { names, selected } => {
                                if names.is_empty() {
                                    ui.label("No enabled visualizer plugins found.");
                                } else {
                                    ui.label("Visualizer");
                                    egui::ComboBox::from_id_salt("visualizer")
                                        .width(240.0)
                                        .selected_text(&names[*selected])
                                        .show_ui(ui, |ui| {
                                            for (i, name) in names.iter().enumerate() {
                                                ui.selectable_value(selected, i, name);
                                            }
                                        });
                                }
                            }
                            Editor::Settings(settings) => {
                                ui.horizontal(|ui| {
                                    ui.selectable_value(
                                        &mut settings.tab,
                                        0,
                                        RichText::new("Output").size(20.0),
                                    );
                                    ui.selectable_value(
                                        &mut settings.tab,
                                        1,
                                        RichText::new("Plugins").size(20.0),
                                    );
                                });
                                ui.add_space(12.0);
                                if settings.tab == 0 {
                                    self.output(ui, catalog, settings);
                                } else {
                                    self.plugins(ui, catalog.core(), settings);
                                }
                            }
                        }
                        if let Some(status) = &self.status {
                            ui.add_space(8.0);
                            ui.colored_label(MUTED, status);
                        }
                    });
                footer(ui, |ui| {
                    let pair = (ui.available_width() - 8.0) / 2.0;
                    match &mut editor {
                        Editor::Remote { draft, .. } => {
                            let enabled = !catalog.connecting;
                            if action(ui, "Connect", true, enabled, pair) || enter && enabled {
                                match draft.validate().and_then(|()| catalog.connect(draft)) {
                                    Ok(()) => {
                                        self.server = draft.clone();
                                        self.pending_save = Some(draft.clone());
                                        close = true;
                                    }
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            close |= action(ui, "Cancel", false, true, pair);
                        }
                        Editor::NewPlaylist(name) => {
                            let enabled = !catalog.writing() && !name.trim().is_empty();
                            if action(ui, "Create", true, enabled, pair) || enter && enabled {
                                let result = catalog.save_playlist(
                                    0,
                                    name.trim(),
                                    &[],
                                    &format!(
                                        "Created {}. Drag a track onto it to add it.",
                                        name.trim()
                                    ),
                                );
                                match result {
                                    Ok(()) => close = true,
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            close |= action(ui, "Cancel", false, true, pair);
                        }
                        Editor::Rename(id, name) => {
                            let enabled = !catalog.writing() && !name.trim().is_empty();
                            if action(ui, "Save name", true, enabled, pair) || enter && enabled {
                                match catalog.rename(*id, name.trim()) {
                                    Ok(()) => close = true,
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            close |= action(ui, "Cancel", false, true, pair);
                        }
                        Editor::Delete(id, _) => {
                            let enabled = !catalog.writing();
                            if action(ui, "Delete", true, enabled, pair) || enter && enabled {
                                match catalog.delete(*id) {
                                    Ok(()) => close = true,
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            close |= action(ui, "Cancel", false, true, pair);
                        }
                        Editor::AddToPlaylist { track, selected } => {
                            let enabled = !catalog.writing() && selected.is_some();
                            if (action(ui, "Add", true, enabled, pair) || enter && enabled)
                                && let Some(id) = selected
                            {
                                match catalog.append(*id, *track) {
                                    Ok(()) => close = true,
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            close |= action(ui, "Cancel", false, true, pair);
                        }
                        Editor::Visualizers { names, selected } => {
                            let width = (ui.available_width() - 16.0) / 3.0;
                            if action(ui, "Open", true, !names.is_empty(), width) {
                                match catalog.core().visualizers().show(*selected).map_err(|e| e.to_string()) {
                                    Ok(()) => close = true,
                                    Err(error) => self.status = Some(error),
                                }
                            }
                            if action(ui, "Hide current", false, true, width) {
                                if let Err(error) = catalog.core().visualizers().hide()
                                    && error.kind != ::musikcore::ErrorKind::NotFound
                                {
                                    catalog.action(Err(error.to_string()));
                                }
                                close = true;
                            }
                            close |= action(ui, "Cancel", false, true, width);
                        }
                        _ => {
                            ui.add_space(pair + 8.0);
                            close |= action(ui, "Close", true, true, pair);
                        }
                    }
                });
            });
        /* outside clicks keep the draft open, matching ContentDialog. Escape
        closes only when a child popup has not consumed it. */
        let escape_pressed = ctx.input(|i| i.key_pressed(egui::Key::Escape));
        if close || escape_pressed && modal.should_close() {
            self.open = None;
        } else {
            self.open = Some(editor);
        }
        self.first_frame = false;
    }
    fn output(&mut self, ui: &mut egui::Ui, catalog: &mut Catalog, settings: &mut SettingsEditor) {
        let output = &mut settings.output;
        ui.label("Output driver (applies immediately)");
        let old = output.driver.clone();
        egui::ComboBox::from_id_salt("output-driver")
            .width(300.0)
            .selected_text(&output.driver)
            .show_ui(ui, |ui| {
                for name in &output.drivers {
                    ui.selectable_value(&mut output.driver, name.clone(), name);
                }
            });
        if old != output.driver {
            let result = catalog
                .core()
                .output()
                .select_driver(&output.driver)
                .map_err(|e| e.to_string())
                .and_then(|()| catalog.control(::musikcore::PlaybackCommand::ReloadOutput))
                .and_then(|()| {
                    *output = Output::read(catalog.core())?;
                    Ok(())
                });
            if let Err(error) = result {
                self.status = Some(error);
            }
        }
        ui.add_space(8.0);
        ui.label("Output device");
        let label = output
            .devices
            .iter()
            .find(|d| d.id == output.device)
            .map_or("System default", |d| d.name.as_str());
        egui::ComboBox::from_id_salt("output-device").width(300.0).selected_text(label).show_ui(
            ui,
            |ui| {
                for device in &output.devices {
                    ui.selectable_value(&mut output.device, device.id.clone(), &device.name);
                }
            },
        );
        ui.add_space(8.0);
        ui.label("Transitions");
        egui::ComboBox::from_id_salt("transport")
            .width(300.0)
            .selected_text(if output.transport == ::musikcore::OutputTransport::Gapless {
                "Gapless"
            } else {
                "Crossfade"
            })
            .show_ui(ui, |ui| {
                ui.selectable_value(
                    &mut output.transport,
                    ::musikcore::OutputTransport::Gapless,
                    "Gapless",
                );
                ui.selectable_value(
                    &mut output.transport,
                    ::musikcore::OutputTransport::Crossfade,
                    "Crossfade",
                );
            });
        ui.add_space(8.0);
        if ui.button("Apply output settings").clicked() {
            let result = catalog
                .core()
                .output()
                .select_device(&output.driver, &output.device)
                .map_err(|e| e.to_string())
                .and_then(|()| {
                    catalog
                        .core()
                        .output()
                        .set_transport(output.transport)
                        .map_err(|e| e.to_string())
                })
                .and_then(|()| catalog.control(::musikcore::PlaybackCommand::ReloadOutput));
            self.status = Some(result.err().unwrap_or_else(|| "Output settings applied.".into()));
        }
    }
    fn plugins(
        &mut self,
        ui: &mut egui::Ui,
        musikcore: &::musikcore::Context,
        settings: &mut SettingsEditor,
    ) {
        ui.label("Installed plugin");
        if settings.plugins.is_empty() {
            ui.label("No plugins found.");
            return;
        }
        let old = settings.plugin;
        egui::ComboBox::from_id_salt("plugin")
            .width(ui.available_width())
            .selected_text(&settings.plugins[settings.plugin].name)
            .show_ui(ui, |ui| {
                for (i, plugin) in settings.plugins.iter().enumerate() {
                    ui.selectable_value(&mut settings.plugin, i, &plugin.name);
                }
            });
        if old != settings.plugin {
            let plugin = &settings.plugins[settings.plugin];
            settings.enabled = plugin.enabled;
            match settings::plugin_settings(musikcore, &plugin.id) {
                Ok(values) => settings.settings = values,
                Err(error) => {
                    settings.settings.clear();
                    self.status = Some(error);
                }
            }
        }
        ui.add_space(8.0);
        ui.checkbox(&mut settings.enabled, "Enabled");
        let plugin = &settings.plugins[settings.plugin];
        ui.label(
            RichText::new(format!("{} · {}", plugin.version, plugin.filename)).small().color(MUTED),
        );
        ui.add_space(8.0);
        for setting in &mut settings.settings {
            ui.push_id(&setting.key, |ui| {
                ui.label(setting.key.replace('_', " "));
                match &mut setting.value {
                    Value::Boolean(value) => {
                        ui.checkbox(value, "On");
                    }
                    Value::Integer(value) => {
                        ui.add(
                            egui::DragValue::new(value)
                                .range(setting.minimum as i32..=setting.maximum as i32),
                        );
                    }
                    Value::Number(value) => {
                        ui.add(
                            egui::DragValue::new(value)
                                .range(setting.minimum..=setting.maximum)
                                .speed(10.0_f64.powi(-setting.precision))
                                .max_decimals(setting.precision.max(0) as usize),
                        );
                    }
                    Value::Text(value) => {
                        if setting.choices.is_empty() {
                            ui.add(egui::TextEdit::singleline(value).desired_width(f32::INFINITY));
                        } else {
                            egui::ComboBox::from_id_salt("choice")
                                .selected_text(value.as_str())
                                .show_ui(ui, |ui| {
                                    for choice in &setting.choices {
                                        ui.selectable_value(value, choice.clone(), choice);
                                    }
                                });
                        }
                    }
                }
            });
            ui.add_space(8.0);
        }
        if settings.settings.is_empty() {
            ui.label("This plugin exposes no settings schema.");
        }
        if ui.button("Apply plugin settings").clicked() {
            let changed = settings.enabled != settings.plugins[settings.plugin].enabled;
            let result = settings::apply_plugin(
                musikcore,
                &mut settings.plugins[settings.plugin],
                &mut settings.settings,
                settings.enabled,
            );
            self.status = Some(match result {
                Err(error) => error,
                Ok(()) if changed => {
                    "Settings applied. Plugin availability changes take effect after restart."
                        .into()
                }
                _ => "Plugin settings applied.".into(),
            });
        }
    }
    fn pick_folder(&mut self, ctx: &egui::Context) {
        #[cfg(target_os = "macos")]
        {
            self.picking_folder = true;
            let tx = self.tx.clone();
            let ui = ctx.clone();
            std::thread::spawn(move || {
                let result = std::process::Command::new("/usr/bin/osascript")
                    .args([
                        "-e",
                        "POSIX path of (choose folder with prompt \"Choose a music folder\")",
                    ])
                    .output()
                    .map_err(|e| e.to_string())
                    .and_then(|out| {
                        if out.status.success() {
                            Ok(Some(String::from_utf8_lossy(&out.stdout).trim().to_owned()))
                        } else if String::from_utf8_lossy(&out.stderr).contains("-128") {
                            Ok(None)
                        } else {
                            Err(String::from_utf8_lossy(&out.stderr).into_owned())
                        }
                    });
                let _ = tx.send(Background::Folder(result));
                ui.request_repaint();
            });
        }
        #[cfg(not(target_os = "macos"))]
        {
            let _ = ctx;
            self.status = Some("Enter a folder path below.".into());
        }
    }
}
fn apply_eq(musikcore: &::musikcore::Context, state: &::musikcore::EqualizerState) -> Result<()> {
    let gains = state.bands.map(|b| b.gain_db);
    musikcore.equalizer().set_gains(&gains).map_err(|e| e.to_string())
}

/* equal action budgets avoid a content-sized Cancel shifting the footer. */
fn action(ui: &mut egui::Ui, label: &str, primary: bool, enabled: bool, width: f32) -> bool {
    ui.add_enabled_ui(enabled, |ui| {
        let (rect, response) = ui.allocate_exact_size(vec2(width, 32.0), egui::Sense::click());
        response.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, enabled, label));
        let fill = if !enabled {
            TILE
        } else if response.is_pointer_button_down_on() {
            if primary {
                egui::Color32::from_rgb(147, 150, 30)
            } else {
                LINE
            }
        } else if response.hovered() {
            if primary {
                egui::Color32::from_rgb(201, 202, 81)
            } else {
                LINE
            }
        } else if primary {
            ACCENT
        } else {
            TILE
        };
        ui.painter().rect_filled(rect, 4, fill);
        ui.painter().text(
            rect.center(),
            egui::Align2::CENTER_CENTER,
            label,
            egui::FontId::proportional(13.0),
            if !enabled {
                MUTED.gamma_multiply(0.5)
            } else if primary {
                BASE
            } else {
                TEXT
            },
        );
        if response.has_focus() {
            ui.painter().rect_stroke(
                rect.shrink(2.0),
                3,
                egui::Stroke::new(
                    1.0,
                    if primary {
                        BASE
                    } else {
                        TEXT
                    },
                ),
                egui::StrokeKind::Inside,
            );
        }
        response.clicked()
    })
    .inner
}
fn footer(ui: &mut egui::Ui, content: impl FnOnce(&mut egui::Ui)) {
    ui.add_space(24.0);
    let rect = egui::Rect::from_min_size(
        egui::pos2(ui.min_rect().left() - 24.0, ui.cursor().top()),
        vec2(ui.available_width() + 48.0, 68.0),
    );
    ui.painter().with_clip_rect(ui.ctx().content_rect()).rect_filled(
        rect,
        egui::CornerRadius {
            nw: 0,
            ne: 0,
            sw: 8,
            se: 8,
        },
        PANEL,
    );
    ui.painter().line_segment([rect.left_top(), rect.right_top()], egui::Stroke::new(1.0, LINE));
    ui.add_space(12.0);
    ui.horizontal(|ui| {
        ui.spacing_mut().item_spacing.x = 8.0;
        content(ui);
    });
}

#[cfg(test)]
mod credential_tests {
    use super::*;

    #[test]
    fn password_result_requires_unchanged_editor_and_draft() {
        /* delayed authorization must not replace a newer endpoint, typed password,
        or a different dialog's draft after the original editor was closed. */
        let draft = Server {
            host: "fixture.example".into(),
            password: "typed draft".into(),
            ..Default::default()
        };
        let request = PasswordRequest {
            token: 7,
            editor_generation: 3,
            identity: draft.identity(),
            password: draft.password.clone(),
        };
        assert!(request.accepts(7, 3, &draft));
        assert!(!request.accepts(8, 3, &draft));
        assert!(!request.accepts(7, 4, &draft));
        let mut changed = draft.clone();
        changed.host = "another.example".into();
        assert!(!request.accepts(7, 3, &changed));
        changed = draft.clone();
        changed.audio_port += 1;
        assert!(!request.accepts(7, 3, &changed));
        changed = draft.clone();
        changed.password = "newly typed password".into();
        assert!(!request.accepts(7, 3, &changed));
    }
}
