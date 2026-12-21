/* the desktop shell follows the WinUI reference. presentation state lives here;
Library owns SDK handles and Dialogs owns modal drafts and platform operations. */
use crate::{
    dialogs::{Dialogs, Editor},
    library::{CategoryAction, CategoryQuery, Library},
    model::{self, Choice, Column, Page, ROW_HEIGHT, SEARCH_DELAY, SPECTRUM_INTERVAL, Spectrum},
    musikcore::Result,
    widgets::{self, *},
};
use eframe::egui::{
    self, Align, Color32, FontId, Frame, Id, Layout, Rect, RichText, Sense, Stroke, Ui, UiBuilder,
    pos2, vec2,
};
use std::{
    borrow::Cow,
    cell::RefCell,
    path::Path,
    rc::Rc,
    time::{Duration, Instant},
};

const HEADER_HORIZONTAL_PADDING: f32 = 4.0;
const MENU_HORIZONTAL_PADDING: f32 = 10.0;

#[derive(Clone, Copy, PartialEq)]
pub enum Screen {
    Library,
    Indexer,
}
#[derive(Clone)]
struct DraggedTrack {
    source: u64,
    source_id: Option<i32>,
    revision: u64,
    page: Page,
    row: usize,
    rows: Vec<usize>,
    ids: Vec<i64>,
    category: Option<CategoryQuery>,
    title: String,
}
#[derive(Clone)]
struct DraggedColumn(Column);

struct PlaylistDraft {
    target: Option<i64>,
    name: String,
    revision: u64,
    source: Option<::musikcore::SourceId>,
    first_frame: bool,
}

pub struct Browser {
    pub(crate) playback: Rc<RefCell<::musikcore::Playback>>,
    pub(crate) library: Library,
    dialogs: Dialogs,
    search_at: Option<Instant>,
    selected: model::RowSelection,
    selection_revision: u64,
    category_focus: Option<usize>,
    playlist_draft: Option<PlaylistDraft>,
    columns: Vec<Column>,
    column_shares: Option<[f32; 5]>,
    category_height: f32,
    sidebar_width: f32,
    viewport: std::ops::Range<usize>,
    scroll_to: Option<usize>,
    reveal_startup_track: bool,
    reveal_track: Option<i64>,
    reveal_queue_row: bool,
    focus_revealed_track: bool,
    jump_revealed_track: bool,
    revealed_track_row: Option<usize>,
    spectrum: Spectrum,
    spectrum_at: Instant,
    player_at: Instant,
    visualizer_active: bool,
    visualizer_at: Instant,
    eq_enabled: bool,
    reduced_motion: bool,
    choosing_remote: bool,
    pending_play: Option<(u64, usize)>,
    sidebar_chosen: bool,
    artwork_texture: Option<egui::TextureId>,
    artwork_appeared: Instant,
    restore_categories: bool,
    #[cfg(feature = "ui-tests")]
    capture: crate::capture::Capture,
}
fn source_name(label: &str) -> &str {
    label.strip_suffix(')').and_then(|name| name.rsplit_once(" (")).map_or(label, |(name, _)| name)
}

