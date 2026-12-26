use crate::library::{Pending, Position, RowKind, TrackWindow, cell};
use crate::mouse::{Action as MouseAction, Target};
use crossterm::event::{KeyCode as K, KeyEvent, KeyModifiers as M};
use musikcore::{
    Category, CategoryNameQuery, CategoryPage, Context, ContextEvent, ContextEvents, Indexer,
    IndexerEvent, InsertPosition, Library, LibraryFilter, PlayQueue, Playback,
    PlaybackCommand as C, PlaybackEvent, PlaybackState, PlaybackTransportState, Playlist,
    PlaylistId, Result, Scan, Search, SearchMode, Sort, TrackField, TrackList,
    track_fields as fields,
};
use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum View {
    Library,
    Queue,
    Browse,
    Directory,
    Playlists,
    Settings,
}
impl View {
    pub const ALL: [Self; 5] =
        [Self::Library, Self::Queue, Self::Browse, Self::Playlists, Self::Settings];
}

#[derive(Clone, Copy)]
pub enum Prompt {
    Folder,
    NewPlaylist,
    SaveQueue,
    RenamePlaylist,
    AppendPlaylist {
        whole_container: bool,
    },
    DeletePlaylist,
    Rating,
}

pub enum Overlay {
    Remote(crate::remote::Form),
    Help,
    Menu {
        menu: Menu,
        cursor: usize,
    },
    Text {
        title: String,
        body: String,
        scroll: u16,
    },
    Input {
        prompt: Prompt,
        label: &'static str,
        value: String,
    },
}

#[derive(Clone, Copy)]
pub enum Menu {
    Track,
    Album,
    ContainerActions,
    Sort,
    Category,
    Rating,
    LibraryType,
}

impl Menu {
    pub fn title(self) -> &'static str {
        match self {
            Self::Track => "track actions",
            Self::Album => "album actions",
            Self::ContainerActions => "category actions",
            Self::Sort => "select sort order",
            Self::Category => "select category",
            Self::Rating => "rate track",
            Self::LibraryType => "select library type",
        }
    }

    pub fn labels(self) -> &'static [&'static str] {
        match self {
            Self::Track => &[
                "jump to album in library",
                "jump to artist in library",
                "jump to genre in library",
                "add to playlist",
                "add to beginning of play queue",
                "add to end of play queue",
                "add as next in play queue",
                "play now",
            ],
            Self::Album | Self::ContainerActions => &[
                "add to playlist",
                "add to beginning of play queue",
                "add to end of play queue",
                "add as next in play queue",
                "play now",
            ],
            Self::Sort => &[
                "album",
                "track title",
                "artist",
                "genre",
                "date added",
                "date updated",
                "last played",
                "rating",
                "play count",
            ],
            Self::Category => {
                &["artists", "albums", "genres", "album artists", "playlists", "directory"]
            }
            Self::LibraryType if cfg!(unix) => &["local", "local via daemon", "remote"],
            Self::LibraryType => &["local", "remote"],
            Self::Rating => {
                &["0   no rating", "1   ★", "2   ★★", "3   ★★★", "4   ★★★★", "5   ★★★★★"]
            }
        }
    }
}

struct PlaylistAppend {
    name: String,
    tracks: TrackList,
    playlists: Pending<Vec<Playlist>>,
}

#[derive(Default)]
struct ViewState {
    list_focus: bool,
    search_focus: bool,
    category_filter_focus: bool,
    show_category_filter: bool,
    side_cursor: usize,
    tracks: Option<TrackWindow>,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum TransportFocus {
    Volume,
    Seek,
}

pub struct PlayingTrack {
    pub id: i64,
    pub category_keys: [Option<i64>; 4],
    pub title: String,
    pub artist: String,
    pub album: String,
    pub duration: Option<f64>,
}

pub struct App {
    views: [ViewState; 6],
    pub playback: Playback,
    events: ContextEvents,
    pub indexer: Indexer,
    library: Option<Library>,
    pub playback_state: Option<PlaybackState>,
    pub queue: PlayQueue,
    queue_rows: Option<TrackWindow>,
    pub tracks: Option<TrackWindow>,
    pub view: View,
    pub list_focus: bool,
    pub transport_focus: Option<TransportFocus>,
    pub height: usize,
    pub search: String,
    pub search_focus: bool,
    pub category_filter_focus: bool,
    pub show_category_filter: bool,
    search_due: Option<Instant>,
    pub match_mode: SearchMode,
    pub sort: Sort,
    pub category_field: usize,
    pub category_filter: String,
    pub categories: Vec<Category>,
    pub category_top: usize,
    pub category: Option<Category>,
    pub playlists: Vec<Playlist>,
    pub playlist: Option<PlaylistId>,
    pub playlist_name: String,
    pub side_cursor: usize,
    pub settings: crate::settings::Settings,
    pub overlay: Option<Overlay>,
    pub message: String,
    pub now_playing: Option<PlayingTrack>,
    pub spectrum: bool,
    pub spectrum_values: Vec<u64>,
    pub library_status: String,
    pub directory: Option<std::path::PathBuf>,
    pub directories: Vec<std::path::PathBuf>,
    track_request: Option<Pending<TrackList>>,
    play_on_load: bool,
    category_request: Option<Pending<CategoryPage>>,
    category_pages: Vec<Category>,
    playlist_request: Option<Pending<Vec<Playlist>>>,
    lyrics_request: Option<Pending<String>>,
    detail_request: Option<Pending<musikcore::TrackPage>>,
    append_request: Option<PlaylistAppend>,
    mutations: Vec<Option<Pending<()>>>,
    diagnostics_path: std::path::PathBuf,
    pub context: Context,
}

pub const CATEGORY_FIELDS: [(&str, TrackField<'static>, TrackField<'static>); 4] = [
    ("Artists", fields::ARTIST, fields::VISUAL_ARTIST_ID),
    ("Albums", fields::ALBUM, fields::ALBUM_ID),
    ("Genres", fields::GENRE, fields::VISUAL_GENRE_ID),
    ("Album artists", fields::ALBUM_ARTIST, fields::ALBUM_ARTIST_ID),
];
const CATEGORY_PAGE: usize = 64;
const SORTS: [Sort; 9] = [
    Sort::Album,
    Sort::Title,
    Sort::Artist,
    Sort::Genre,
    Sort::DateAddedDescending,
    Sort::DateUpdatedDescending,
    Sort::LastPlayedDescending,
    Sort::RatingDescending,
    Sort::PlayCountDescending,
];

impl App {
    pub fn new(context: Context, diagnostics_path: std::path::PathBuf) -> Result<Self> {
        let playback = context.playback()?;
        let playback_state = playback.state().ok();
        let queue = playback.queue()?;
        let queue_rows = Self::queue_window(&queue)?;
        let mut app = Self {
            events: context.events()?,
            indexer: context.indexer()?,
            library: available(context.library())?,
            playback,
            playback_state,
            queue,
            queue_rows,
            tracks: None,
            view: View::Browse,
            views: std::array::from_fn(|_| ViewState::default()),
            list_focus: false,
            transport_focus: None,
            height: 1,
            search: String::new(),
            search_focus: false,
            category_filter_focus: false,
            show_category_filter: false,
            search_due: None,
            match_mode: SearchMode::Substring,
            sort: Sort::Album,
            category_field: 0,
            category_filter: String::new(),
            categories: Vec::new(),
            category_top: 0,
            category: None,
            playlists: Vec::new(),
            playlist: None,
            playlist_name: String::new(),
            side_cursor: 0,
            settings: crate::settings::Settings::load(&context)?,
            overlay: None,
            message: String::new(),
            now_playing: Default::default(),
            spectrum: false,
            spectrum_values: Vec::new(),
            library_status: String::new(),
            directory: None,
            directories: Vec::new(),
            track_request: None,
            play_on_load: false,
            category_request: None,
            category_pages: Vec::new(),
            playlist_request: None,
            lyrics_request: None,
            detail_request: None,
            append_request: None,
            mutations: Vec::new(),
            diagnostics_path,
            context,
        };
        app.views[View::Library as usize].search_focus = true;
        app.refresh()?;
        app.refresh_now_playing();
        Ok(app)
    }

    pub fn wait_timeout(&self) -> Option<Duration> {
        let state = self.playback_state.map(|playback_state| playback_state.transport_state);
        let render = if self.spectrum || state == Some(PlaybackTransportState::Playing) {
            Some(Duration::from_millis(100))
        } else if state == Some(PlaybackTransportState::Paused) && self.view != View::Settings {
            Some(Duration::from_secs(1))
        } else {
            None
        };
        let search = self.search_due.map(|due| due.saturating_duration_since(Instant::now()));
        render.into_iter().chain(search).min()
    }

    pub fn library_available(&self) -> bool {
        self.library.is_some()
    }

    pub fn rows(&self) -> Option<&TrackWindow> {
        if self.view == View::Queue {
            self.queue_rows.as_ref()
        } else {
            self.tracks.as_ref()
        }
    }

    fn rows_mut(&mut self) -> Option<&mut TrackWindow> {
        if self.view == View::Queue {
            self.queue_rows.as_mut()
        } else {
            self.tracks.as_mut()
        }
    }

    fn refresh_now_playing(&mut self) {
        let in_library =
            self.playback.current_track().and_then(|track| track.library()).is_ok_and(|origin| {
                self.library.as_ref().is_some_and(|selected| selected.same_library(&origin))
            });
        self.now_playing = self.playback.current_metadata().ok().and_then(|page| {
            let row = page.row(0)?;
            Some(PlayingTrack {
                id: if in_library {
                    row.id()
                } else {
                    0
                },
                category_keys: CATEGORY_FIELDS.map(|(_, _, field)| {
                    if in_library {
                        cell(row, field).parse().ok()
                    } else {
                        None
                    }
                }),
                title: cell(row, fields::TITLE).to_owned(),
                artist: cell(row, fields::ARTIST).to_owned(),
                album: cell(row, fields::ALBUM).to_owned(),
                duration: cell(row, fields::DURATION).parse().ok(),
            })
        });
    }

    fn refresh(&mut self) -> Result<()> {
        self.library_status = self
            .context
            .library_status()
            .map(|status| {
                if status.kind != musikcore::SelectedLibrary::Remote {
                    String::new()
                } else {
                    match status.connection {
                        musikcore::LibraryConnection::Connected => {
                            if crate::daemon::active(&self.context).unwrap_or(false) {
                                "connected to local daemon".into()
                            } else {
                                format!("connected to {}", status.endpoint)
                            }
                        }
                        musikcore::LibraryConnection::Connecting => {
                            format!("connecting to {}", status.endpoint)
                        }
                        musikcore::LibraryConnection::AuthenticationFailed => {
                            format!("authentication failed: {}", status.endpoint)
                        }
                        _ => format!("not connected: {}", status.endpoint),
                    }
                }
            })
            .unwrap_or_default();
        match self.view {
            View::Browse => self.query_categories()?,
            View::Playlists => return self.query_playlists(),
            View::Settings => {
                self.settings.refresh(&self.context, &self.indexer)?;
                return Ok(());
            }
            View::Queue => return self.refresh_queue(),
            View::Library | View::Directory => {}
        }
        if self.view == View::Browse && self.category.is_none() {
            Ok(())
        } else {
            self.query_tracks()
        }
    }

    fn queue_window(queue: &PlayQueue) -> Result<Option<TrackWindow>> {
        // a queue can exist before the selected library can supply its tracks.
        Ok(available(queue.tracks())?.map(|tracks| TrackWindow::new(tracks, false)))
    }

    fn refresh_queue(&mut self) -> Result<()> {
        let queue = self.playback.queue()?;
        if !queue.same_rows(&self.queue) || self.queue_rows.is_none() {
            if self.view == View::Queue
                && !queue.same_rows(&self.queue)
                && matches!(
                    self.overlay,
                    Some(Overlay::Input {
                        prompt: Prompt::SaveQueue | Prompt::AppendPlaylist { .. },
                        ..
                    })
                )
            {
                self.overlay = None;
                self.message = "The queue changed. Select tracks again.".into();
            }
            let mut rows = Self::queue_window(&queue)?;
            if let (Some(next), Some(previous)) = (&mut rows, &self.queue_rows) {
                next.keep_position(previous, self.height);
            }
            self.queue_rows = rows;
        }
        self.queue = queue;
        Ok(())
    }
    fn query_tracks(&mut self) -> Result<()> {
        let context = &self.context;
        let Some(library) = self.library.as_ref() else {
            return Ok(());
        };
        self.track_request = None;
        let pending = match self.view {
            View::Playlists => {
                let Some(id) = &self.playlist else {
                    return Ok(());
                };
                Pending::start(|done| library.playlist(context, id, done))?
            }
            View::Browse => {
                let Some(category) = &self.category else {
                    return Ok(());
                };
                Pending::start(|done| {
                    library.category(
                        context,
                        CATEGORY_FIELDS[self.category_field].1,
                        category.key,
                        self.sort,
                        done,
                    )
                })?
            }
            View::Directory => {
                let Some(directory) = &self.directory else {
                    return Ok(());
                };
                Pending::start(|done| {
                    library.directory(context, &directory.to_string_lossy(), done)
                })?
            }
            View::Library => {
                let search = Search {
                    filter: LibraryFilter {
                        track_filter: &self.search,
                        track_match_mode: self.match_mode,
                        selections: &[],
                    },
                    sort: self.sort,
                };
                Pending::start(|done| library.search(context, search, done))?
            }
            _ => return Ok(()),
        };
        self.track_request = Some(pending);
        Ok(())
    }

    fn query_categories(&mut self) -> Result<()> {
        self.category_request = None;
        self.category_pages.clear();
        self.query_category_page()
    }

    fn query_category_page(&mut self) -> Result<()> {
        let Some(library) = self.library.as_ref() else {
            return Ok(());
        };
        let mut query = CategoryNameQuery::new(CATEGORY_FIELDS[self.category_field].1);
        query.offset = self.category_pages.len();
        query.limit = CATEGORY_PAGE;
        query.name_filter = &self.category_filter;
        query.name_match_mode = self.match_mode;
        self.category_request = Some(Pending::start(|done| {
            library.filter_categories_by_name(&self.context, &query, done)
        })?);
        Ok(())
    }

    fn query_playlists(&mut self) -> Result<()> {
        let Some(library) = self.library.as_ref() else {
            return Ok(());
        };
        self.playlist_request =
            Some(Pending::start(|done| library.playlists(&self.context, done))?);
        Ok(())
    }