impl Browser {
    pub fn new(
        ctx: &egui::Context,
        plugins: &Path,
        screen: Screen,
        remote: Option<&str>,
        search: Option<&str>,
    ) -> Result<Self> {
        widgets::theme(ctx);
        let reduced_motion = reduce_motion();
        if reduced_motion {
            ctx.style_mut_of(egui::Theme::Dark, |style| style.animation_time = 0.0);
        }
        let runtime = crate::musikcore::Runtime::library(plugins, crate::ui_wake(ctx))?;
        let playback = Rc::new(RefCell::new(runtime.core().playback().map_err(|e| e.to_string())?));
        let mut library = Library::new(runtime, &playback)?;
        if let Some(search) = search {
            library.browse.filter = search.into();
            library.refresh()?;
        }
        #[cfg(feature = "ui-tests")]
        crate::capture::prepare(&mut library, ctx)?;
        let mut dialogs = Dialogs::new(ctx);
        if screen == Screen::Indexer || library.paths.is_empty() && remote.is_none() {
            dialogs.folders();
        }
        if let Some(host) = remote {
            dialogs.server.host = host.into();
            library.connect(&dialogs.server)?;
        }
        let eq_enabled = library.core().equalizer().state().is_ok_and(|eq| eq.enabled);
        let app = Self {
            playback,
            library,
            dialogs,
            search_at: None,
            selected: Default::default(),
            selection_revision: 0,
            category_focus: None,
            playlist_draft: None,
            columns: vec![
                Column::Number,
                Column::Title,
                Column::Artist,
                Column::Album,
                Column::Time,
            ],
            column_shares: None,
            category_height: 156.0,
            sidebar_width: 214.0,
            viewport: 0..0,
            scroll_to: None,
            reveal_startup_track: search.is_none(),
            reveal_track: None,
            reveal_queue_row: false,
            focus_revealed_track: false,
            jump_revealed_track: false,
            revealed_track_row: None,
            spectrum: Spectrum::default(),
            spectrum_at: Instant::now(),
            player_at: Instant::now(),
            visualizer_active: false,
            visualizer_at: Instant::now(),
            eq_enabled,
            reduced_motion,
            choosing_remote: false,
            pending_play: None,
            sidebar_chosen: false,
            artwork_texture: None,
            artwork_appeared: Instant::now(),
            restore_categories: false,
            #[cfg(feature = "ui-tests")]
            capture: crate::capture::Capture::new(),
        };
        #[cfg(feature = "ui-tests")]
        {
            let mut app = app;
            app.prepare_capture(ctx)?;
            Ok(app)
        }
        #[cfg(not(feature = "ui-tests"))]
        {
            Ok(app)
        }
    }
    fn navigate(&mut self, page: Page) {
        self.reveal_startup_track = false;
        self.reveal_track = None;
        self.reveal_queue_row = page == Page::Queue;
        self.selected.clear();
        self.scroll_to = Some(0);
        self.pending_play = None;
        let result = self.library.navigate(page);
        self.library.action(result);
    }
    fn reveal_playback(&mut self, ui: &mut Ui) {
        let shortcut = ui.input_mut(|i| {
            i.consume_key(egui::Modifiers::CTRL, egui::Key::K)
                || i.consume_key(egui::Modifiers::COMMAND, egui::Key::K)
        });
        if shortcut
            || ui.input(|i| {
                i.events.iter().any(|event| {
                    matches!(
                        event,
                        egui::Event::Key {
                            pressed: true,
                            ..
                        } | egui::Event::PointerButton {
                            pressed: true,
                            ..
                        } | egui::Event::MouseWheel { .. }
                    )
                })
            })
        {
            self.reveal_startup_track = false;
            self.reveal_track = None;
            self.revealed_track_row = None;
        }
        if shortcut {
            let reuse_results =
                self.search_at.take().is_none() && self.library.unfiltered_library_ready();
            self.category_focus = None;
            self.restore_categories = false;
            self.reveal_queue_row = false;
            self.selected.clear();
            self.reveal_track = self.library.has_active_track().then_some(self.library.playing.id);
            let result = if reuse_results {
                Ok(())
            } else {
                self.library.open_unfiltered_library()
            };
            if result.is_err() {
                self.reveal_track = None;
            }
            self.library.action(result);
            if self.reveal_track.is_some() && self.library.playing_in_view() {
                let result = self.library.reveal_playing_categories();
                self.library.action(result);
            }
        }
        if self.library.browse.page == Page::Queue {
            if self.reveal_queue_row && !self.selected.rows.is_empty() {
                self.reveal_queue_row = false;
            }
            if self.reveal_queue_row
                && let Some(row) =
                    self.library.current_queue_row().filter(|row| *row < self.library.count())
            {
                self.reveal_queue_row = false;
                self.selected.select(row, false, false);
                self.scroll_to = Some(row);
                self.jump_revealed_track = true;
            }
            return;
        }
        if self.library.browse.page != Page::Library || self.library.browse.searching {
            return;
        }
        if self.reveal_startup_track && self.library.playing_in_view() {
            self.reveal_startup_track = false;
            self.reveal_track = Some(self.library.playing.id);
            let result = self.library.reveal_playing_categories();
            self.library.action(result);
        }
        if let Some(id) = self.reveal_track.take()
            && self.library.playing_in_view()
            && self.library.playing.id == id
            && let Some(row) = self.library.ids().iter().position(|track| *track == id)
        {
            self.selected.select(row, false, false);
            self.scroll_to = Some(row);
            self.focus_revealed_track = true;
            self.jump_revealed_track = true;
        }
    }
    fn source(&mut self, remote: bool) {
        let result = if !remote && self.library.connecting {
            self.library.notice = None;
            self.library.disconnect()
        } else if remote && !self.library.has_remote() {
            if self.dialogs.saved {
                self.dialogs.connect_saved(&mut self.library)
            } else {
                self.choosing_remote = true;
                self.dialogs.remote();
                Ok(())
            }
        } else {
            self.library.select(remote)
        };
        self.library.action(result);
        self.selected.clear();
        self.scroll_to = Some(0);
    }
    fn selection_ids(&self) -> Vec<i64> {
        self.selected.rows.iter().filter_map(|row| self.library.ids().get(*row).copied()).collect()
    }
    fn selection_source(&self, rows: &[usize]) -> Option<i32> {
        if self.library.browse.page == Page::Library && self.library.browse.source.is_some() {
            return self.library.browse.source.as_ref().map(|source| source.as_raw());
        }
        let mut sources =
            rows.iter().map(|row| self.library.row(*row).and_then(|track| track.source_id));
        let source = sources.next().flatten()?;
        sources.all(|other| other == Some(source)).then_some(source)
    }
    fn begin_playlist_edit(&mut self, target: Option<i64>, name: String) {
        self.category_focus = None;
        self.playlist_draft = Some(PlaylistDraft {
            target,
            name,
            revision: self.library.source_revision(),
            source: self.library.browse.source.clone(),
            first_frame: true,
        });
    }
    fn playlist_editor(&mut self, ui: &mut Ui) {
        let draft = self.playlist_draft.as_mut().expect("playlist draft");
        let response = ui.add_sized(
            vec2(ui.available_width(), 34.0),
            egui::TextEdit::singleline(&mut draft.name)
                .id(Id::unique("inline-playlist"))
                .hint_text("Playlist name"),
        );
        if draft.first_frame {
            response.request_focus();
            response.scroll_to_me(Some(Align::Center));
            draft.first_frame = false;
        }
        let enter =
            ui.input_mut(|input| input.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
        let escape =
            ui.input_mut(|input| input.consume_key(egui::Modifiers::NONE, egui::Key::Escape));
        if enter && (draft.name.trim().is_empty() || self.library.writing()) {
            response.request_focus();
        }
        if escape || response.lost_focus() && !enter {
            self.playlist_draft = None;
        } else if enter && !draft.name.trim().is_empty() && !self.library.writing() {
            let result = if let Some(id) = draft.target {
                self.library.rename(id, draft.name.trim())
            } else {
                self.library.create_playlist(draft.name.trim(), &[], "Playlist created.")
            };
            if result.is_ok() {
                self.playlist_draft = None;
            }
            self.library.action(result);
        }
    }
    fn category_keyboard(&mut self, ui: &mut Ui) {
        if ui.input(|input| input.modifiers.command && input.key_pressed(egui::Key::F)) {
            self.category_focus = None;
        }
        let Some(field) = self.category_focus else {
            return;
        };
        if self.dialogs.open.is_some()
            || self.dialogs.smart.is_some()
            || self.playlist_draft.is_some()
            || self.library.browse.page != Page::Library
        {
            return;
        }
        let events = ui.input_mut(|input| {
            let mut claimed = Vec::new();
            input.events.retain(|event| {
                let owned = matches!(
                    event,
                    egui::Event::Text(_)
                        | egui::Event::Key {
                            key: egui::Key::Backspace | egui::Key::Escape | egui::Key::Enter,
                            pressed: true,
                            ..
                        }
                );
                if owned {
                    claimed.push(event.clone());
                }
                !owned
            });
            claimed
        });
        let mut text = self.library.browse.categories[field].name_filter.clone();
        let previous = text.clone();
        for event in events {
            match event {
                egui::Event::Text(value) => text.push_str(&value),
                egui::Event::Key {
                    key: egui::Key::Backspace,
                    pressed: true,
                    ..
                } => {
                    text.pop();
                }
                egui::Event::Key {
                    key: egui::Key::Escape,
                    pressed: true,
                    ..
                } => text.clear(),
                egui::Event::Key {
                    key: egui::Key::Enter,
                    pressed: true,
                    ..
                } if !self.library.browse.searching => {
                    let result = self
                        .library
                        .category_query()
                        .and_then(|query| self.library.run_category(query, CategoryAction::Play));
                    self.library.action(result);
                }
                _ => {}
            }
        }
        if text != previous {
            self.library.filter_category(field, text);
            self.search_at = Some(Instant::now() + SEARCH_DELAY);
            ui.ctx().request_repaint_after(SEARCH_DELAY);
        }
    }
    fn top_bar(&mut self, ui: &mut Ui) {
        let remote_selected =
            self.library.using_remote || self.library.connecting || self.choosing_remote;
        let loading = self.library.remote_loading();
        ui.horizontal_centered(|ui| {
            ui.allocate_ui_with_layout(
                vec2(170.0, 26.0),
                Layout::left_to_right(Align::Center),
                |ui| {
                    if let Some(remote) =
                        widgets::source_switcher(ui, remote_selected, self.reduced_motion)
                    {
                        self.source(remote);
                    }
                },
            );
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                if icon_button_size(ui, Icon::Settings, "Settings", false, false, vec2(28.0, 26.0))
                    .clicked()
                {
                    let result = self.dialogs.settings(self.library.core());
                    self.library.action(result);
                }
                if icon_button_size(
                    ui,
                    Icon::Equalizer,
                    "Equalizer",
                    self.eq_enabled,
                    false,
                    vec2(28.0, 26.0),
                )
                .clicked()
                {
                    let result = self.dialogs.equalizer(self.library.core());
                    self.library.action(result);
                }
                if icon_button_size(
                    ui,
                    Icon::Monitor,
                    "Visualizers",
                    self.visualizer_active,
                    false,
                    vec2(28.0, 26.0),
                )
                .clicked()
                {
                    let result = self.dialogs.visualizers(self.library.core());
                    self.library.action(result);
                }
                if !loading
                    && !self.library.using_remote
                    && icon_button_size(
                        ui,
                        Icon::Folder,
                        "Music folders",
                        false,
                        false,
                        vec2(28.0, 26.0),
                    )
                    .clicked()
                {
                    self.dialogs.folders();
                }
                self.toolbar_search(ui, loading);
            });
        });
    }
    fn sidebar(&mut self, ui: &mut Ui) {
        ui.spacing_mut().item_spacing = vec2(4.0, 4.0);
        ui.label(RichText::new("Sources").color(MUTED));
        if matches!(
            self.library.index_state,
            ::musikcore::IndexerState::Indexing | ::musikcore::IndexerState::Stopping
        ) {
            ui.label(
                RichText::new(format!("Indexing · {}", self.library.index_updates)).color(MUTED),
            );
        }
        let loading = self.library.remote_loading();
        let mut source = self.library.browse.source.clone();
        let source_label = source
            .as_ref()
            .and_then(|id| self.library.browse.sources.iter().find(|entry| &entry.id == id))
            .map_or("All sources", |entry| source_name(&entry.label));
        let mut all_sources_clicked = false;
        ui.add_enabled_ui(!loading && !self.library.browse.sources_loading, |ui| {
            egui::ComboBox::from_id_salt("library-source")
                .width(ui.available_width())
                .selected_text(source_label)
                .show_ui(ui, |ui| {
                    all_sources_clicked =
                        ui.selectable_value(&mut source, None, "All sources").clicked();
                    for entry in &self.library.browse.sources {
                        ui.selectable_value(
                            &mut source,
                            Some(entry.id.clone()),
                            source_name(&entry.label),
                        );
                    }
                });
        });
        if all_sources_clicked {
            self.library.reset_library_filters();
            self.search_at = None;
            self.restore_categories = true;
            if source == self.library.browse.source {
                self.navigate(Page::Library);
            }
        }
        if source != self.library.browse.source {
            let result = self.library.select_library_source(source);
            self.library.action(result);
            if self.library.browse.source_changed {
                self.selected.clear();
                self.scroll_to = Some(0);
            }
        }
        ui.add_space(4.0);
        if widgets::nav(
            ui,
            Icon::Note,
            "Browse",
            loading || self.library.browse.page == Page::Library,
        )
        .clicked()
            && !loading
        {
            self.library.reset_library_filters();
            self.search_at = None;
            self.restore_categories = true;
            self.navigate(Page::Library);
        }
        let queue = widgets::nav(
            ui,
            Icon::Queue,
            "Play queue",
            !loading && self.library.browse.page == Page::Queue,
        );
        let source = self.library.source_revision();
        let allowed = |drag: &DraggedTrack| {
            !loading
                && drag.source == source
                && (drag.category.is_some()
                    || (drag.page == self.library.browse.page
                        && drag.revision == self.library.browse.revision))
        };
        if let Some(drag) = queue.dnd_hover_payload::<DraggedTrack>() {
            if allowed(&drag) {
                ui.painter().rect_stroke(
                    queue.rect.shrink(0.5),
                    4,
                    Stroke::new(2.0, DROP_TARGET),
                    egui::StrokeKind::Inside,
                );
            } else {
                ui.ctx().set_cursor_icon(egui::CursorIcon::NotAllowed);
            }
        }
        if let Some(drag) = queue.dnd_release_payload::<DraggedTrack>()
            && allowed(&drag)
        {
            self.library.notice = None;
            let result = if let Some(query) = &drag.category {
                self.library.run_category(
                    query.clone(),
                    CategoryAction::Queue(::musikcore::InsertPosition::Append),
                )
            } else {
                self.library.queue_ids(&drag.ids, ::musikcore::InsertPosition::Append)
            };
            self.library.action(result);
        }
        if queue.clicked() && !loading {
            self.navigate(Page::Queue);
        }
        if widgets::nav(ui, Icon::Server, "Server settings", false).clicked() && !loading {
            self.dialogs.remote();
        }
        ui.add_space(8.0);
        let smart_enabled =
            !loading && !self.library.writing() && self.library.supports_smart_playlists();
        ui.horizontal(|ui| {
            ui.label(RichText::new("Playlists").color(MUTED));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                if icon_button_size(ui, Icon::Add, "New playlist", false, false, vec2(36.0, 26.0))
                    .clicked()
                    && !loading
                {
                    self.begin_playlist_edit(None, String::new());
                }
                if smart_enabled
                    && icon_button_size(
                        ui,
                        Icon::SmartPlaylist,
                        "New smart playlist",
                        false,
                        false,
                        vec2(36.0, 26.0),
                    )
                    .clicked()
                {
                    self.playlist_draft = None;
                    self.dialogs.smart = Some(crate::smart::Editor::new(&self.library, None));
                }
            });
        });
        let playlist_height = ui.available_height().max(20.0);
        let playlists = if loading {
            Vec::new()
        } else {
            self.library.browse.playlists.clone()
        };
        egui::ScrollArea::vertical().id_salt("sidebar-playlists").max_height(playlist_height).show(
            ui,
            |ui| {
                if self.playlist_draft.as_ref().is_some_and(|draft| draft.target.is_none()) {
                    self.playlist_editor(ui);
                }
                for playlist in playlists {
                    if self
                        .playlist_draft
                        .as_ref()
                        .is_some_and(|draft| draft.target == Some(playlist.id.as_raw()))
                    {
                        self.playlist_editor(ui);
                        continue;
                    }
                    let selected = self.library.browse.page == Page::Playlist(playlist.id.as_raw());
                    let (rect, response) =
                        ui.allocate_exact_size(vec2(ui.available_width(), 34.0), Sense::click());
                    response.widget_info(|| {
                        egui::WidgetInfo::selected(
                            egui::Role::ListBoxOption,
                            ui.is_enabled(),
                            selected,
                            &playlist.name,
                        )
                    });
                    let library_revision = self.library.source_revision();
                    let revision = self.library.browse.revision;
                    let page = self.library.browse.page;
                    let smart = playlist.kind == ::musikcore::PlaylistKind::Smart;
                    let writable = !smart && !self.library.writing();
                    let owner = playlist.source.as_ref().map(|source| source.as_raw());
                    let allowed = |drag: &DraggedTrack| {
                        drag.source == library_revision
                            && (drag.category.is_some()
                                || (drag.page == page && drag.revision == revision))
                            && writable
                            && owner.is_none_or(|id| drag.source_id == Some(id))
                    };
                    let hovering = response.dnd_hover_payload::<DraggedTrack>();
                    if hovering.as_ref().is_some_and(|drag| !allowed(drag)) {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::NotAllowed);
                    }
                    let drag = hovering.filter(|drag| allowed(drag));
                    ui.painter().rect_filled(
                        rect,
                        0,
                        if drag.is_some() {
                            DROP_TARGET
                        } else if selected || response.hovered() {
                            TILE
                        } else {
                            Color32::TRANSPARENT
                        },
                    );
                    if selected && drag.is_none() {
                        ui.painter().rect_stroke(
                            rect.shrink(0.5),
                            0,
                            Stroke::new(1.0, widgets::ACCENT),
                            egui::StrokeKind::Inside,
                        );
                    }
                    widgets::sidebar_label(
                        ui.painter(),
                        rect,
                        if smart {
                            Icon::SmartPlaylist
                        } else {
                            Icon::Playlist
                        },
                        &playlist.name,
                        if drag.is_some() {
                            BASE
                        } else {
                            TEXT
                        },
                    );
                    if response.clicked() {
                        self.navigate(Page::Playlist(playlist.id.as_raw()));
                    }
                    response.context_menu(|ui| {
                        ui.spacing_mut().button_padding.x = MENU_HORIZONTAL_PADDING;
                        if smart_enabled && smart {
                            if ui.button("Edit rules…").clicked() {
                                self.playlist_draft = None;
                                self.dialogs.smart = Some(crate::smart::Editor::new(
                                    &self.library,
                                    Some(playlist.id.clone()),
                                ));
                                ui.close();
                            }
                            if selected
                                && self
                                    .library
                                    .open_snapshot(playlist.id.as_raw(), revision)
                                    .is_some()
                                && ui.button("Save a fixed copy…").clicked()
                            {
                                self.dialogs.smart =
                                    Some(crate::smart::Editor::copy(&self.library, &playlist));
                                ui.close();
                            }
                            ui.separator();
                        }
                        if ui.button("Rename playlist").clicked() {
                            self.begin_playlist_edit(
                                Some(playlist.id.as_raw()),
                                playlist.name.clone(),
                            );
                            ui.close();
                        }
                        if ui.button("Delete playlist").clicked() {
                            self.dialogs
                                .open(Editor::Delete(playlist.id.as_raw(), playlist.name.clone()));
                            ui.close();
                        }
                    });
                    if let Some(drag) = response.dnd_release_payload::<DraggedTrack>()
                        && allowed(&drag)
                    {
                        self.library.notice = None;
                        let result = if let Some(query) = &drag.category {
                            self.library.run_category(
                                query.clone(),
                                CategoryAction::Append(playlist.id.as_raw()),
                            )
                        } else {
                            self.library.check_playlist_selection().and_then(|()| {
                                self.library.append_tracks(playlist.id.as_raw(), &drag.ids, false)
                            })
                        };
                        self.library.action(result);
                    }
                }
            },
        );
    }
    fn toolbar_search(&mut self, ui: &mut Ui, loading: bool) {
        let width: f32 = if ui.ctx().content_rect().width() < 820.0 {
            140.0
        } else {
            226.0
        };
        let (rect, _) =
            ui.allocate_exact_size(vec2(width.min(ui.available_width()), 26.0), Sense::hover());
        let geometry =
            crate::geometry::SearchField::new(rect, !self.library.browse.filter.is_empty());
        ui.painter().rect_filled(geometry.search, 4, TILE);
        ui.painter().rect_stroke(
            geometry.search,
            4,
            Stroke::new(
                1.0,
                if loading || self.library.browse.filter.is_empty() {
                    LINE
                } else {
                    ACCENT
                },
            ),
            egui::StrokeKind::Inside,
        );
        let mut search = ui.new_child(
            UiBuilder::new().max_rect(geometry.search).layout(Layout::left_to_right(Align::Center)),
        );
        let ui = &mut search;
        ui.set_clip_rect(geometry.search);
        ui.spacing_mut().interact_size.y = geometry.input.height();

        if loading {
            let status = if self.library.connecting {
                "Connecting…"
            } else {
                "Loading…"
            };
            let mut label = geometry.search.shrink2(vec2(8.0, 0.0));
            if !self.reduced_motion {
                let center = pos2(label.left() + 8.0, label.center().y);
                let spinner = Rect::from_center_size(center, vec2(16.0, 16.0));
                ui.put(spinner, egui::Spinner::new().size(16.0).color(ACCENT));
                label.min.x += 22.0;
            }
            clipped_text(ui.painter(), label, status, MUTED, 13.0, false);
            return;
        }
        let id = egui::Id::unique("library-search");
        let escape = self.dialogs.open.is_none()
            && self.dialogs.smart.is_none()
            && ui.memory(|m| m.has_focus(id) || m.had_focus_last_frame(id))
            && ui.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Escape));
        let response = ui.put(
            geometry.input,
            egui::TextEdit::singleline(&mut self.library.browse.filter)
                .id(id)
                .hint_text("Search your library")
                .frame(Frame::NONE)
                .margin(egui::Margin::ZERO)
                .align(egui::Align2::LEFT_CENTER),
        );
        if ui.input(|i| i.modifiers.command && i.key_pressed(egui::Key::F)) {
            response.request_focus();
        }
        if response.has_focus() {
            self.category_focus = None;
        }
        let mut changed = response.changed();
        if escape
            || (!self.library.browse.filter.is_empty()
                && ui
                    .put(geometry.clear, egui::Button::new("×").frame(false))
                    .on_hover_text("Clear search")
                    .clicked())
        {
            self.library.browse.filter.clear();
            changed = true;
            if escape {
                response.surrender_focus();
            } else {
                response.request_focus();
            }
            self.restore_categories = true;
        }
        if response.lost_focus() && ui.input(|i| i.key_pressed(egui::Key::Enter)) {
            self.search_at = Some(Instant::now());
        }
        if changed
            && !self.library.browse.filter.is_empty()
            && self.library.browse.page != Page::Library
        {
            self.search_at = None;
            let result = self.library.select_library_source(None);
            if result.is_ok() {
                self.library.clear_category_filters();
                self.navigate(Page::Library);
            } else {
                self.library.action(result);
            }
        } else if changed {
            self.search_at = Some(Instant::now() + SEARCH_DELAY);
            ui.ctx().request_repaint_after(SEARCH_DELAY);
        }
    }
    fn browse_status(&mut self, ui: &mut Ui) {
        if let Some(notice) = &self.library.notice {
            let message = notice.text.clone();
            let error = notice.error;

            let text_width = (ui.available_width() - 48.0).max(40.0);
            let mut job = egui::text::LayoutJob::simple(
                message.clone(),
                FontId::proportional(12.0),
                TEXT,
                text_width,
            );
            job.wrap.max_rows = 3;
            let galley = ui.painter().layout_job(job);
            let height = (galley.size().y + 12.0).max(32.0);
            let (rect, _) =
                ui.allocate_exact_size(vec2(ui.available_width(), height), Sense::hover());
            ui.painter().rect_filled(
                rect,
                4,
                if error {
                    Color32::from_rgb(104, 47, 36)
                } else {
                    Color32::from_rgb(62, 66, 36)
                },
            );
            ui.painter().rect_stroke(rect, 4, Stroke::new(1.0, LINE), egui::StrokeKind::Inside);
            ui.painter().galley(
                pos2(rect.left() + 8.0, rect.center().y - galley.size().y / 2.0),
                galley,
                TEXT,
            );
            let close = Rect::from_center_size(
                pos2(rect.right() - 16.0, rect.center().y),
                vec2(26.0, 26.0),
            );
            let dismiss = ui
                .put(close, egui::Button::new("×").frame(false))
                .on_hover_text(format!("Dismiss message\n{message}"))
                .clicked();
            if dismiss {
                self.library.notice = None;
            }
        }
        if let Some(at) = self.search_at {
            if Instant::now() >= at {
                self.search_at = None;
                self.selected.clear();
                self.scroll_to = Some(0);
                let result = self.library.refresh();
                self.library.action(result);
            } else {
                ui.ctx().request_repaint_after(at.saturating_duration_since(Instant::now()));
            }
        }
    }
    fn categories(&mut self, ui: &mut Ui, loading: bool) {
        let height = self.category_height.clamp(72.0, (ui.available_height() - 150.0).max(72.0));
        let mut changed = false;
        ui.allocate_ui_with_layout(
            vec2(ui.available_width(), height),
            Layout::left_to_right(Align::Min),
            |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                let width = (ui.available_width() - 16.0) / 3.0;
                for i in 0..3 {
                    ui.push_id(i, |ui| {
                        Frame::new()
                            .fill(TILE)
                            .stroke(
                                self.library
                                    .category_rank(i)
                                    .map_or(Stroke::new(1.0, LINE), |rank| {
                                        Stroke::new(2.0, [ACCENT, PLAYING, RED][rank])
                                    }),
                            )
                            .inner_margin(if self.library.category_rank(i).is_some() {
                                0
                            } else {
                                1
                            })
                            .corner_radius(8)
                            .show(ui, |ui| {
                                ui.with_layout(Layout::top_down(Align::Min), |ui| {
                                    ui.spacing_mut().item_spacing.y = 0.0;
                                    ui.set_width(width - 4.0);
                                    ui.set_height(height - 4.0);
                                    let (label, _) = ui.allocate_exact_size(
                                        vec2(width - 4.0, 26.0),
                                        Sense::hover(),
                                    );
                                    let heading = format!("{}{}", ["Genres", "Artists", "Albums"][i], if self.library.browse.categories[i].name_filter.is_empty() { String::new() } else { format!(" · {}", self.library.browse.categories[i].name_filter) });
                                    clipped_text_font(ui.painter(), label.shrink2(vec2(8.0, 0.0)), &heading, ACCENT, widgets::bold(13.0), false);
                                    if loading {
                                        for row in 0..((height - 28.0) / ROW_HEIGHT) as usize {
                                            let rect = Rect::from_min_size(
                                                ui.cursor().min
                                                    + vec2(8.0, row as f32 * ROW_HEIGHT),
                                                vec2((width - 20.0).max(0.0), ROW_HEIGHT),
                                            );
                                            placeholder(ui, rect, width * 0.55);
                                        }
                                        return;
                                    }
                                    let selected = self.library.browse.categories[i].selected.clone();
                                    let all = Choice {
                                        id: i64::MIN,
                                        name: ["All genres", "All artists", "All albums"][i].into(),
                                    };
                                    let category = &self.library.browse.categories[i];
                                    let mut count = category.row_count();
                                    if category.total == 0 && (self.library.category_loading(i) || category.failed_pages.contains(&0)) {
                                        count = count.max(((height - 28.0) / ROW_HEIGHT).ceil() as usize);
                                    }
                                    let scroll_id = ("category", i, self.library.source_revision());
                                    let mut scroll = egui::ScrollArea::vertical()
                                        .id_salt(scroll_id)
                                        .auto_shrink([false, false])
                                        .max_height(height - 28.0);
                                    if !self.library.category_initial_loading(i) &&
                                        self.library.browse.category_scroll[i].is_some_and(|row| row < category.total) {
                                        let row = self.library.browse.category_scroll[i].take().unwrap_or_default();
                                        let top = (row + category.pinned.len() + 1) as f32 * ROW_HEIGHT;
                                        let offset = egui::scroll_area::State::load(ui.ctx(), ui.make_persistent_id(scroll_id))
                                            .map_or(0.0, |state| state.clamped_offset().y);
                                        if top < offset || top + ROW_HEIGHT > offset + height - 28.0 {
                                            scroll = scroll.animated(false).vertical_scroll_offset((top - ROW_HEIGHT).max(0.0));
                                        }
                                    } else if self.restore_categories {
                                        let index = selected.iter().filter_map(|choice| {
                                            self.library.browse.categories[i].position(choice.id)
                                        }).next().map_or(0, |row| row + 1);
                                        scroll = scroll.vertical_scroll_offset(
                                            index.saturating_sub(1) as f32 * ROW_HEIGHT,
                                        );
                                    }
                                    scroll.show_rows(
                                        ui,
                                        ROW_HEIGHT,
                                        count.saturating_add(1),
                                        |ui, range| {
                                            let result = self.library.category_viewport(
                                                i, range.start.saturating_sub(1)..range.end.saturating_sub(1),
                                            );
                                            self.library.action(result);
                                            for index in range {
                                                let choice = if index == 0 {
                                                    Some(all.clone())
                                                } else {
                                                    self.library.browse.categories[i].choice_at(index - 1).cloned()
                                                };
                                                let Some(choice) = choice else {
                                                    let category = &self.library.browse.categories[i];
                                                    let offset = category.page_offset(index - 1);
                                                    let failed = category.failed_pages.contains(&offset);
                                                    let (rect, response) = ui.allocate_exact_size(
                                                        vec2(width - 4.0, ROW_HEIGHT),
                                                        if failed { Sense::click() } else { Sense::hover() },
                                                    );
                                                    if failed {
                                                        clipped_text(ui.painter(), rect.shrink2(vec2(8.0, 0.0)), "Retry loading", MUTED, 13.0, false);
                                                        if response.clicked() {
                                                            let result = self.library.retry_category_page(i, offset);
                                                            self.library.action(result);
                                                        }
                                                    } else {
                                                        placeholder(ui, rect.shrink2(vec2(8.0, 0.0)), width * 0.55);
                                                    }
                                                    continue;
                                                };
                                                let label = model::category_label(&choice.name);
                                                let active = if index == 0 {
                                                    selected.is_empty()
                                                } else {
                                                    selected.iter().any(|value| value.id == choice.id)
                                                };
                                                let playing_name = [
                                                    self.library.playing.genre.as_str(),
                                                    self.library.playing.artist.as_str(),
                                                    self.library.playing.album.as_str(),
                                                ][i];
                                                let playing = self.library.playing_in_view()
                                                    && index != 0
                                                    && !playing_name.is_empty()
                                                    && choice
                                                        .name
                                                        .eq_ignore_ascii_case(playing_name);
                                                let (rect, response) = ui.allocate_exact_size(
                                                    vec2(width - 4.0, ROW_HEIGHT),
                                                    Sense::CLICK | Sense::DRAG,
                                                );
                                                response.widget_info(|| {
                                                    egui::WidgetInfo::selected(
                                                        egui::Role::ListBoxOption,
                                                        ui.is_enabled(),
                                                        active,
                                                        label,
                                                    )
                                                });
                                                row_surface(
                                                    ui,
                                                    rect,
                                                    0,
                                                    active,
                                                    playing,
                                                    response.hovered(),
                                                );
                                                clipped_text(
                                                    ui.painter(),
                                                    rect.shrink2(vec2(8.0, 0.0)),
                                                    label,
                                                    if playing {
                                                        BASE
                                                    } else {
                                                        TEXT
                                                    },
                                                    13.0,
                                                    false,
                                                );
                                                if response.clicked() || response.drag_started() {
                                                    self.category_focus = Some(i);
                                                    let modifiers = ui.input(|input| input.modifiers);
                                                    if index == 0 {
                                                        self.restore_categories = true;
                                                    }
                                                    if !response.drag_started() || !active {
                                                        changed |= self.library.select_category_with_modifiers(
                                                            i, (index != 0).then(|| choice.clone()), modifiers.shift, modifiers.command || modifiers.ctrl,
                                                        );
                                                    }
                                                }
                                                response.context_menu(|ui| {
                                                    for (label, action) in [("Play", CategoryAction::Play), ("Play next", CategoryAction::Queue(::musikcore::InsertPosition::PlayNext)), ("Add to queue", CategoryAction::Queue(::musikcore::InsertPosition::Append))] {
                                                        if ui.button(label).clicked() {
                                                            if index != 0 && !active { self.library.select_category(i, Some(choice.clone())); changed = true; }
                                                            let result = self.library.category_query().and_then(|query| self.library.run_category(query, action));
                                                            self.library.action(result); ui.close();
                                                        }
                                                    }
                                                });
                                                if response.double_clicked() {
                                                    let query = self.library.category_query();
                                                    let result = query.and_then(|query| self.library.run_category(query, CategoryAction::Play));
                                                    self.library.action(result);
                                                }
                                                if response.drag_started() && let Ok(query) = self.library.category_query() {
                                                    response.dnd_set_drag_payload(DraggedTrack {
                                                        source: self.library.source_revision(),
                                                        source_id: self.library.browse.source.as_ref().map(|source| source.as_raw()),
                                                        revision: self.library.browse.revision,
                                                        page: Page::Library,
                                                        row: 0, rows: Vec::new(), ids: Vec::new(),
                                                        category: Some(query),
                                                        title: label.to_owned(),
                                                    });
                                                }
                                            }
                                        },
                                    );
                                });
                            });
                    });
                }
            },
        );
        ui.add_space(7.0);
        let (rect, response) =
            ui.allocate_exact_size(vec2(ui.available_width(), 6.0), Sense::drag());
        let response = response.on_hover_cursor(egui::CursorIcon::ResizeVertical);
        let center = rect.center();
        ui.painter().line_segment(
            [center - vec2(15.0, 0.0), center + vec2(15.0, 0.0)],
            Stroke::new(
                1.0,
                if response.hovered() || response.dragged() {
                    MUTED
                } else {
                    LINE
                },
            ),
        );
        if response.dragged() {
            self.category_height = (height + response.drag_delta().y)
                .clamp(72.0, (ui.available_height() + height - 150.0).max(72.0));
        }
        ui.add_space(7.0);
        if changed {
            self.search_at = None;
            self.selected.clear();
            self.scroll_to = Some(0);
            let result = self.library.refresh();
            self.library.action(result);
        }
    }
    fn meter(&mut self, ui: &mut Ui) {
        let now = Instant::now();
        let elapsed = now.duration_since(self.spectrum_at);
        let playing = self.library.playback_state.transport_state
            == ::musikcore::PlaybackTransportState::Playing;
        if elapsed >= SPECTRUM_INTERVAL || self.spectrum.levels.is_empty() {
            let frame = if playing {
                self.library.core().visualizers().spectrum().ok()
            } else {
                None
            };
            self.spectrum.update(
                ui.available_width(),
                frame.as_ref().map(|frame| (&frame.bins, frame.sample_rate_hz)),
                elapsed.as_secs_f32(),
            );
            self.spectrum_at = now;
        }
        let (rect, _) = ui.allocate_exact_size(vec2(ui.available_width(), 26.0), Sense::hover());
        let bands = self.spectrum.levels.len();
        if bands > 0 {
            const SEGMENTS: usize = 8;
            let scale = ui.ctx().pixels_per_point();
            let snap = |value: f32| (value * scale).round() / scale;
            let width = rect.width() / bands as f32;
            let segment_width = snap((width - 3.0).max(1.0));
            let segment_height = snap(2.0).max(1.0 / scale);
            let pitch = segment_height + snap(1.0).max(1.0 / scale);
            let stack_height = (SEGMENTS - 1) as f32 * pitch + segment_height;
            let baseline = snap(rect.center().y + stack_height / 2.0);
            for (band, level) in self.spectrum.levels.iter().enumerate() {
                let active = (level * SEGMENTS as f32).ceil() as usize;
                let left = snap(rect.left() + band as f32 * width + (width - segment_width) / 2.0);
                for row in 0..SEGMENTS {
                    let color = if row == 7 {
                        RED
                    } else if row >= 5 {
                        PLAYING
                    } else {
                        ACCENT
                    };
                    let min = pos2(left, baseline - segment_height - row as f32 * pitch);
                    ui.painter().rect_filled(
                        Rect::from_min_size(min, vec2(segment_width, segment_height)),
                        0.0,
                        if row < active {
                            color
                        } else {
                            color.gamma_multiply(0.13)
                        },
                    );
                }
            }
        }
        if playing || self.spectrum.levels.iter().any(|v| *v > 0.0) {
            ui.ctx().request_repaint_after(SPECTRUM_INTERVAL);
        }
    }
    fn cell_rects(&self, rect: Rect) -> Vec<(Column, Rect)> {
        let available = (rect.width() - 56.0).max(0.0);
        let minimum = 28.0_f32.min(available / 5.0);
        let number = 38.0_f32.min(available - 4.0 * minimum);
        let time = 64.0_f32.min(available - number - 3.0 * minimum);
        let extra = available - number - time - 3.0 * minimum;
        let mut x = rect.left() + 8.0;
        self.columns
            .iter()
            .map(|column| {
                let width = match self.column_shares {
                    Some(shares) => {
                        minimum + shares[*column as usize] * (available - 5.0 * minimum)
                    }
                    None => match column {
                        Column::Number => number,
                        Column::Title => minimum + extra * 2.0 / 4.4,
                        Column::Artist | Column::Album => minimum + extra * 1.2 / 4.4,
                        Column::Time => time,
                    },
                };
                let cell = Rect::from_min_size(pos2(x, rect.top()), vec2(width, rect.height()));
                x += width + 10.0;
                (*column, cell)
            })
            .collect()
    }
    fn tracks(&mut self, ui: &mut Ui, loading: bool) {
        let width = ui.available_width();
        let (header, _) = ui.allocate_exact_size(vec2(width, 26.0), Sense::hover());
        ui.painter().rect_filled(header, 0, TILE);

        let cells = self.cell_rects(header);
        for (index, &(column, rect)) in cells.iter().enumerate() {
            /* grow the control around the label to preserve alignment with
            track cells while leaving breathing room inside the hover fill. */
            let mut control = rect.expand2(vec2(HEADER_HORIZONTAL_PADDING, 0.0));
            if let Some(&(next, neighbor)) = cells.get(index + 1) {
                let divider = Rect::from_min_max(
                    pos2(rect.right(), rect.top()),
                    pos2(neighbor.left() - HEADER_HORIZONTAL_PADDING, rect.bottom()),
                );
                control.max.x = divider.left();
                let handle = ui
                    .interact(
                        divider,
                        Id::unique(("column-divider", column.label())),
                        Sense::drag(),
                    )
                    .on_hover_cursor(egui::CursorIcon::ResizeHorizontal);
                if handle.dragged() {
                    let available: f32 = cells.iter().map(|(_, cell)| cell.width()).sum();
                    let minimum = 28.0_f32.min(available / 5.0);
                    let flexible = available - 5.0 * minimum;
                    if flexible > 0.0 {
                        let delta = handle.drag_delta().x.clamp(
                            -(rect.width() - minimum).max(0.0),
                            (neighbor.width() - minimum).max(0.0),
                        );
                        // Store the flexible width by column so it follows the heading when moved.
                        let mut shares = [0.0; 5];
                        for &(key, cell) in &cells {
                            shares[key as usize] = (cell.width() - minimum).max(0.0) / flexible;
                        }
                        shares[column as usize] += delta / flexible;
                        shares[next as usize] -= delta / flexible;
                        self.column_shares = Some(shares);
                    }
                }
            }
            let response = ui.interact(
                control,
                Id::unique(("column", column.label())),
                Sense::click_and_drag(),
            );
            response.widget_info(|| {
                egui::WidgetInfo::labeled(egui::Role::Button, true, column.label())
            });
            if !loading && response.hovered() {
                ui.painter().rect_filled(control, 2, Color32::from_white_alpha(18));
            }
            ui.painter().line_segment(
                [
                    pos2(rect.right() + 4.0, rect.top() + 4.0),
                    pos2(rect.right() + 4.0, rect.bottom() - 4.0),
                ],
                Stroke::new(1.0, LINE),
            );
            let sorted = self.library.browse.page == Page::Library
                && Some(self.library.browse.order) == column.order();
            let label = column.label();
            let ink = if response.dragged() {
                MUTED.gamma_multiply(0.55)
            } else {
                MUTED
            };
            clipped_text(ui.painter(), rect, label, ink, 12.0, false);
            if sorted {
                let x = rect.left()
                    + ui.painter()
                        .layout_no_wrap(label.into(), FontId::proportional(12.0), MUTED)
                        .size()
                        .x
                    + 7.0;
                let y = rect.center().y;
                let sign = if self.library.browse.descending {
                    1.0
                } else {
                    -1.0
                };
                ui.painter().add(egui::Shape::convex_polygon(
                    vec![
                        pos2(x - 3.0, y - sign * 2.0),
                        pos2(x + 3.0, y - sign * 2.0),
                        pos2(x, y + sign * 2.0),
                    ],
                    MUTED,
                    Stroke::NONE,
                ));
            }
            if !loading
                && response.clicked()
                && self.library.browse.page == Page::Library
                && let Some(order) = column.order()
            {
                if sorted {
                    self.library.browse.descending = !self.library.browse.descending;
                } else {
                    self.library.browse.order = order;
                    self.library.browse.descending = false;
                }
                let result = self.library.refresh();
                self.library.action(result);
            }
            response.dnd_set_drag_payload(DraggedColumn(column));
            if response.dragged()
                && let Some(pointer) = ui.ctx().pointer_interact_pos()
            {
                let painter = ui.ctx().layer_painter(egui::LayerId::new(
                    egui::Order::Tooltip,
                    Id::unique("column-drag"),
                ));
                let bounds = ui.ctx().content_rect();
                let size = vec2(rect.width().clamp(56.0, 112.0), header.height());
                let offset = vec2(12.0, 14.0);
                let mut corner = pointer + offset;
                if corner.x + size.x > bounds.right() {
                    corner.x = pointer.x - offset.x - size.x;
                }
                if corner.y + size.y > bounds.bottom() {
                    corner.y = pointer.y - offset.y - size.y;
                }
                let preview = Rect::from_min_size(corner, size);
                painter.rect_filled(preview, 3, TILE);
                painter.rect_stroke(preview, 3, Stroke::new(1.0, MUTED), egui::StrokeKind::Inside);
                clipped_text(&painter, preview.shrink2(vec2(8.0, 0.0)), label, TEXT, 12.0, false);
                ui.ctx().set_cursor_icon(egui::CursorIcon::Grabbing);
            }
        }
        // Resolve one insertion slot for the whole header, including divider hit areas.
        if let Some(drag) = egui::DragAndDrop::payload::<DraggedColumn>(ui.ctx())
            && let Some(pointer) = ui.ctx().pointer_interact_pos().filter(|p| header.contains(*p))
            && let Some(from) = self.columns.iter().position(|key| *key == drag.0)
        {
            let slot = cells.partition_point(|(_, rect)| rect.center().x < pointer.x);
            let to = slot - usize::from(from < slot);
            if from != to {
                let x = cells.get(slot).map_or_else(
                    || cells.last().unwrap().1.right() + HEADER_HORIZONTAL_PADDING,
                    |(_, rect)| rect.left() - HEADER_HORIZONTAL_PADDING,
                );
                ui.painter().vline(x, header.y_range(), Stroke::new(2.0, DROP_TARGET));
                if ui.input(|input| input.pointer.primary_released()) {
                    egui::DragAndDrop::take_payload::<DraggedColumn>(ui.ctx());
                    model::move_row(&mut self.columns, from, to);
                }
            }
        }
        ui.spacing_mut().item_spacing.y = 0.0;
        if loading {
            let rows = (ui.available_height() / ROW_HEIGHT) as usize;
            for index in 0..rows {
                let (rect, _) = ui.allocate_exact_size(vec2(width, ROW_HEIGHT), Sense::hover());
                row_surface(ui, rect, index, false, false, false);
                for (column, cell) in self.cell_rects(rect) {
                    track_placeholder(ui, index, column, cell);
                }
            }
            return;
        }
        let count = self.library.count();
        let mut play = None;
        let mut reorder = None;
        let mut remove = None;
        let mut jump = std::mem::take(&mut self.jump_revealed_track);
        let scroll_id = ("tracks", self.library.source_revision(), self.library.browse.page);
        let state_id = ui.make_persistent_id(scroll_id);
        let mut scroll =
            egui::ScrollArea::vertical().id_salt(scroll_id).auto_shrink([false, false]);
        let requested_row = self.scroll_to.take();
        if requested_row.is_some() {
            self.revealed_track_row = requested_row.filter(|_| jump);
        }
        if let Some(row) = self.revealed_track_row.filter(|row| *row < count) {
            let height = ui.available_height().max(ROW_HEIGHT);
            let offset = egui::scroll_area::State::load(ui.ctx(), state_id)
                .map_or(0.0, |state| state.unclamped_offset().y);
            let top = row as f32 * ROW_HEIGHT;
            if jump || top < offset || top + ROW_HEIGHT > offset + height + 0.5 {
                // Clear the old animation and keep the row visible as the layout settles.
                egui::scroll_area::State::default().store(ui.ctx(), state_id);
                let max_offset = (count as f32 * ROW_HEIGHT - height).max(0.0);
                let target = top + (ROW_HEIGHT - height) * 0.5;
                scroll =
                    scroll.animated(false).vertical_scroll_offset(target.clamp(0.0, max_offset));
                jump = true;
            }
        } else if let Some(row) = requested_row
            && (row < self.viewport.start || row >= self.viewport.end || row == 0)
        {
            scroll = scroll.vertical_scroll_offset(row as f32 * ROW_HEIGHT);
        }
        let table_id =
            Id::unique(("track-list", self.library.source_revision(), self.library.browse.page));
        let table_focus = ui.interact(
            ui.available_rect_before_wrap(),
            table_id,
            Sense::focusable_noninteractive(),
        );
        table_focus.widget_info(|| egui::WidgetInfo::labeled(egui::Role::ListBox, true, "Tracks"));
        if std::mem::take(&mut self.focus_revealed_track) {
            table_focus.request_focus();
        }
        if table_focus.has_focus() {
            ui.memory_mut(|m| {
                m.set_focus_lock_filter(
                    table_id,
                    egui::EventFilter {
                        vertical_arrows: true,
                        horizontal_arrows: true,
                        ..Default::default()
                    },
                )
            });
        }
        let focus_row = self.selected.focus.filter(|_| table_focus.has_focus());
        if table_focus.has_focus()
            && ui.input(|input| input.modifiers.command && input.key_pressed(egui::Key::A))
        {
            self.selected.all(count);
        }

        scroll.show_rows(ui, ROW_HEIGHT, count, |ui, range| {
            self.viewport = range.clone();
            if jump {
                self.library.jump_viewport(range.clone(), ui.ctx());
            } else {
                self.library.viewport(range.clone(), ui.ctx());
            }
            for index in range {
                ui.push_id(index, |ui| {
                    let (rect, _) = ui.allocate_exact_size(vec2(width, ROW_HEIGHT), Sense::hover());
                    let response = ui.interact(
                        rect,
                        Id::unique((
                            "track-row",
                            self.library.source_revision(),
                            self.library.browse.page,
                            index,
                        )),
                        Sense::CLICK | Sense::DRAG,
                    );
                    let id = self.library.ids()[index];
                    let selected = self.selected.rows.contains(&index);
                    let playing = self.library.playing_in_view()
                        && if self.library.browse.page == Page::Queue {
                            self.library.current_queue_row() == Some(index)
                        } else {
                            self.library.playing.id == id
                        };
                    let row = self
                        .library
                        .row(index)
                        .or_else(|| playing.then_some(&self.library.playing));
                    let title = row.as_ref().map_or("Loading track", |row| row.title.as_str());
                    response.widget_info(|| {
                        egui::WidgetInfo::selected(
                            egui::Role::ListBoxOption,
                            ui.is_enabled(),
                            selected,
                            title,
                        )
                    });
                    row_surface(ui, rect, index, selected, playing, response.hovered());
                    let color = if playing {
                        BASE
                    } else {
                        TEXT
                    };
                    let muted = if playing {
                        BASE
                    } else {
                        MUTED
                    };
                    for (column, cell) in self.cell_rects(rect) {
                        if let Some(row) = &row {
                            let value = match column {
                                Column::Number => Cow::Owned((index + 1).to_string()),
                                Column::Title => {
                                    if row.title.is_empty() {
                                        Cow::Borrowed("Untitled track")
                                    } else {
                                        Cow::Borrowed(row.title.as_str())
                                    }
                                }
                                Column::Artist => Cow::Borrowed(row.artist.as_str()),
                                Column::Album => Cow::Borrowed(row.album.as_str()),
                                Column::Time => Cow::Owned(model::time(row.duration)),
                            };
                            let elided = clipped_text_font(
                                ui.painter(),
                                cell,
                                &value,
                                if column == Column::Title {
                                    color
                                } else {
                                    muted
                                },
                                if column == Column::Title {
                                    widgets::bold(13.0)
                                } else {
                                    FontId::proportional(13.0)
                                },
                                column == Column::Time,
                            );
                            if elided {
                                ui.interact(
                                    cell,
                                    ui.scope_id().with(("cell-tooltip", column.label())),
                                    Sense::hover(),
                                )
                                .on_hover_text(value.as_ref());
                            }
                        } else if column == Column::Number {
                            clipped_text(
                                ui.painter(),
                                cell,
                                &(index + 1).to_string(),
                                muted,
                                13.0,
                                false,
                            );
                        } else if self.library.failed(index) {
                            if column == Column::Title {
                                clipped_text(
                                    ui.painter(),
                                    cell,
                                    "Could not load track",
                                    MUTED,
                                    13.0,
                                    false,
                                );
                            }
                        } else {
                            track_placeholder(ui, index, column, cell);
                        }
                    }
                    if response.clicked() || response.secondary_clicked() || response.drag_started()
                    {
                        let modifiers = ui.input(|input| input.modifiers);
                        if response.clicked() || !selected {
                            self.selected.select(
                                index,
                                modifiers.shift,
                                modifiers.command || modifiers.ctrl,
                            );
                        }
                        self.category_focus = None;
                        table_focus.request_focus();
                    }
                    if response.double_clicked() {
                        play = Some((index, id));
                    }
                    if selected && table_focus.has_focus() {
                        ui.painter().rect_stroke(
                            rect.shrink(0.5),
                            4,
                            Stroke::new(
                                1.0,
                                if playing {
                                    BASE
                                } else {
                                    TEXT
                                },
                            ),
                            egui::StrokeKind::Inside,
                        );
                        if self.selected.focus == Some(index)
                            && ui.input(|i| i.key_pressed(egui::Key::Enter))
                        {
                            play = Some((index, id));
                        }
                    }
                    if let Some(row) = &row {
                        if response.drag_started() {
                            let rows: Vec<_> = self.selected.rows.iter().copied().collect();
                            let ids = rows.iter().map(|row| self.library.ids()[*row]).collect();
                            response.dnd_set_drag_payload(DraggedTrack {
                                source: self.library.source_revision(),
                                source_id: self.selection_source(&rows),
                                revision: self.library.browse.revision,
                                page: self.library.browse.page,
                                row: index,
                                rows,
                                ids,
                                category: None,
                                title: if self.selected.rows.len() > 1 {
                                    format!("{} tracks", self.selected.rows.len())
                                } else {
                                    row.title.clone()
                                },
                            });
                        }
                        response.context_menu(|ui| {
                            ui.spacing_mut().button_padding.x = MENU_HORIZONTAL_PADDING;
                            if ui.button("Play").clicked() {
                                if self.selected.rows.len() > 1 {
                                    let result = self.library.play_ids(&self.selection_ids());
                                    self.library.action(result);
                                } else {
                                    play = Some((index, id));
                                }
                                ui.close();
                            }
                            if ui.button("Play next").clicked() {
                                let ids = self.selection_ids();
                                let result = self
                                    .library
                                    .queue_ids(&ids, ::musikcore::InsertPosition::PlayNext);
                                self.library.action(result);
                                ui.close();
                            }
                            if ui.button("Add to queue").clicked() {
                                let ids = self.selection_ids();
                                let result = self
                                    .library
                                    .queue_ids(&ids, ::musikcore::InsertPosition::Append);
                                self.library.action(result);
                                ui.close();
                            }
                            if ui.button("Add to playlist").clicked() {
                                if let Err(error) = self.library.check_playlist_selection() {
                                    self.library.action(Err(error));
                                    ui.close();
                                    return;
                                }
                                self.dialogs.open(Editor::AddToPlaylist {
                                    tracks: self.selection_ids(),
                                    source: self.selection_source(
                                        &self.selected.rows.iter().copied().collect::<Vec<_>>(),
                                    ),
                                    selected: None,
                                });
                                ui.close();
                            }
                            if self.library.mutable_rows() {
                                if ui
                                    .button(if self.library.browse.page == Page::Queue {
                                        "Remove from queue"
                                    } else {
                                        "Remove from playlist"
                                    })
                                    .clicked()
                                {
                                    remove = Some(index);
                                    ui.close();
                                }
                                if index > 0 && ui.button("Move up").clicked() {
                                    let rows: Vec<_> = self.selected.rows.iter().copied().collect();
                                    if let Some(first) =
                                        rows.first().copied().filter(|row| *row > 0)
                                    {
                                        reorder = Some((rows, first - 1));
                                    }
                                    ui.close();
                                }
                                if index + 1 < count && ui.button("Move down").clicked() {
                                    let rows: Vec<_> = self.selected.rows.iter().copied().collect();
                                    if let Some(last) =
                                        rows.last().copied().filter(|row| *row + 1 < count)
                                    {
                                        reorder = Some((rows, last + 2));
                                    }
                                    ui.close();
                                }
                            }
                        });
                    }
                    let allowed = |drag: &DraggedTrack| {
                        drag.source == self.library.source_revision()
                            && drag.revision == self.library.browse.revision
                            && drag.page == self.library.browse.page
                            && self.library.mutable_rows()
                            && drag.category.is_none()
                            && !self.library.writing()
                    };
                    if let Some(drag) =
                        response.dnd_hover_payload::<DraggedTrack>().filter(|d| allowed(d))
                    {
                        let after = ui.input(|i| {
                            i.pointer.hover_pos().is_some_and(|p| p.y >= rect.center().y)
                        });
                        let target = model::insertion_position(drag.row, index, after);
                        if target != drag.row {
                            let y = if after {
                                rect.bottom()
                            } else {
                                rect.top()
                            };
                            ui.painter().line_segment(
                                [pos2(rect.left(), y), pos2(rect.right(), y)],
                                Stroke::new(2.0, DROP_TARGET),
                            );
                        }
                    }
                    if let Some(drag) =
                        response.dnd_release_payload::<DraggedTrack>().filter(|d| allowed(d))
                    {
                        let after = ui.input(|i| {
                            i.pointer.hover_pos().is_some_and(|p| p.y >= rect.center().y)
                        });
                        let result =
                            self.library.reorder_rows(&drag.rows, index + usize::from(after));
                        match result {
                            Ok(rows) => {
                                self.selected.clear();
                                for row in rows {
                                    self.selected.select(row, false, true);
                                }
                            }
                            Err(error) => self.library.report(error, true, false),
                        }
                    }
                });
            }
        });
        if count == 0 {
            ui.painter().with_clip_rect(table_focus.rect).text(
                table_focus.rect.center(),
                egui::Align2::CENTER_CENTER,
                if self.library.browse.searching {
                    "Loading…"
                } else if self.library.browse.page == Page::Queue {
                    "The play queue is empty."
                } else if matches!(self.library.browse.page, Page::Playlist(_)) {
                    if self.library.mutable_rows() {
                        "Drag a track onto this playlist to add it."
                    } else {
                        "No tracks match this smart playlist."
                    }
                } else if self.library.browse.filter.is_empty() {
                    "No tracks. Add a music folder to get started."
                } else {
                    "No matching tracks."
                },
                egui::TextStyle::Body.resolve(ui.style()),
                MUTED,
            );
        }
        if let Some(index) = focus_row {
            let next = ui.input(|i| {
                if i.key_pressed(egui::Key::ArrowDown) {
                    Some((index + 1).min(count.saturating_sub(1)))
                } else if i.key_pressed(egui::Key::ArrowUp) {
                    Some(index.saturating_sub(1))
                } else if i.key_pressed(egui::Key::Home) {
                    Some(0)
                } else if i.key_pressed(egui::Key::End) {
                    count.checked_sub(1)
                } else {
                    None
                }
            });
            if let Some(next) = next {
                /* own navigation must consume egui's spatial focus move too. */
                ui.memory_mut(|m| m.move_focus(egui::FocusDirection::None));
                let modifiers = ui.input(|input| input.modifiers);
                if (modifiers.command || modifiers.ctrl) && !modifiers.shift {
                    self.selected.focus = Some(next);
                } else {
                    self.selected.select(
                        next,
                        modifiers.shift,
                        modifiers.command || modifiers.ctrl,
                    );
                }
                self.scroll_to = Some(next);
            }
        }
        if let Some((rows, insertion)) = reorder {
            match self.library.reorder_rows(&rows, insertion) {
                Ok(rows) => {
                    self.selected.clear();
                    for row in rows {
                        self.selected.select(row, false, true);
                    }
                }
                Err(error) => self.library.report(error, true, false),
            }
        }
        if remove.is_some()
            || table_focus.has_focus()
                && ui.input(|input| {
                    input.key_pressed(egui::Key::Delete) || input.key_pressed(egui::Key::Backspace)
                })
                && self.library.mutable_rows()
                && !self.selected.rows.is_empty()
        {
            let rows = self.selected.rows.iter().copied().collect::<Vec<_>>();
            let result = self.library.remove_rows(&rows);
            if result.is_ok() {
                self.selected.clear();
            }
            self.library.action(result);
        }
        if let Some((row, id)) = play {
            let result = self.library.play(row, id);
            self.library.action(result);
        }
        if let Some(drag) = egui::DragAndDrop::payload::<DraggedTrack>(ui.ctx())
            && let Some(pointer) = ui.input(|i| i.pointer.hover_pos())
        {
            let painter = ui
                .ctx()
                .layer_painter(egui::LayerId::new(egui::Order::Tooltip, Id::unique("track-drag")));
            let rect = Rect::from_min_size(pointer + vec2(12.0, 12.0), vec2(190.0, 30.0));
            painter.rect_filled(rect, 4, PANEL);
            widgets::glyph(&painter, rect.min + vec2(15.0, 15.0), Icon::Note, ACCENT, 16.0);
            clipped_text(&painter, rect.shrink2(vec2(32.0, 0.0)), &drag.title, TEXT, 12.0, false);
        }
    }
    fn transport(&mut self, ui: &mut Ui) {
        let playback_state = self.library.playback_state;
        let now = self.library.playing.clone();
        let geometry = crate::geometry::Transport::new(ui.available_rect_before_wrap(), now.id > 0);
        let texture = self.library.artwork.texture.as_ref().map(|image| image.id());
        if texture != self.artwork_texture {
            self.artwork_texture = texture;
            self.artwork_appeared = Instant::now();
        }
        if now.id > 0 {
            ui.painter().rect_filled(geometry.artwork, 6, TILE);
            widgets::glyph(
                ui.painter(),
                geometry.artwork.center(),
                Icon::Note,
                MUTED.gamma_multiply(0.5),
                24.0,
            );
            if let Some(artwork) = &self.library.artwork.texture {
                let fade = if self.reduced_motion {
                    1.0
                } else {
                    (self.artwork_appeared.elapsed().as_secs_f32() / 0.18).min(1.0)
                };
                ui.put(
                    geometry.artwork,
                    egui::Image::new(artwork)
                        .fit_to_exact_size(vec2(54.0, 54.0))
                        .corner_radius(6)
                        .tint(Color32::WHITE.gamma_multiply(fade)),
                );
                if fade < 1.0 {
                    ui.ctx().request_repaint();
                }
            }
        }
        let state = if playback_state.stream == ::musikcore::StreamState::OpenFailed {
            "Playback failed"
        } else if playback_state.stream == ::musikcore::StreamState::Buffering {
            "Buffering…"
        } else if playback_state.transport_state == ::musikcore::PlaybackTransportState::Playing {
            "Playing"
        } else if playback_state.transport_state == ::musikcore::PlaybackTransportState::Paused {
            "Paused"
        } else {
            "Ready to play"
        };
        let mut job = egui::text::LayoutJob::default();
        let mut append = |text: &str, color: Color32, bold: bool, italics: bool| {
            job.append(
                text,
                0.0,
                egui::TextFormat {
                    font_id: if bold {
                        widgets::bold(13.0)
                    } else {
                        FontId::proportional(13.0)
                    },
                    color,
                    italics,
                    ..Default::default()
                },
            );
        };
        append(state, MUTED, false, false);
        if !now.title.is_empty() {
            append(&format!(" {}", now.title), ACCENT, true, false);
        }
        if !now.artist.is_empty() {
            append(" by ", MUTED, false, false);
            append(&now.artist, TEXT, true, false);
        }
        if !now.album.is_empty() {
            append(" from ", MUTED, false, false);
            append(&now.album, TEXT, false, true);
        }
        /* explicit wrapping and clipping prevent unbroken metadata from widening
        its UI child and stealing the transport's independent control budgets. */
        job.wrap.max_width = geometry.metadata.width();
        job.wrap.max_rows = 2;
        job.wrap.break_anywhere = false;
        let galley = ui.painter().layout_job(job);
        ui.painter().with_clip_rect(geometry.metadata.intersect(ui.clip_rect())).galley(
            pos2(geometry.metadata.left(), geometry.metadata.center().y - galley.size().y / 2.0),
            galley,
            TEXT,
        );
        ui.interact(geometry.status, Id::unique("now-playing-details"), Sense::hover())
            .on_hover_text(format!("{state}\n{}\n{}\n{}", now.title, now.artist, now.album));

        ui.scope_builder(
            UiBuilder::new()
                .max_rect(geometry.buttons)
                .layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.set_clip_rect(geometry.center.intersect(ui.clip_rect()));
                ui.spacing_mut().item_spacing.x = 8.0;
                for (command, icon, label, active, primary, width) in [
                    (
                        ::musikcore::PlaybackCommand::ToggleShuffle,
                        Icon::Shuffle,
                        if playback_state.shuffled {
                            "Shuffle on"
                        } else {
                            "Shuffle off"
                        },
                        playback_state.shuffled,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::Previous,
                        Icon::Previous,
                        "Previous track",
                        false,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::TogglePause,
                        if playback_state.transport_state
                            == ::musikcore::PlaybackTransportState::Playing
                        {
                            Icon::Pause
                        } else {
                            Icon::Play
                        },
                        if playback_state.transport_state
                            == ::musikcore::PlaybackTransportState::Playing
                        {
                            "Pause"
                        } else {
                            "Play"
                        },
                        false,
                        true,
                        54.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::Next,
                        Icon::Next,
                        "Next track",
                        false,
                        false,
                        38.0,
                    ),
                    (
                        ::musikcore::PlaybackCommand::ToggleRepeat,
                        if playback_state.repeat == ::musikcore::RepeatMode::Track {
                            Icon::RepeatOne
                        } else {
                            Icon::Repeat
                        },
                        match playback_state.repeat {
                            ::musikcore::RepeatMode::Track => "Repeat track",
                            ::musikcore::RepeatMode::List => "Repeat queue",
                            _ => "Repeat off",
                        },
                        playback_state.repeat != ::musikcore::RepeatMode::Off,
                        false,
                        38.0,
                    ),
                ] {
                    if icon_button(ui, icon, label, active, primary, width).clicked() {
                        if command == ::musikcore::PlaybackCommand::TogglePause
                            && playback_state.transport_state
                                == ::musikcore::PlaybackTransportState::Stopped
                            && self.library.count() > 0
                        {
                            self.pending_play = Some((
                                self.library.browse.revision,
                                self.selected.focus.unwrap_or(0),
                            ));
                        } else {
                            let result = self
                                .playback
                                .borrow_mut()
                                .control(command)
                                .map_err(|e| e.to_string());
                            self.library.action(result);
                        }
                    }
                }
            },
        );
        ui.scope_builder(
            UiBuilder::new().max_rect(geometry.seek).layout(Layout::left_to_right(Align::Center)),
            |ui| {
                ui.set_clip_rect(geometry.seek.intersect(ui.clip_rect()));
                let label_width = if playback_state.duration.unwrap_or(0.0) >= 3600.0 {
                    56.0
                } else {
                    44.0
                };
                let elapsed = Rect::from_min_size(geometry.seek.min, vec2(label_width, 24.0));
                let total = Rect::from_min_size(
                    pos2(geometry.seek.right() - label_width, geometry.seek.top()),
                    vec2(label_width, 24.0),
                );
                clipped_text(
                    ui.painter(),
                    elapsed,
                    &model::time(playback_state.position),
                    MUTED,
                    12.0,
                    true,
                );
                clipped_text(
                    ui.painter(),
                    total,
                    &model::time(playback_state.duration.unwrap_or(0.0)),
                    MUTED,
                    12.0,
                    false,
                );
                let rail = Rect::from_min_max(
                    pos2(elapsed.right() + 4.0, elapsed.top()),
                    pos2(total.left() - 4.0, total.bottom()),
                );
                ui.scope_builder(UiBuilder::new().max_rect(rail), |ui| {
                    let mut position = playback_state.position;
                    if widgets::slider(
                        ui,
                        rail.width(),
                        &mut position,
                        playback_state.duration.unwrap_or(0.0).max(1.0),
                        playback_state.duration.unwrap_or(0.0) > 0.0,
                        "Playback position",
                    )
                    .changed()
                    {
                        let result = Duration::try_from_secs_f64(position)
                            .map_err(|e| e.to_string())
                            .and_then(|position| {
                                self.playback
                                    .borrow_mut()
                                    .control(::musikcore::PlaybackCommand::SeekTo(position))
                                    .map_err(|e| e.to_string())
                            });
                        self.library.action(result);
                    }
                });
            },
        );
        let volume = geometry.volume;
        let rail_width = (volume.width() - 54.0).min(100.0);
        let rail = Rect::from_center_size(
            pos2(volume.right() - rail_width / 2.0, volume.center().y),
            vec2(rail_width, 24.0),
        );
        let mute =
            Rect::from_center_size(pos2(rail.left() - 28.0, volume.center().y), vec2(38.0, 28.0));
        ui.scope_builder(UiBuilder::new().max_rect(mute), |ui| {
            if icon_button(
                ui,
                if playback_state.muted {
                    Icon::Muted
                } else {
                    Icon::Volume
                },
                if playback_state.muted {
                    "Unmute"
                } else {
                    "Mute"
                },
                playback_state.muted,
                false,
                38.0,
            )
            .clicked()
            {
                let result = self
                    .playback
                    .borrow_mut()
                    .control(::musikcore::PlaybackCommand::ToggleMute)
                    .map_err(|e| e.to_string());
                self.library.action(result);
            }
        });
        ui.scope_builder(UiBuilder::new().max_rect(rail), |ui| {
            let mut value = playback_state.volume;
            if widgets::slider(ui, rail.width(), &mut value, 1.0, true, "Volume").changed() {
                let result =
                    ::musikcore::Volume::new(value).map_err(|e| e.to_string()).and_then(|volume| {
                        self.playback
                            .borrow_mut()
                            .control(::musikcore::PlaybackCommand::SetVolume(volume))
                            .map_err(|e| e.to_string())
                    });
                self.library.action(result);
            }
        });
    }
}
impl eframe::App for Browser {
    #[cfg(target_os = "macos")]
    fn on_exit(&mut self, _gl: Option<&eframe::glow::Context>) {
        /* send the hide to WindowServer before audio teardown blocks the main thread. */
        objc2_quartz_core::CATransaction::flush();
    }