    pub fn update(&mut self) -> Result<()> {
        self.context.dispatch()?;
        if self.search_due.is_some_and(|due| due <= Instant::now()) {
            self.search_due = None;
            let result = if self.view == View::Browse {
                self.query_categories()
            } else {
                self.query_tracks()
            };
            self.report(result);
        }
        let mut playlist_list_changed = false;
        for event in self.events.take_events() {
            let result = match event {
                ContextEvent::LibraryChanged {
                    selection_changed,
                } => {
                    // a remote session can switch databases without changing library type.
                    // reload the screen on any remote notification for now.
                    if selection_changed
                        || self
                            .context
                            .library_status()
                            .is_ok_and(|status| status.kind == musikcore::SelectedLibrary::Remote)
                    {
                        self.tracks = None;
                        if let Some(rows) = &mut self.queue_rows {
                            rows.invalidate_metadata();
                        }
                        for view in &mut self.views {
                            view.tracks = None;
                            view.side_cursor = 0;
                        }
                        self.category = None;
                        self.play_on_load = false;
                        self.playlist = None;
                        self.categories.clear();
                        self.category_top = 0;
                        self.playlists.clear();
                        self.side_cursor = 0;
                        self.directory = None;
                        self.directories.clear();
                        self.track_request = None;
                        self.category_request = None;
                        self.playlist_request = None;
                        self.append_request = None;
                        match available(self.context.library()) {
                            Ok(library) => {
                                self.library = library;
                                self.refresh_now_playing();
                            }
                            Err(error) => {
                                self.message = error.to_string();
                                continue;
                            }
                        }
                    }
                    self.refresh()
                }
                ContextEvent::PlaylistChanged {
                    ..
                } if self.view == View::Playlists => {
                    // A rule edit may also rename or move the playlist. Reopening the
                    // selected ID after refreshing the names picks up both changes.
                    playlist_list_changed = true;
                    Ok(())
                }
                ContextEvent::EqualizerChanged if self.view == View::Settings => {
                    self.settings.refresh(&self.context, &self.indexer)
                }
                _ => Ok(()),
            };
            self.report(result);
        }
        let playback_events = self.playback.take_events();
        if self.playback.take_queue_changed() || playback_events.contains(&PlaybackEvent::Track) {
            let result = self.refresh_queue();
            self.report(result);
        }
        self.playback_state = self.playback.state().ok();
        if playback_events.iter().any(|e| matches!(e, PlaybackEvent::Track | PlaybackEvent::Target))
            || (self.now_playing.is_none()
                && self.playback_state.is_some_and(|s| {
                    s.transport_state != PlaybackTransportState::Stopped
                        || matches!(
                            s.stream,
                            musikcore::StreamState::Buffering | musikcore::StreamState::Buffered
                        )
                }))
        {
            self.refresh_now_playing();
        }
        let indexer_events = self.indexer.take_events();
        if let Some(event) = indexer_events.last()
            && let Some(Overlay::Text {
                title,
                body,
                ..
            }) = &mut self.overlay
            && title == "metadata indexer"
        {
            *body = match event {
                IndexerEvent::Started(count) | IndexerEvent::Progress(count) => {
                    format!("scanned {count} tracks")
                }
                IndexerEvent::Finished(count) => format!("finished scanning {count} tracks"),
                IndexerEvent::Cancelled(count) => {
                    format!("cancelled after scanning {count} tracks")
                }
                _ => format!("{event:?}"),
            };
        }
        if indexer_events
            .iter()
            .any(|event| matches!(event, IndexerEvent::Finished(_) | IndexerEvent::Cancelled(_)))
            || (self.view == View::Settings && !indexer_events.is_empty())
        {
            let result = self.refresh();
            self.report(result);
        }
        if let Some(result) = Pending::take(&mut self.track_request) {
            match result {
                Ok(list) => {
                    let mut next = TrackWindow::new(
                        list,
                        self.sort == Sort::Album || self.view == View::Directory,
                    );
                    if let Some(previous) = &self.tracks {
                        next.keep_position(previous, self.height);
                        next.retain_library_rows(previous, self.height);
                    }
                    self.tracks = Some(next);
                    if std::mem::take(&mut self.play_on_load) {
                        let result = self.play_container();
                        self.report(result);
                    }
                }
                Err(error) => {
                    self.play_on_load = false;
                    self.message = error.to_string();
                }
            }
        }
        if let Some(result) = Pending::take(&mut self.category_request) {
            match result {
                Ok(page) => {
                    let complete = page.entries.is_empty()
                        || self.category_pages.len() + page.entries.len() >= page.total;
                    self.category_pages.extend(page.entries);
                    let result = if complete {
                        self.categories = std::mem::take(&mut self.category_pages);
                        self.side_cursor = self
                            .category
                            .as_ref()
                            .and_then(|selected| {
                                self.categories.iter().position(|entry| entry.key == selected.key)
                            })
                            .unwrap_or(0);
                        self.select_category()
                    } else {
                        self.query_category_page()
                    };
                    self.report(result);
                }
                Err(error) => self.message = error.to_string(),
            }
        }
        if let Some(result) = Pending::take(&mut self.playlist_request) {
            match result {
                Ok(playlists) => {
                    self.playlists = playlists;
                    self.side_cursor = self
                        .playlist
                        .as_ref()
                        .and_then(|id| {
                            self.playlists.iter().position(|entry| entry.id.as_raw() == id.as_raw())
                        })
                        .unwrap_or(0);
                    let result = self.select_playlist();
                    self.report(result);
                }
                Err(error) => self.message = error.to_string(),
            }
        }
        if self.append_request.as_ref().is_some_and(|append| append.playlists.finished()) {
            let PlaylistAppend {
                name,
                tracks,
                playlists,
            } = self.append_request.take().expect("append request was present");
            if let Some(result) = Pending::take(&mut Some(playlists)) {
                let result = result.and_then(|playlists| {
                    let Some(library) = self.library.as_ref() else {
                        return Ok(());
                    };
                    if let Some(playlist) = playlists.iter().find(|entry| entry.name == name) {
                        self.mutations.push(Some(Pending::start(|done| {
                            library.append_tracks_to_playlist(
                                &self.context,
                                &playlist.id,
                                &tracks,
                                done,
                            )
                        })?));
                    } else {
                        self.message = format!("Playlist not found: {name}");
                    }
                    Ok(())
                });
                self.report(result);
            }
        }
        let mut changed = false;
        self.mutations.retain_mut(|pending| {
            if let Some(result) = Pending::take(pending) {
                match result {
                    Ok(()) => {
                        changed = true;
                    }
                    Err(error) => self.message = error.to_string(),
                }
                false
            } else {
                true
            }
        });
        if playlist_list_changed {
            let result = self.query_playlists();
            self.report(result);
        } else if changed {
            let result = self.refresh();
            self.report(result);
        }
        if let Some(result) = Pending::take(&mut self.lyrics_request)
            && let Some(Overlay::Text {
                title,
                body,
                ..
            }) = &mut self.overlay
            && title == "Lyrics"
        {
            *body = result.unwrap_or_else(|error| error.to_string());
        }
        if let Some(result) = Pending::take(&mut self.detail_request) {
            if matches!(&self.overlay, Some(Overlay::Text { title, .. }) if title == "Lyrics") {
                let embedded = result
                    .as_ref()
                    .ok()
                    .and_then(|page| page.row(0))
                    .map(|row| cell(row, fields::LYRICS))
                    .filter(|lyrics| !lyrics.is_empty());
                if let Some(lyrics) = embedded {
                    if let Some(Overlay::Text {
                        body,
                        ..
                    }) = &mut self.overlay
                    {
                        *body = lyrics.to_owned();
                    }
                } else {
                    let result = self.online_lyrics();
                    if let Err(error) = result
                        && let Some(Overlay::Text {
                            body,
                            ..
                        }) = &mut self.overlay
                    {
                        *body = error.to_string();
                    }
                }
            } else if let Some(Overlay::Text {
                body,
                ..
            }) = &mut self.overlay
            {
                *body = result
                    .map(|page| {
                        page.row(0)
                            .map(|row| {
                                TRACK_DETAILS
                                    .iter()
                                    .map(|(label, key)| format!("{label}: {}", cell(row, *key)))
                                    .collect::<Vec<_>>()
                                    .join("\n")
                            })
                            .unwrap_or_default()
                    })
                    .unwrap_or_else(|error| error.to_string());
            }
        }
        if self.view == View::Browse {
            let height = self
                .height
                .saturating_sub(if self.show_category_filter {
                    3
                } else {
                    0
                })
                .max(1);
            self.category_top = self.category_top.min(self.side_cursor);
            if self.side_cursor >= self.category_top.saturating_add(height) {
                self.category_top = self.side_cursor + 1 - height;
            }
        }
        let page = match self.view {
            View::Queue => self
                .queue_rows
                .as_mut()
                .map_or(Ok(()), |rows| rows.update(&self.context, self.height)),
            View::Settings => Ok(()),
            _ => {
                self.tracks.as_mut().map_or(Ok(()), |rows| rows.update(&self.context, self.height))
            }
        };
        self.report(page);
        if self.spectrum
            && let Ok(spectrum) = self.context.visualizers().spectrum()
        {
            self.spectrum_values = spectrum.bins[1..]
                .chunks(spectrum.bins.len() / 48)
                .map(|band| {
                    let peak = band.iter().copied().fold(0.0_f32, f32::max);
                    ((1.0 + peak).log10() * 80.0) as u64
                })
                .collect();
        }
        Ok(())
    }

    pub fn restore_playback_destination(&mut self) {
        let result = crate::daemon::active(&self.context).and_then(|active| {
            if active {
                crate::daemon::enter(&self.context, &mut self.playback)
            } else {
                crate::remote::Form::restore_playback(&self.context)
            }
        });
        self.report(result);
    }

    fn report(&mut self, result: Result<()>) {
        if let Err(error) = result {
            eprintln!("{error}");
            self.message = error.to_string();
        }
    }

    pub fn switch(&mut self, view: View) -> Result<()> {
        self.transport_focus = None;
        if self.view != view {
            self.views[self.view as usize] = ViewState {
                list_focus: self.list_focus,
                search_focus: self.search_focus,
                category_filter_focus: self.category_filter_focus,
                show_category_filter: self.show_category_filter,
                side_cursor: self.side_cursor,
                tracks: self.tracks.take(),
            };
            let state = std::mem::take(&mut self.views[view as usize]);
            self.view = view;
            self.play_on_load = false;
            self.list_focus = state.list_focus;
            self.search_focus = state.search_focus;
            self.category_filter_focus = state.category_filter_focus;
            self.show_category_filter = state.show_category_filter;
            self.side_cursor = state.side_cursor;
            self.tracks = state.tracks;
            self.search_due = None;
            self.track_request = None;
            self.category_request = None;
            self.playlist_request = None;
        }
        self.refresh()
    }

    fn prompt(&mut self, prompt: Prompt, label: &'static str, value: String) {
        self.overlay = Some(Overlay::Input {
            prompt,
            label,
            value,
        });
    }

    fn confirm(&mut self, prompt: Prompt, label: &'static str) {
        self.prompt(prompt, label, String::new());
    }

    pub fn mouse(&mut self, action: MouseAction) -> bool {
        use crossterm::event::MouseButton;

        match action {
            MouseAction::Click {
                target: Target::Key(key, modifiers),
                button: MouseButton::Left,
                ..
            } => {
                if key == K::Char('q') {
                    return true;
                }
                self.key_input(KeyEvent::new(key, modifiers), false)
            }
            MouseAction::Click {
                target:
                    target @ (Target::Volume
                    | Target::Muted
                    | Target::Seek
                    | Target::Elapsed
                    | Target::Shuffle
                    | Target::Repeat),
                fraction,
                button,
                ..
            } => {
                let Some(playback_state) = self.playback_state else {
                    return false;
                };
                let command = match (target, button) {
                    (Target::Volume | Target::Muted, MouseButton::Right)
                    | (Target::Muted, MouseButton::Left) => Some(C::ToggleMute),
                    (Target::Volume, MouseButton::Left) => {
                        musikcore::Volume::new(fraction).ok().map(C::SetVolume)
                    }
                    (Target::Seek, MouseButton::Left)
                        if playback_state.transport_state != PlaybackTransportState::Stopped =>
                    {
                        playback_state
                            .duration
                            .and_then(|end| Duration::try_from_secs_f64(end * fraction).ok())
                            .map(C::SeekTo)
                    }
                    (Target::Elapsed, MouseButton::Left)
                        if matches!(
                            playback_state.transport_state,
                            PlaybackTransportState::Playing | PlaybackTransportState::Paused
                        ) =>
                    {
                        Some(C::TogglePause)
                    }
                    (Target::Shuffle, MouseButton::Left) => Some(C::ToggleShuffle),
                    (Target::Repeat, MouseButton::Left) => Some(C::ToggleRepeat),
                    _ => None,
                };
                if let Some(command) = command {
                    let result = self.playback.control(command);
                    self.report(result);
                }
                false
            }
            MouseAction::Click {
                target,
                index,
                double,
                button,
                ..
            } => {
                self.mouse_focus(target);
                if !self.mouse_select(target, index, true) {
                    return false;
                }
                let activate = double
                    || matches!(
                        target,
                        Target::SettingsOptions | Target::LibraryType | Target::ConfigureConnection
                    );
                if button == MouseButton::Right
                    && matches!(
                        target,
                        Target::Tracks
                            | Target::Categories
                            | Target::Playlists
                            | Target::Directories
                    )
                {
                    self.key(KeyEvent::new(K::Enter, M::ALT))
                } else if button == MouseButton::Left
                    && (activate
                        || matches!(target, Target::RemoteField(row) if row > crate::remote::PASSWORD)
                        || matches!(target, Target::ServerField(_, true)))
                {
                    self.key(KeyEvent::new(K::Enter, M::NONE))
                } else {
                    false
                }
            }
            MouseAction::Scroll {
                target,
                down,
            } => {
                if matches!(target, Target::Categories | Target::Playlists | Target::Directories) {
                    self.mouse_focus(target);
                    let count = match target {
                        Target::Categories => self.categories.len(),
                        Target::Playlists => self.playlists.len(),
                        _ => self.directories.len(),
                    };
                    let index = if down {
                        self.side_cursor.saturating_add(3).min(count.saturating_sub(1))
                    } else {
                        self.side_cursor.saturating_sub(3)
                    };
                    self.mouse_select(target, index, false);
                    return false;
                }
                if matches!(
                    target,
                    Target::Tracks
                        | Target::SettingsFolders
                        | Target::SettingsPaths
                        | Target::SettingsList
                        | Target::Menu
                        | Target::RemoteChoice
                        | Target::Text
                ) {
                    self.mouse_focus(target);
                    for _ in 0..3 {
                        self.key(KeyEvent::new(
                            if down {
                                K::Down
                            } else {
                                K::Up
                            },
                            M::NONE,
                        ));
                    }
                }
                false
            }
            MouseAction::Move {
                target,
                index,
            } => {
                self.mouse_focus(target);
                self.mouse_select(target, index, false);
                false
            }
        }
    }

    fn mouse_focus(&mut self, target: Target) {
        use crate::settings::SettingsFocus;

        match target {
            Target::Tracks
            | Target::Categories
            | Target::Playlists
            | Target::Directories
            | Target::Search
            | Target::CategoryFilter => {
                self.transport_focus = None;
                self.list_focus = target == Target::Tracks;
                self.search_focus = target == Target::Search;
                self.category_filter_focus = target == Target::CategoryFilter;
            }
            Target::SettingsFolders => self.settings.focus = SettingsFocus::Folders,
            Target::SettingsPaths => self.settings.focus = SettingsFocus::MusicPaths,
            Target::SettingsOptions => self.settings.focus = SettingsFocus::Options,
            Target::LibraryType => self.settings.focus = SettingsFocus::LibraryType,
            Target::ConfigureConnection => self.settings.focus = SettingsFocus::ConfigureConnection,
            _ => {}
        }
    }

    fn mouse_select(&mut self, target: Target, index: usize, visible: bool) -> bool {
        match target {
            Target::Tracks => {
                let height = self.height;
                if let Some(rows) = self.rows_mut() {
                    let position = if visible {
                        rows.visible(height).nth(index)
                    } else {
                        rows.scroll_position(index)
                    };
                    if let Some(position) = position {
                        rows.cursor = position;
                        return true;
                    }
                }
                return false;
            }
            Target::Categories | Target::Playlists | Target::Directories => {
                if self.side_cursor != index {
                    self.side_cursor = index;
                    let result = match target {
                        Target::Categories => self.select_category(),
                        Target::Playlists => self.select_playlist(),
                        _ => Ok(()),
                    };
                    self.report(result);
                }
            }
            Target::SettingsFolders => self.settings.folder_cursor = index,
            Target::SettingsPaths => self.settings.path_cursor = index,
            Target::SettingsOptions | Target::SettingsList => self.settings.cursor = index,
            Target::Menu => {
                if let Some(Overlay::Menu {
                    cursor,
                    ..
                }) = &mut self.overlay
                {
                    *cursor = index;
                }
            }
            Target::ServerField(field, _) => {
                if let Some(form) = &mut self.settings.server {
                    form.focus(field);
                }
            }
            Target::RemoteField(field) => {
                if let Some(Overlay::Remote(form)) = &mut self.overlay {
                    form.focus(field);
                }
            }
            Target::RemoteChoice => {
                if let Some(Overlay::Remote(form)) = &mut self.overlay
                    && let Some((_, cursor)) = &mut form.choice
                {
                    *cursor = index;
                }
            }
            _ => {}
        }
        true
    }

    pub fn key(&mut self, event: KeyEvent) -> bool {
        self.key_input(event, true)
    }