    fn logic(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        if crate::hide_if_closing(ctx) {
            return;
        }
        /* minimized windows do not draw. dispatch native commands here so
        media keys and completions are handled on the owner thread. */
        let result = self.library.dispatch(ctx);
        self.library.action(result);
        self.dialogs.poll(&mut self.library, ctx);
    }

    fn ui(&mut self, ui: &mut Ui, _frame: &mut eframe::Frame) {
        self.render(ui);
    }
}
impl Browser {
    pub(crate) fn render(&mut self, ui: &mut Ui) {
        ui.set_style(ui.ctx().style_of(egui::Theme::Dark));
        if self.selection_revision != self.library.browse.revision {
            self.selected.clear();
            self.revealed_track_row = None;
            self.selection_revision = self.library.browse.revision;
        }
        if self.playlist_draft.as_ref().is_some_and(|draft| {
            draft.revision != self.library.source_revision()
                || draft.source != self.library.browse.source
        }) {
            self.playlist_draft = None;
        }
        self.choosing_remote &= matches!(self.dialogs.open, Some(Editor::Remote { .. }));
        if self.library.browse.source_changed {
            self.library.browse.source_changed = false;
            self.selected.clear();
            self.scroll_to = Some(0);
        }
        let now = Instant::now();
        /* playback events do not tick continuously. bounded repaint timers sample
        position only while playing and native window visibility while open. */
        if now.duration_since(self.player_at) >= Duration::from_millis(250) {
            self.library.update_player();
            self.player_at = now;
        }
        self.reveal_playback(ui);
        self.category_keyboard(ui);
        if self.library.playback_state.transport_state
            == ::musikcore::PlaybackTransportState::Playing
        {
            ui.ctx().request_repaint_after(Duration::from_millis(250));
        }
        if now.duration_since(self.visualizer_at) >= Duration::from_millis(400) {
            self.visualizer_active =
                self.library.core().visualizers().is_visible().unwrap_or(false);
            self.visualizer_at = now;
            if let Ok(eq) = self.library.core().equalizer().state() {
                self.eq_enabled = eq.enabled;
            }
        }
        if self.visualizer_active {
            ui.ctx().request_repaint_after(Duration::from_millis(400));
        }
        if let Some((revision, row)) = self.pending_play.take()
            && revision == self.library.browse.revision
            && row < self.library.count()
        {
            let result = self.library.play(row, self.library.ids()[row]);
            self.library.action(result);
        }
        #[cfg(feature = "ui-tests")]
        self.apply_capture_fixture();
        let available = ui.available_rect_before_wrap();
        egui::Panel::bottom("transport")
            .exact_size(crate::geometry::TRANSPORT_HEIGHT)
            .frame(Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(14, 6)))
            .show(ui, |ui| self.transport(ui));
        egui::Panel::top("library-tabs")
            .exact_size(38.0)
            .frame(Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(6, 6)))
            .show(ui, |ui| self.top_bar(ui));
        let narrow = available.width() < 820.0;
        if !self.sidebar_chosen {
            self.sidebar_width = if narrow {
                154.0
            } else {
                214.0
            };
        }
        let panel = egui::Panel::left("navigation")
            .default_size(self.sidebar_width)
            .size_range(144.0..=420.0_f32.min(available.width() - 360.0))
            .resizable(true)
            .frame(Frame::new().fill(PANEL).inner_margin(egui::Margin::symmetric(11, 14)))
            .show(ui, |ui| self.sidebar(ui));
        let new_width = panel.response.rect.width();
        if (new_width - self.sidebar_width).abs() > 2.0 {
            self.sidebar_chosen = true;
            self.sidebar_width = new_width;
        }
        egui::CentralPanel::default()
            .frame(Frame::new().fill(BASE).inner_margin(egui::Margin {
                left: if narrow {
                    16
                } else {
                    24
                },
                right: if narrow {
                    8
                } else {
                    16
                },
                top: 12,
                bottom: 8,
            }))
            .show(ui, |ui| {
                ui.spacing_mut().item_spacing.y = 0.0;
                let loading = self.library.remote_loading();
                let library = loading || self.library.browse.page == Page::Library;
                self.browse_status(ui);
                if self.library.notice.is_some() {
                    ui.add_space(7.0);
                }
                if library {
                    self.categories(ui, loading);
                    if !self.library.categories_loading() {
                        self.restore_categories = false;
                    }
                }
                self.meter(ui);
                ui.add_space(5.0);
                self.tracks(ui, loading);
            });
        self.dialogs.show(ui.ctx(), &mut self.library);
        #[cfg(feature = "ui-tests")]
        self.capture.tick(ui.ctx());
    }
}
fn placeholder(ui: &Ui, cell: Rect, width: f32) {
    ui.painter().rect_filled(
        Rect::from_min_size(
            pos2(cell.left(), cell.center().y - 2.5),
            vec2(width.min(cell.width()), 5.0),
        ),
        2,
        Color32::from_rgba_unmultiplied(189, 174, 147, 69),
    );
}