    fn key_input(&mut self, mut event: KeyEvent, physical: bool) -> bool {
        if event.code == K::Tab && event.modifiers.contains(M::SHIFT) {
            event.code = K::BackTab;
        }
        if self.view == View::Settings && self.overlay.is_none() && self.settings.capturing_key() {
            let result = self.settings_key(event);
            self.report(result);
            return false;
        }
        if event.modifiers.contains(M::CONTROL) && matches!(event.code, K::Char('c' | 'd')) {
            return true;
        }
        if let Some(Overlay::Remote(form)) = &mut self.overlay {
            self.message.clear();
            match form.key(event, &self.context) {
                Ok(true) => {
                    self.overlay = None;
                    let result = self.refresh();
                    self.report(result);
                }
                Ok(false) => {}
                Err(error) => self.message = error.to_string(),
            }
            return false;
        }
        if let Some(overlay) = &mut self.overlay {
            let mut close = event.code == K::Esc;
            let mut submit = None;
            let mut choice = None;
            match overlay {
                Overlay::Input {
                    prompt,
                    value,
                    ..
                } => match event.code {
                    K::Enter => {
                        submit = Some((*prompt, std::mem::take(value)));
                        close = true;
                    }
                    K::Backspace => {
                        value.pop();
                    }
                    K::Char(character) if !event.modifiers.intersects(M::CONTROL | M::ALT) => {
                        value.push(character)
                    }
                    _ => {}
                },
                Overlay::Text {
                    scroll,
                    ..
                } => match event.code {
                    K::Up => *scroll = scroll.saturating_sub(1),
                    K::Down => *scroll = scroll.saturating_add(1),
                    K::PageUp => *scroll = scroll.saturating_sub(10),
                    K::PageDown => *scroll = scroll.saturating_add(10),
                    K::Enter | K::Char('q') => close = true,
                    _ => {}
                },
                Overlay::Menu {
                    menu,
                    cursor,
                } => {
                    if event.code == K::Enter {
                        choice = Some((*menu, *cursor));
                        close = true;
                    } else if matches!(menu, Menu::Rating)
                        && let K::Char(digit @ '0'..='5') = event.code
                    {
                        choice = Some((*menu, digit as usize - '0' as usize));
                        close = true;
                    } else {
                        move_cursor(cursor, event.code, menu.labels().len(), self.height);
                    }
                }
                Overlay::Help => close = true,
                Overlay::Remote(_) => unreachable!(),
            }
            if close {
                self.overlay = None;
                self.lyrics_request = None;
                self.detail_request = None;
            }
            if let Some((menu, index)) = choice {
                let result = self.choose(menu, index);
                self.report(result);
            }
            if let Some((prompt, value)) = submit {
                self.message.clear();
                let result = self.submit(prompt, &value);
                self.report(result);
            }
            return false;
        }
        if self.transport_focus.is_none()
            && (self.search_focus || self.category_filter_focus)
            && self.edit_search(event)
        {
            return false;
        }
        if event.code == K::Char('q') && event.modifiers.is_empty() {
            return true;
        }
        if self.view == View::Settings && event.code == K::Char(' ') && event.modifiers.is_empty() {
            let result = self.settings_key(event);
            self.report(result);
            return false;
        }
        if physical && (self.view != View::Settings || self.settings.main_menu()) {
            let Some(mapped) = self.settings.hotkeys.translate(event) else {
                return false;
            };
            event = mapped;
        }
        self.message.clear();
        let result = self.handle_key(event);
        self.report(result);
        false
    }

    fn settings_key(&mut self, event: KeyEvent) -> Result<()> {
        use crate::settings::Action;
        match self.settings.key(event, &self.context, &mut self.indexer)? {
            Some(Action::ConfigureConnection) => self.open_remote_connection()?,
            Some(Action::SelectLibrary) => self.open_menu(Menu::LibraryType),
            None => {}
        }
        Ok(())
    }

    fn handle_key(&mut self, event: KeyEvent) -> Result<()> {
        if self.view == View::Settings && !self.settings.main_menu() {
            return self.settings_key(event);
        }
        let ctrl = event.modifiers.contains(M::CONTROL);
        let alt = event.modifiers.contains(M::ALT);
        let key = event.code;
        if !alt && let Some(command) = transport(key, ctrl) {
            return self.playback.control(command);
        }
        if let K::F(1..=5) = key {
            let K::F(number) = key else {
                unreachable!()
            };
            return self.switch(View::ALL[usize::from(number - 1)]);
        }
        match (key, ctrl, alt) {
            (K::Char('t'), false, false) => return self.switch(View::Library),
            (K::Char('n'), false, false) => return self.switch(View::Queue),
            (K::Char('b'), false, false) => return self.switch(View::Browse),
            (K::Char('s'), false, false) => return self.switch(View::Settings),
            (K::Char('5'), false, false) => return self.switch(View::Playlists),
            (K::Char('1'..='4'), false, false) => {
                let K::Char(digit) = key else {
                    unreachable!()
                };
                self.switch(View::Browse)?;
                self.category_field = digit as usize - '1' as usize;
                self.list_focus = false;
                self.category_filter_focus = false;
                self.side_cursor = 0;
                self.category = None;
                self.categories.clear();
                self.category_top = 0;
                self.tracks = None;
                return self.query_categories();
            }
            (K::Char('x'), false, false) => {
                self.switch(View::Queue)?;
                if let (Some(row), Some(rows)) = (self.queue.current_row(), &mut self.queue_rows) {
                    rows.cursor = Position::track(row);
                }
                return Ok(());
            }
            (K::Char('?'), false, false) => {
                self.switch(View::Settings)?;
                self.settings.open_bindings();
                return Ok(());
            }
            (K::F(12), false, false) => {
                self.overlay = Some(Overlay::Help);
                return Ok(());
            }
            (K::Char('6'), false, false) => {
                self.open_menu(Menu::Category);
                return Ok(());
            }
            (K::Char('a'), false, false) if self.view == View::Settings => {
                return self.switch(View::Browse);
            }
            (K::Char('f'), true, false) if self.view == View::Browse => {
                self.show_category_filter = !self.show_category_filter;
                self.category_filter_focus = self.show_category_filter;
                if self.show_category_filter {
                    self.list_focus = false;
                } else {
                    self.category_filter.clear();
                    self.search_due = None;
                    self.query_categories()?;
                }
                return Ok(());
            }
            (K::Char('/' | 'f'), _, false) => {
                self.switch(View::Library)?;
                self.search_focus = true;
                return Ok(());
            }
            (K::Char('m'), false, true) => {
                self.match_mode = match self.match_mode {
                    SearchMode::Substring => SearchMode::Regex,
                    _ => SearchMode::Substring,
                };
                return self.refresh();
            }
            (K::Char('d'), false, _) => return self.open_directory(),
            (K::Char('r'), true, false) => {
                self.indexer.schedule(Scan::All)?;
                self.overlay = Some(Overlay::Text {
                    title: "metadata indexer".into(),
                    body: "scanning library...".into(),
                    scroll: 0,
                });
                return Ok(());
            }
            (K::Char('`'), false, false) => {
                self.show_diagnostics();
                return Ok(());
            }
            (K::Char('e'), true, false) => {
                self.switch(View::Settings)?;
                return self.settings.open_equalizer(&self.context, &self.indexer);
            }
            (K::Char('v'), false, false) => {
                self.context.visualizers().set_spectrum_enabled(!self.spectrum)?;
                self.spectrum = !self.spectrum;
                return Ok(());
            }
            (K::Char('L'), false, false) | (K::Char('l'), true, false) => return self.lyrics(),
            (K::F(6), _, _) => return self.refresh(),
            _ => {}
        }
        if self.view == View::Settings {
            return self.settings_key(event);
        }
        if matches!(key, K::Tab | K::BackTab) {
            let panels = match self.view {
                View::Queue => 1,
                View::Browse if self.show_category_filter => 3,
                _ => 2,
            };
            let current = match self.transport_focus {
                Some(TransportFocus::Volume) => panels,
                Some(TransportFocus::Seek) => panels + 1,
                None if self.view == View::Library => usize::from(!self.search_focus),
                None if self.list_focus => panels - 1,
                None => usize::from(self.category_filter_focus),
            };
            let next = (current
                + if key == K::BackTab {
                    panels + 1
                } else {
                    1
                })
                % (panels + 2);
            self.transport_focus = match next {
                n if n == panels => Some(TransportFocus::Volume),
                n if n > panels => Some(TransportFocus::Seek),
                _ => None,
            };
            self.search_focus = self.view == View::Library && next == 0;
            self.category_filter_focus = panels == 3 && next == 1;
            self.list_focus = next == panels - 1;
            return Ok(());
        }
        if let Some(focus) = self.transport_focus {
            let command = match (focus, key) {
                (TransportFocus::Volume, K::Left) => C::VolumeDown,
                (TransportFocus::Volume, K::Right) => C::VolumeUp,
                (TransportFocus::Volume, K::Enter) => C::ToggleMute,
                (TransportFocus::Seek, K::Left) => C::SeekBack,
                (TransportFocus::Seek, K::Right) => C::SeekForward,
                (_, K::Up | K::Down) => {
                    self.transport_focus = None;
                    self.list_focus = key == K::Up;
                    self.search_focus = key == K::Down && self.view == View::Library;
                    self.category_filter_focus = false;
                    return Ok(());
                }
                _ => return Ok(()),
            };
            return self.playback.control(command);
        }
        if self.view == View::Playlists {
            match (key, alt, self.list_focus) {
                (K::Char('n'), true, _) => {
                    self.confirm(Prompt::NewPlaylist, "new playlist name");
                    return Ok(());
                }
                (K::Char('r'), true, _) => {
                    if let Some(entry) = self.playlists.get(self.side_cursor) {
                        self.prompt(
                            Prompt::RenamePlaylist,
                            "new playlist name",
                            entry.name.clone(),
                        );
                    }
                    return Ok(());
                }
                (K::Delete, false, false) => {
                    self.confirm(Prompt::DeletePlaylist, "Delete playlist? Type yes");
                    return Ok(());
                }
                _ => {}
            }
        }
        if matches!(self.view, View::Browse | View::Playlists | View::Directory) && !self.list_focus
        {
            return self.side_key(key, alt);
        }
        if key == K::Left
            && !ctrl
            && !alt
            && matches!(self.view, View::Browse | View::Playlists | View::Directory)
        {
            self.list_focus = false;
            return Ok(());
        }
        self.track_key(key, ctrl, alt)
    }

    fn play_container(&mut self) -> Result<()> {
        if let Some(rows) = &self.tracks
            && !rows.tracks.is_empty()
        {
            self.playback.play(&rows.tracks, 0)?;
        } else if self.track_request.is_some() {
            self.play_on_load = true;
        }
        Ok(())
    }

    fn edit_search(&mut self, event: KeyEvent) -> bool {
        let category = self.category_filter_focus;
        let key = event.code;
        let value = if category {
            &mut self.category_filter
        } else {
            &mut self.search
        };
        if matches!(key, K::Esc | K::Down | K::Enter) && !event.modifiers.contains(M::ALT) {
            self.search_focus = false;
            self.category_filter_focus = false;
            if category {
                self.list_focus = false;
            }
            if key == K::Esc && !value.is_empty() {
                value.clear();
                self.search_due = Some(Instant::now());
            } else if key == K::Down && !category {
                if let Some(rows) = &mut self.tracks {
                    rows.move_cursor(key, self.height);
                }
            } else if key == K::Enter
                && !category
                && self.search_due.is_none()
                && self.track_request.is_none()
                && let Some(rows) = &self.tracks
                && !rows.tracks.is_empty()
            {
                let result = self.playback.play(&rows.tracks, 0);
                self.report(result);
            }
            return true;
        }
        if event.modifiers.intersects(M::CONTROL | M::ALT) {
            return false;
        }
        match key {
            K::Backspace | K::Delete => {
                value.pop();
            }
            K::Char(character) => value.push(character),
            _ => return false,
        }
        if category {
            self.category_request = None;
        } else {
            self.track_request = None;
            if let Some(rows) = &mut self.tracks {
                rows.move_cursor(K::Home, self.height);
            }
        }
        self.search_due = Some(Instant::now() + Duration::from_millis(200));
        true
    }

    fn select_category(&mut self) -> Result<()> {
        let selected = self.categories.get(self.side_cursor).cloned();
        if self.category != selected {
            self.category = selected;
            self.tracks = None;
            self.play_on_load = false;
        }
        self.query_tracks()
    }

    fn select_playlist(&mut self) -> Result<()> {
        let selected = self.playlists.get(self.side_cursor);
        let id = selected.map(|entry| entry.id.clone());
        if self.playlist.as_ref().map(PlaylistId::as_raw) != id.as_ref().map(PlaylistId::as_raw) {
            self.tracks = None;
            self.play_on_load = false;
        }
        self.playlist = id;
        self.playlist_name = selected.map(|entry| entry.name.clone()).unwrap_or_default();
        self.query_tracks()
    }

    fn open_directory(&mut self) -> Result<()> {
        let paths = self.indexer.paths()?;
        if self.view != View::Directory {
            self.switch(View::Directory)?;
        }
        if self.directory.is_some() {
            return Ok(());
        }
        if let Some(path) = paths.first() {
            self.read_directory(std::path::PathBuf::from(path));
        } else {
            self.message = "Add a music path in settings first".into();
        }
        self.query_tracks()
    }

    fn read_directory(&mut self, directory: std::path::PathBuf) {
        match std::fs::read_dir(&directory) {
            Ok(entries) => {
                self.directories = entries
                    .filter_map(std::result::Result::ok)
                    .filter(|entry| entry.file_type().is_ok_and(|kind| kind.is_dir()))
                    .map(|entry| entry.path())
                    .collect();
                self.directories.sort();
                self.directory = Some(directory);
                self.side_cursor = 0;
                self.tracks = None;
            }
            Err(error) => self.message = error.to_string(),
        }
    }

    fn open_remote_connection(&mut self) -> Result<()> {
        let remote_playback = self.playback.status()?.remote;
        self.overlay =
            Some(Overlay::Remote(crate::remote::Form::load(&self.context, remote_playback)?));
        Ok(())
    }

    fn open_menu(&mut self, menu: Menu) {
        let cursor = if matches!(menu, Menu::LibraryType) {
            if self.settings.daemon {
                1
            } else if self.settings.remote_library {
                menu.labels().len() - 1
            } else {
                0
            }
        } else if matches!(menu, Menu::Sort) {
            SORTS.iter().position(|sort| *sort == self.sort).unwrap_or(0)
        } else {
            0
        };
        self.overlay = Some(Overlay::Menu {
            menu,
            cursor,
        });
    }

    fn choose(&mut self, menu: Menu, index: usize) -> Result<()> {
        match menu {
            Menu::Sort => {
                self.sort = SORTS[index];
                self.tracks = None;
                self.query_tracks()
            }
            Menu::Category => match index {
                0..=3 => {
                    self.handle_key(KeyEvent::new(K::Char(char::from(b'1' + index as u8)), M::NONE))
                }
                4 => self.switch(View::Playlists),
                _ => self.open_directory(),
            },
            Menu::LibraryType => {
                if cfg!(unix) && index == 1 {
                    crate::daemon::enter(&self.context, &mut self.playback)?;
                    self.refresh()?;
                    self.overlay = Some(Overlay::Text {
                        title: "local via daemon".into(),
                        body: "musikcube starts the daemon if it is not already running.\n\nthe server plugin is disabled in this app while this mode is active, because the daemon will drive the server.".into(),
                        scroll: 0,
                    });
                    return Ok(());
                }
                let kind = if index == 0 {
                    musikcore::LibraryKind::Local
                } else {
                    musikcore::LibraryKind::Remote
                };
                crate::daemon::select(&self.context, kind)?;
                self.refresh()?;
                if kind == musikcore::LibraryKind::Remote {
                    self.open_remote_connection()?;
                }
                Ok(())
            }
            Menu::Rating => self.submit(Prompt::Rating, &index.to_string()),
            Menu::Track if index < 3 => {
                let Some(rows) = self.rows() else {
                    return Ok(());
                };
                let Some(metadata) = rows.row(rows.cursor.index) else {
                    return Ok(());
                };
                if self.view == View::Queue {
                    let origin = rows.tracks.track(rows.cursor.index)?.library()?;
                    if !self.library.as_ref().is_some_and(|library| origin.same_library(library)) {
                        self.message =
                            "Switch to the track’s library before jumping to its category.".into();
                        return Ok(());
                    }
                }
                let (field, id_field) = match index {
                    0 => (1, fields::ALBUM_ID),
                    1 => (0, fields::VISUAL_ARTIST_ID),
                    _ => (2, fields::VISUAL_GENRE_ID),
                };
                let Ok(key) = cell(metadata, id_field).parse() else {
                    return Ok(());
                };
                let value = cell(metadata, CATEGORY_FIELDS[field].1).to_owned();
                self.switch(View::Browse)?;
                self.category_field = field;
                self.category_filter = value.clone();
                self.side_cursor = 0;
                self.category = Some(Category {
                    key,
                    value,
                });
                self.query_categories()?;
                self.query_tracks()
            }
            Menu::Track | Menu::Album | Menu::ContainerActions => {
                let action = if matches!(menu, Menu::Track) {
                    index - 3
                } else {
                    index
                };
                if action == 0 {
                    self.confirm(
                        Prompt::AppendPlaylist {
                            whole_container: matches!(menu, Menu::ContainerActions),
                        },
                        "add to playlist",
                    );
                    return Ok(());
                }
                let rows = if self.view == View::Queue {
                    self.queue_rows.as_ref()
                } else {
                    self.tracks.as_ref()
                };
                let Some(rows) = rows else {
                    return Ok(());
                };
                let index = rows.cursor.index;
                if action == 4 && matches!(menu, Menu::Track) {
                    if self.view == View::Queue {
                        return self.playback.play_row(&self.queue, index);
                    }
                    if let Some(rows) = &self.tracks {
                        return self.playback.play(&rows.tracks, index);
                    }
                    return Ok(());
                }
                let selected;
                let selection = if matches!(menu, Menu::ContainerActions) {
                    &rows.tracks
                } else {
                    selected = rows.tracks.copy_rows(&rows.selected_rows())?;
                    &selected
                };
                match action {
                    1 => self.playback.insert(selection, InsertPosition::Prepend),
                    2 => self.playback.insert(selection, InsertPosition::Append),
                    3 => self.playback.insert(selection, InsertPosition::PlayNext),
                    _ => self.playback.play(selection, 0),
                }
            }
        }
    }