fn track_placeholder(ui: &Ui, index: usize, column: Column, cell: Rect) {
    let width = match column {
        Column::Title => 48.0 + (index % 7) as f32 * 9.0,
        Column::Artist => 26.0 + ((index + 2) % 5) as f32 * 8.0,
        Column::Album => 30.0 + ((index + 4) % 5) as f32 * 9.0,
        Column::Number | Column::Time => return,
    };
    placeholder(ui, cell, width);
}

fn reduce_motion() -> bool {
    if std::env::var_os("MUSIKCUBE_REDUCED_MOTION").is_some() {
        return true;
    }
    #[cfg(target_os = "macos")]
    {
        /* one startup setting read, never a subprocess in the paint path. */
        std::process::Command::new("/usr/bin/defaults")
            .args(["read", "com.apple.universalaccess", "reduceMotion"])
            .output()
            .is_ok_and(|out| {
                out.status.success() && String::from_utf8_lossy(&out.stdout).trim() == "1"
            })
    }
    #[cfg(not(target_os = "macos"))]
    {
        false
    }
}

#[cfg(feature = "ui-tests")]
#[path = "../tests/ui/capture-browser.rs"]
mod capture_views;

#[cfg(feature = "checks")]
#[path = "../tests/ui/desktop.rs"]
pub(crate) mod desktop_checks;