    fn side_key(&mut self, key: K, alt: bool) -> Result<()> {
        if self.view == View::Directory {
            match key {
                K::Enter if alt => {
                    if self.tracks.as_ref().is_some_and(|rows| !rows.tracks.is_empty()) {
                        self.open_menu(Menu::ContainerActions);
                    }
                }
                K::Enter | K::Right => {
                    if let Some(path) = self.directories.get(self.side_cursor).cloned() {
                        self.read_directory(path);
                        self.query_tracks()?;
                    }
                    if key == K::Enter {
                        return self.play_container();
                    }
                }
                K::Left | K::Backspace => {
                    if let Some(parent) =
                        self.directory.as_deref().and_then(std::path::Path::parent)
                    {
                        self.read_directory(parent.to_owned());
                        self.query_tracks()?;
                    }
                }
                _ => move_cursor(&mut self.side_cursor, key, self.directories.len(), self.height),
            }
            return Ok(());
        }
        let len = if self.view == View::Browse {
            self.categories.len()
        } else {
            self.playlists.len()
        };
        match key {
            K::Right => self.list_focus = true,
            K::Enter if alt && matches!(self.view, View::Browse | View::Playlists) => {
                if self.tracks.as_ref().is_some_and(|rows| !rows.tracks.is_empty()) {
                    self.open_menu(Menu::ContainerActions);
                }
            }
            K::Enter if self.view == View::Browse => return self.play_container(),
            K::Enter if self.view == View::Playlists => return self.play_container(),
            _ => {
                let previous = self.side_cursor;
                move_cursor(&mut self.side_cursor, key, len, self.height);
                if self.side_cursor != previous {
                    if self.view == View::Browse {
                        self.select_category()?;
                    } else {
                        self.select_playlist()?;
                    }
                }
            }
        }
        Ok(())
    }

    fn track_key(&mut self, key: K, ctrl: bool, alt: bool) -> Result<()> {
        if key == K::Char('I') && !ctrl && !alt {
            return self.track_details();
        }
        if (key, alt) == (K::Char('s'), true) {
            if self.view == View::Queue {
                if self.queue.is_empty() {
                    self.message = "The queue is empty".into();
                } else if self.queue.ids().is_empty() {
                    self.message = "Save only tracks from one accessible library.".into();
                } else {
                    self.confirm(Prompt::SaveQueue, "Save queue as playlist");
                }
            } else {
                self.open_menu(Menu::Sort);
            }
            return Ok(());
        }
        if self.view == View::Queue
            && let Some(rows) = &mut self.queue_rows
        {
            let row = rows.cursor.index;
            match (key, ctrl, alt) {
                (K::Enter, false, false) if !self.queue.is_empty() => {
                    return self.playback.play_row(&self.queue, row);
                }
                (K::Delete, false, false) if !self.queue.is_empty() => {
                    return self.playback.remove_rows(&self.queue, &rows.selected_rows());
                }
                (K::Up | K::Down, true, false) if !self.queue.is_empty() => {
                    let mut to = row;
                    move_cursor(&mut to, key, self.queue.len(), self.height);
                    if to != row {
                        self.playback.move_row(&self.queue, row, to)?;
                        rows.cursor = Position::track(to);
                    }
                    return Ok(());
                }
                (K::Char('X'), false, false) => return self.playback.clear_queue(),
                _ => {}
            }
        }
        match (key, ctrl, alt) {
            (K::Char('r'), false, false) => {
                self.open_menu(Menu::Rating);
                return Ok(());
            }
            (K::Char('a'), false, true) => {
                self.confirm(
                    Prompt::AppendPlaylist {
                        whole_container: false,
                    },
                    "Append to playlist by name",
                );
                return Ok(());
            }
            (K::Esc, _, _) => {
                if matches!(self.view, View::Browse | View::Playlists | View::Directory) {
                    self.list_focus = false;
                }
                if let Some(rows) = self.rows_mut() {
                    rows.marked.clear();
                }
                return Ok(());
            }
            _ => {}
        }

        if self.view == View::Library
            && (self.search_due.is_some() || self.track_request.is_some())
            && !alt
            && matches!(key, K::Enter | K::Char('a' | 'A'))
        {
            self.message = "waiting for search results".into();
            return Ok(());
        }
        let height = self.height;
        let rows = if self.view == View::Queue {
            self.queue_rows.as_ref()
        } else {
            self.tracks.as_ref()
        };
        let Some(rows) = rows else {
            return Ok(());
        };
        if rows.tracks.is_empty() {
            return Ok(());
        }
        let row = rows.cursor.index;
        match (key, ctrl, alt) {
            (K::Enter, false, true) => {
                self.open_menu(if rows.cursor.kind == RowKind::Album {
                    Menu::Album
                } else {
                    Menu::Track
                });
            }
            (K::Enter, false, false) if rows.cursor.kind == RowKind::Album => {
                let selection = rows.tracks.copy_rows(&rows.album_rows(row))?;
                self.playback.play(&selection, 0)?;
            }
            (K::Enter, false, false) => {
                self.playback.play(&rows.tracks, row)?;
            }
            (K::Char('a' | 'A'), false, false) => {
                let selection = rows.tracks.copy_rows(&rows.selected_rows())?;
                let position = if key == K::Char('a') {
                    InsertPosition::Append
                } else {
                    InsertPosition::PlayNext
                };
                self.playback.insert(&selection, position)?;
                self.message = format!("Queued {} track(s)", selection.len());
            }
            (K::Up | K::Down, true, false) if self.view == View::Playlists => {
                if let (Some(id), Some(library)) = (&self.playlist, &self.library) {
                    let destination = if key == K::Up && row > 0 {
                        Some(row - 1)
                    } else if key == K::Down && row + 1 < rows.tracks.len() {
                        Some(row + 2)
                    } else {
                        None
                    };
                    if let Some(destination) = destination {
                        self.mutations.push(Some(Pending::start(|done| {
                            library.move_playlist_rows(&self.context, id, &[row], destination, done)
                        })?));
                        if let Some(rows) = self.rows_mut() {
                            rows.cursor = Position::track(if key == K::Up {
                                row - 1
                            } else {
                                row + 1
                            });
                        }
                    }
                }
            }
            (K::Delete, false, false) if self.view == View::Playlists => {
                if let (Some(id), Some(library)) = (&self.playlist, &self.library) {
                    let positions = if rows.marked.is_empty() {
                        vec![row]
                    } else {
                        rows.marked.iter().copied().collect()
                    };
                    self.mutations.push(Some(Pending::start(|done| {
                        library.remove_playlist_rows(&self.context, id, &positions, done)
                    })?));
                }
            }
            (K::Char(']') | K::Char('['), false, false) => {
                let target = if key == K::Char(']') {
                    (row + 1..rows.tracks.len()).find(|index| rows.tracks.starts_album(*index))
                } else {
                    (0..row).rev().find(|index| rows.tracks.starts_album(*index))
                };
                if let Some(target) = target
                    && let Some(rows) = self.rows_mut()
                {
                    rows.cursor = Position::track(target);
                }
            }
            _ => {
                let rows = self.rows_mut().expect("track list was present");
                if key == K::Char('z') && !ctrl && !alt {
                    if !rows.marked.remove(&row) {
                        rows.marked.insert(row);
                    }
                } else {
                    rows.move_cursor(key, height);
                }
            }
        }
        Ok(())
    }

    fn submit(&mut self, prompt: Prompt, value: &str) -> Result<()> {
        let value = value.trim();
        match prompt {
            Prompt::Folder if !value.is_empty() => {
                self.indexer.add_path(value)?;
                self.indexer.schedule(Scan::Local)?;
                return self.settings.refresh(&self.context, &self.indexer);
            }
            _ => {}
        }
        let context = &self.context;
        let Some(library) = self.library.as_ref() else {
            return Ok(());
        };
        let pending = match prompt {
            Prompt::NewPlaylist if !value.is_empty() => Pending::start(|done| {
                library.create_playlist(context, value, &[], move |result| done(result.map(|_| ())))
            })?,
            Prompt::SaveQueue if !value.is_empty() => {
                let Some(rows) = self.queue_rows.as_ref().map(|window| &window.tracks) else {
                    return Ok(());
                };
                if rows.is_empty() {
                    self.message = "The queue is empty".into();
                    return Ok(());
                }
                let origin = rows.track(0)?.library()?;
                let Some(tracks) =
                    (0..rows.len()).map(|row| rows.track_id(row)).collect::<Option<Vec<_>>>()
                else {
                    self.message = "The queue contains inaccessible tracks.".into();
                    return Ok(());
                };
                Pending::start(|done| {
                    origin.create_playlist(context, value, &tracks, move |result| {
                        done(result.map(|_| ()))
                    })
                })?
            }
            Prompt::RenamePlaylist if !value.is_empty() => {
                let Some(entry) = self.playlists.get(self.side_cursor) else {
                    return Ok(());
                };
                Pending::start(|done| library.rename_playlist(context, &entry.id, value, done))?
            }
            Prompt::DeletePlaylist if value.eq_ignore_ascii_case("yes") => {
                let Some(entry) = self.playlists.get(self.side_cursor) else {
                    return Ok(());
                };
                Pending::start(|done| library.delete_playlist(context, &entry.id, done))?
            }
            Prompt::AppendPlaylist {
                whole_container,
            } if !value.is_empty() => {
                let Some(rows) = self.rows() else {
                    return Ok(());
                };
                if rows.tracks.is_empty() {
                    return Ok(());
                }
                let positions = if whole_container {
                    (0..rows.tracks.len()).collect()
                } else {
                    rows.selected_rows()
                };
                let tracks = rows.tracks.copy_rows(&positions)?;
                for row in 0..tracks.len() {
                    if !tracks.track(row)?.library()?.same_library(library) {
                        self.message = "Choose only tracks from the playlist’s library.".into();
                        return Ok(());
                    }
                }
                self.append_request = Some(PlaylistAppend {
                    name: value.to_owned(),
                    tracks,
                    playlists: Pending::start(|done| library.playlists(context, done))?,
                });
                return Ok(());
            }
            Prompt::Rating => {
                let Some(rating) = value.parse::<u32>().ok().filter(|rating| *rating <= 5) else {
                    self.message = "Enter a rating from 0 to 5".into();
                    return Ok(());
                };
                let Some(rows) = self.rows() else {
                    return Ok(());
                };
                if rows.tracks.is_empty() {
                    return Ok(());
                }
                let track = rows.tracks.track(rows.cursor.index)?;
                Pending::start(|done| track.set_rating(context, rating, done))?
            }
            _ => return Ok(()),
        };
        self.mutations.push(Some(pending));
        Ok(())
    }

    fn show_diagnostics(&mut self) {
        use std::io::{Read, Seek, SeekFrom};
        const TAIL: u64 = 16 * 1024;
        let recent = (|| -> std::io::Result<String> {
            let mut file = std::fs::File::open(&self.diagnostics_path)?;
            let start = file.metadata()?.len().saturating_sub(TAIL);
            file.seek(SeekFrom::Start(start))?;
            let mut bytes = Vec::new();
            file.take(TAIL).read_to_end(&mut bytes)?;
            Ok(String::from_utf8_lossy(&bytes).into_owned())
        })()
        .unwrap_or_else(|error| error.to_string());
        self.overlay = Some(Overlay::Text {
            title: "debug logs".into(),
            body: format!("{}\n\n{recent}", self.diagnostics_path.display()),
            scroll: 0,
        });
    }

    fn track_details(&mut self) -> Result<()> {
        let Some(rows) = self.rows().filter(|rows| !rows.tracks.is_empty()) else {
            return Ok(());
        };
        let track = rows.tracks.track(rows.cursor.index)?;
        let keys = TRACK_DETAILS.map(|(_, key)| key);
        self.detail_request = Some(Pending::start(|done| track.read(&self.context, &keys, done))?);
        self.overlay = Some(Overlay::Text {
            title: "Track information".into(),
            body: "Reading metadata...".into(),
            scroll: 0,
        });
        Ok(())
    }

    fn lyrics(&mut self) -> Result<()> {
        if self.now_playing.as_ref().is_none_or(|track| track.title.is_empty()) {
            self.message = "Play a track to look up its lyrics".into();
            return Ok(());
        }
        self.overlay = Some(Overlay::Text {
            title: "Lyrics".into(),
            body: "Looking up lyrics...".into(),
            scroll: 0,
        });
        if let Ok(track) = self.playback.current_track() {
            self.detail_request =
                Some(Pending::start(|done| track.read(&self.context, &[fields::LYRICS], done))?);
            Ok(())
        } else {
            self.online_lyrics()
        }
    }

    fn online_lyrics(&mut self) -> Result<()> {
        let Some(track) = &self.now_playing else {
            return Ok(());
        };
        self.lyrics_request = Some(Pending::start(|done| {
            self.context.find_lyrics(&track.artist, &track.title, done)
        })?);
        Ok(())
    }
}

const TRACK_DETAILS: [(&str, TrackField<'static>); 8] = [
    ("Title", fields::TITLE),
    ("Artist", fields::ARTIST),
    ("Album", fields::ALBUM),
    ("Genre", fields::GENRE),
    ("Disc", fields::DISC),
    ("Track", fields::TRACK),
    ("Rating", fields::RATING),
    ("File", fields::FILENAME),
];

fn transport(key: K, ctrl: bool) -> Option<C> {
    Some(match (key, ctrl) {
        (K::Char(' '), false) | (K::Char('p'), true) => C::TogglePause,
        (K::Char('x'), true) => C::Stop,
        (K::Char('m'), false) => C::ToggleMute,
        (K::Char('l'), false) => C::Next,
        (K::Char('j'), false) => C::Previous,
        (K::Char('i'), false) => C::VolumeUp,
        (K::Char('k'), false) => C::VolumeDown,
        (K::Char('u'), false) => C::SeekBack,
        (K::Char('o'), false) => C::SeekForward,
        (K::Char('y'), false) => C::SeekBackProportional,
        (K::Char('p'), false) => C::SeekForwardProportional,
        (K::Char('.'), false) => C::ToggleRepeat,
        (K::Char(','), false) => C::ToggleShuffle,
        _ => return None,
    })
}

fn available<T>(result: Result<T>) -> Result<Option<T>> {
    match result {
        Ok(value) => Ok(Some(value)),
        Err(error) if error.kind == musikcore::ErrorKind::NotFound => Ok(None),
        Err(error) => Err(error),
    }
}

pub fn move_cursor(cursor: &mut usize, key: K, len: usize, page: usize) {
    let last = len.saturating_sub(1);
    *cursor = match key {
        K::Up => cursor.saturating_sub(1),
        K::Down => cursor.saturating_add(1),
        K::PageUp => cursor.saturating_sub(page),
        K::PageDown => cursor.saturating_add(page),
        K::Home => 0,
        K::End => last,
        _ => *cursor,
    }
    .min(last);
}

#[cfg(unix)]
impl Drop for App {
    fn drop(&mut self) {
        let _session = crate::daemon::SessionGuard::enter().expect("protect daemon session");
        self.context.shutdown().expect("shut down application context");
    }
}
