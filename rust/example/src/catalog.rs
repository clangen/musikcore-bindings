/* coordinate typed requests and presentation caches on the UI thread. the
binding layer owns native callbacks and handles; rendering never waits for
catalog or network I/O. */
use crate::{
    model::{self, Choice, Facet, Page as View, Row, Viewport},
    musikcore::{Result, Runtime, Wake},
};
use ::musikcore::track_fields;
use eframe::egui;
use std::{
    cell::{Cell, RefCell},
    collections::{BTreeMap, HashMap, HashSet},
    ops::Range,
    path::Path,
    rc::Rc,
    time::{Duration, Instant},
};

type Tracks = ::musikcore::TrackResult;
type TrackPage = ::musikcore::TrackPage;
type Queue = ::musikcore::PlayQueue;
type Done<T> = Box<dyn FnOnce(::musikcore::Result<T>)>;

#[derive(Clone)]
enum Kind {
    Search(usize),
    Facet(usize),
    Playlists,
    Page(usize),
    Write(String),
    Connect,
    Albums(u64),
    Thumbnail(i64, u64),
    VerifyEdit {
        playlist: i64,
        expected: Vec<i64>,
        updated: Vec<i64>,
        message: String,
    },
}
enum Payload {
    Tracks(Tracks),
    Choices(Vec<Choice>),
    Playlists(Vec<::musikcore::Playlist>),
    Rows(TrackPage),
    Written,
    Connected,
    Albums(Vec<Album>),
    Image(Vec<u8>),
}
struct Completion {
    source: u64,
    query: u64,
    ticket: u64,
    kind: Kind,
    result: Result<Payload>,
}
enum Event {
    Completion(Completion),
    Playback,
    Library,
    Remote,
    Queue,
    Playlists,
    Index(::musikcore::IndexerEvent),
}
type Inbox = Rc<RefCell<Vec<Event>>>;
/* preserve the view generation across asynchronous work so a cancelled or
superseded completion cannot update a different source or result window. */
struct Delivery {
    inbox: Inbox,
    source: u64,
    query: u64,
    ticket: u64,
    kind: Kind,
}
impl Delivery {
    fn finish(self, result: Result<Payload>) {
        self.inbox.borrow_mut().push(Event::Completion(Completion {
            source: self.source,
            query: self.query,
            ticket: self.ticket,
            kind: self.kind,
            result,
        }));
    }
}

#[derive(Clone)]
struct Album {
    name: String,
    artist: String,
    cover: i64,
}

pub struct Notice {
    pub text: String,
    pub error: bool,
    pub expires: Option<Instant>,
}

/* owns one managed runtime. raw handles never leave the adapter, and callbacks
only run during dispatch on the thread that created it. */
pub struct Catalog {
    musikcore: Runtime,
    inbox: Inbox,
    local: ::musikcore::Library,
    remote: Option<::musikcore::RemoteSession>,
    remote_library: Option<::musikcore::Library>,
    playback: RefCell<::musikcore::Playback>,
    events: ::musikcore::ContextEvents,
    indexer: ::musikcore::Indexer,
    source_revision: u64,
    generation: u64,
    ticket: Cell<u64>,
    requests: BTreeMap<u64, (::musikcore::Request, Kind)>,
    query_parts: BTreeMap<usize, Option<Vec<i64>>>,
    facet_order: Vec<usize>,
    tracks: Option<Tracks>,
    ids: Vec<i64>,
    rows: BTreeMap<usize, Row>,
    dirty_rows: HashSet<i64>,
    pending_pages: BTreeMap<usize, u64>,
    failed_pages: HashSet<usize>,
    viewport: Viewport,
    albums: Vec<Album>,
    cover_id: i64,
    art_revision: u64,
    art_track: (Option<String>, String, String),
    art_library: Option<::musikcore::Library>,
    playlist_ticket: u64,
    saw_index_progress: bool,
    cover_pending: bool,
    pub artwork: Option<egui::TextureHandle>,
    #[cfg(feature = "checks")]
    artwork_cached: bool,
    cache: crate::artwork::Cache,
    artwork_key: Option<String>,
    remote_key: String,
    playback_key: Option<String>,
    pub page: View,
    pub facets: [Facet; 3],
    pub playlists: Vec<::musikcore::Playlist>,
    pub filter: String,
    pub order: ::musikcore::Sort,
    pub descending: bool,
    pub using_remote: bool,
    pub connecting: bool,
    pub searching: bool,
    pub notice: Option<Notice>,
    pub paths: Vec<String>,
    pub index_state: ::musikcore::IndexerState,
    pub index_updates: i32,
    index_dirty: bool,
    next_index_refresh: Instant,
    pub playing: Row,
    pub snapshot: ::musikcore::PlaybackSnapshot,
    pub revision: u64,
    pub source_changed: bool,
    pub connected_successfully: bool,
}
impl Catalog {
    pub fn new(plugins: &Path, wake: Wake) -> Result<Self> {
        let musikcore = Runtime::catalog(plugins, wake)?;
        let local = musikcore.core().library().map_err(|e| e.to_string())?;
        let playback = RefCell::new(musikcore.core().playback().map_err(|e| e.to_string())?);
        let events = musikcore.core().events().map_err(|e| e.to_string())?;
        let indexer = musikcore.core().indexer().map_err(|e| e.to_string())?;
        musikcore.core().visualizers().set_spectrum_enabled(true).map_err(|e| e.to_string())?;
        let snapshot = playback.borrow().snapshot().map_err(|e| e.to_string())?;
        let mut c = Self {
            musikcore,
            inbox: Rc::default(),
            local,
            remote: None,
            remote_library: None,
            playback,
            events,
            indexer,
            source_revision: 0,
            generation: 0,
            ticket: Cell::new(0),
            requests: BTreeMap::new(),
            query_parts: BTreeMap::new(),
            facet_order: Vec::new(),
            tracks: None,
            ids: Vec::new(),
            rows: BTreeMap::new(),
            dirty_rows: HashSet::new(),
            pending_pages: BTreeMap::new(),
            failed_pages: HashSet::new(),
            viewport: Viewport::default(),
            albums: Vec::new(),
            cover_id: 0,
            art_revision: 0,
            art_track: (None, String::new(), String::new()),
            art_library: None,
            playlist_ticket: 0,
            saw_index_progress: false,
            cover_pending: false,
            artwork: None,
            #[cfg(feature = "checks")]
            artwork_cached: false,
            cache: crate::artwork::Cache::new(),
            artwork_key: None,
            remote_key: String::new(),
            playback_key: None,
            page: View::Library,
            facets: Default::default(),
            playlists: Vec::new(),
            filter: String::new(),
            order: ::musikcore::Sort::Album,
            descending: false,
            using_remote: false,
            connecting: false,
            searching: false,
            notice: None,
            paths: Vec::new(),
            index_state: ::musikcore::IndexerState::Idle,
            index_updates: 0,
            index_dirty: false,
            next_index_refresh: Instant::now(),
            playing: Row::default(),
            snapshot,
            revision: 0,
            source_changed: false,
            connected_successfully: false,
        };
        c.refresh_index()?;
        c.update_player();
        if c.playing.id > 0 {
            c.playback_key = None;
        }
        c.refresh_lists()?;
        c.refresh()?;
        Ok(c)
    }
    pub fn report(&mut self, text: impl Into<String>, error: bool, timed: bool) {
        self.notice = Some(Notice {
            text: text.into(),
            error,
            expires: timed.then(|| Instant::now() + Duration::from_secs(4)),
        });
    }
    pub fn action(&mut self, result: Result<()>) {
        if let Err(error) = result {
            self.report(error, true, false);
        }
    }
    fn library(&self) -> &::musikcore::Library {
        if self.using_remote {
            self.remote_library.as_ref().expect("selected remote catalog")
        } else {
            &self.local
        }
    }
    pub fn core(&self) -> &::musikcore::Context {
        self.musikcore.core()
    }

    fn request<T: 'static>(
        &mut self,
        kind: Kind,
        submit: impl FnOnce(&Self, Done<T>) -> ::musikcore::Result<::musikcore::Request>,
        convert: impl FnOnce(T) -> Payload + 'static,
    ) -> Result<u64> {
        let ticket = self.ticket.get() + 1;
        self.ticket.set(ticket);
        let completion = Delivery {
            inbox: self.inbox.clone(),
            source: self.source_revision,
            query: self.generation,
            ticket,
            kind: kind.clone(),
        };
        let request = submit(
            self,
            Box::new(move |result| {
                completion.finish(result.map(convert).map_err(|error| error.to_string()));
            }),
        )
        .map_err(|error| error.to_string())?;
        self.requests.insert(ticket, (request, kind));
        Ok(ticket)
    }

    fn cancel_query(&mut self) {
        self.generation += 1;
        let obsolete: Vec<_> = self
            .requests
            .iter()
            .filter(|(_, (_, kind))| {
                matches!(kind, Kind::Search(_) | Kind::Facet(_) | Kind::Page(_))
            })
            .map(|(ticket, _)| *ticket)
            .collect();
        for ticket in obsolete {
            if let Some((id, _)) = self.requests.remove(&ticket) {
                let _ = id.cancel();
            }
        }
        self.query_parts.clear();
        self.pending_pages.clear();
        self.failed_pages.clear();
    }
    pub fn navigate(&mut self, page: View) -> Result<()> {
        if self.page != page {
            self.page = page;
            self.tracks = None;
            self.ids.clear();
            self.rows.clear();
            self.revision += 1;
            self.viewport = Viewport::default();
        }
        self.refresh()
    }
    /* choices form a chain: replacing an earlier choice retires its descendants,
    while choosing any All entry starts over, including the text search. */
    pub fn select_facet(&mut self, field: usize, choice: Option<Choice>) {
        let Some(choice) = choice else {
            self.facet_order.clear();
            for facet in &mut self.facets {
                facet.selected = None;
            }
            self.filter.clear();
            return;
        };
        if self.facets[field].selected.as_ref() == Some(&choice) {
            return;
        }
        let position =
            self.facet_order.iter().position(|i| *i == field).unwrap_or(self.facet_order.len());
        for descendant in self.facet_order.drain(position..) {
            self.facets[descendant].selected = None;
        }
        self.facets[field].selected = Some(choice);
        self.facet_order.push(field);
    }
    pub fn facet_rank(&self, field: usize) -> Option<usize> {
        self.facet_order.iter().position(|i| *i == field)
    }
    /* a selected list depends only on earlier choices. an unselected list sees
    the whole chain, allowing any category to become the next filtering step. */
    fn facet_predecessors(&self, field: usize) -> &[usize] {
        &self.facet_order[..self.facet_rank(field).unwrap_or(self.facet_order.len())]
    }
    pub fn refresh(&mut self) -> Result<()> {
        self.facet_order.retain(|i| self.facets[*i].selected.is_some());
        for i in 0..self.facets.len() {
            if self.facets[i].selected.is_some() && !self.facet_order.contains(&i) {
                self.facet_order.push(i);
            }
        }
        self.cancel_query();
        match self.page {
            View::Queue => {
                self.searching = false;
                self.refresh_queue()?;
            }
            View::Playlist(id) => {
                let playlist = self.playlist_id(id)?;
                self.searching = true;
                self.query_parts.insert(0, None);
                self.request(
                    Kind::Search(0),
                    |c, done| c.library().playlist(c.core(), &playlist, done),
                    Payload::Tracks,
                )?;
            }
            View::Library => {
                self.searching = true;
                let text = self.filter.trim().to_owned();
                self.query_parts.insert(0, None);
                self.request(
                    Kind::Search(0),
                    |c, done| {
                        c.library().search(
                            c.core(),
                            ::musikcore::Search {
                                text: &text,
                                sort: c.order,
                                ..Default::default()
                            },
                            done,
                        )
                    },
                    Payload::Tracks,
                )?;
                for i in 0..3 {
                    if let Some(choice) = &self.facets[i].selected {
                        let id = choice.id;
                        let field =
                            [track_fields::GENRE, track_fields::ARTIST, track_fields::ALBUM][i];
                        self.query_parts.insert(i + 1, None);
                        self.request(
                            Kind::Search(i + 1),
                            |c, done| c.library().category(c.core(), field, id, c.order, done),
                            Payload::Tracks,
                        )?;
                    }
                    let fields = [
                        ::musikcore::Facet::Genre,
                        ::musikcore::Facet::Artist,
                        ::musikcore::Facet::Album,
                    ];
                    let selections: Vec<_> = self
                        .facet_predecessors(i)
                        .iter()
                        .filter_map(|j| {
                            self.facets[*j].selected.as_ref().map(|choice| (fields[*j], choice.id))
                        })
                        .collect();
                    self.request(
                        Kind::Facet(i),
                        |c, done| c.library().facets(c.core(), fields[i], &text, &selections, done),
                        |values| {
                            Payload::Choices(
                                values
                                    .into_iter()
                                    .map(|value| Choice {
                                        id: value.id,
                                        name: value.value,
                                    })
                                    .collect(),
                            )
                        },
                    )?;
                }
            }
        }
        Ok(())
    }

    fn finish_search(&mut self) -> Result<()> {
        if self.query_parts.is_empty() || self.query_parts.values().any(Option::is_none) {
            return Ok(());
        }
        let mut parts = std::mem::take(&mut self.query_parts);
        let ids = parts.remove(&0).flatten().unwrap_or_default();
        let categories: [Option<Vec<i64>>; 3] =
            std::array::from_fn(|i| parts.remove(&(i + 1)).flatten());
        let constraints = categories.iter().flatten().cloned().collect::<Vec<_>>();
        let visible = model::intersect(
            ids.clone(),
            &constraints,
            self.page == View::Library && self.descending,
        );
        let tracks = self.make_result(&visible)?;
        self.adopt(tracks);
        self.searching = false;
        Ok(())
    }
    fn make_result(&self, ids: &[i64]) -> Result<Tracks> {
        self.library().make_tracks(ids).map_err(|error| error.to_string())
    }

    fn adopt(&mut self, tracks: Tracks) {
        let ids = tracks.ids().collect::<Vec<_>>();
        for (_, ticket) in std::mem::take(&mut self.pending_pages) {
            if let Some((id, _)) = self.requests.remove(&ticket) {
                let _ = id.cancel();
            }
        }
        if ids != self.ids {
            /* carry metadata by identity across a reorder; positional caches cannot
            be reused directly because duplicates and moved rows have new indices. */
            let cache: HashMap<_, _> =
                self.rows.values().map(|row| (row.id, row.clone())).collect();
            self.rows = ids
                .iter()
                .enumerate()
                .filter_map(|(i, id)| cache.get(id).map(|row| (i, row.clone())))
                .collect();
            self.ids = ids;
            self.revision += 1;
        }
        self.tracks = Some(tracks);
    }
    pub fn refresh_lists(&mut self) -> Result<()> {
        self.refresh_playlists()
    }
    fn refresh_playlists(&mut self) -> Result<()> {
        self.playlist_ticket = self.request(
            Kind::Playlists,
            |c, done| c.library().playlists(c.core(), done),
            Payload::Playlists,
        )?;
        Ok(())
    }

    fn queue(&self) -> Result<Queue> {
        self.playback.borrow().queue().map_err(|e| e.to_string())
    }

    fn refresh_queue(&mut self) -> Result<()> {
        let queue = self.queue()?;
        match queue.tracks() {
            Ok(tracks) => self.adopt(tracks),
            Err(error) if error.kind == ::musikcore::ErrorKind::NotFound => {
                self.ids.clear();
                self.rows.clear();
                self.tracks = None;
            }
            Err(error) => return Err(error.to_string()),
        }
        Ok(())
    }

    pub fn select(&mut self, remote: bool) -> Result<()> {
        if remote && self.remote_library.is_none() {
            return Err("Connect to a remote library first.".into());
        }
        let library = if remote {
            self.remote_library.as_ref().expect("connected catalog")
        } else {
            &self.local
        };
        self.core().set_library(Some(library)).map_err(|e| e.to_string())?;
        self.source_revision += 1;
        self.using_remote = remote;
        self.playback_key = None;
        self.update_player();
        self.page = View::Library;
        self.facets = Default::default();
        self.facet_order.clear();
        self.playlists.clear();
        self.albums.clear();
        self.artwork = None;
        self.cover_id = 0;
        self.cover_pending = false;
        self.art_track = (None, String::new(), String::new());
        self.tracks = None;
        self.ids.clear();
        self.rows.clear();
        self.source_changed = true;
        self.viewport = Viewport::default();
        self.notice = None;
        self.refresh()?;
        self.update_cover()?;
        self.refresh_lists()
    }
    pub fn has_remote(&self) -> bool {
        self.remote_library.is_some()
            && self
                .remote
                .as_ref()
                .is_some_and(|remote| remote.state() == ::musikcore::RemoteState::Connected)
    }
    pub fn remote_loading(&self) -> bool {
        self.connecting || (self.using_remote && self.searching && self.tracks.is_none())
    }
    pub fn connect(&mut self, settings: &crate::settings::Server) -> Result<()> {
        self.disconnect()?;
        self.remote_key = format!("remote:{}:{}", settings.identity(), settings.allow_untrusted);
        let mut remote = ::musikcore::RemoteSession::new(::musikcore::RemoteOptions {
            host: settings.host.trim(),
            password: &settings.password,
            websocket_port: settings.metadata_port,
            http_port: settings.audio_port,
            websocket_tls: settings.tls,
            http_tls: settings.tls,
            allow_untrusted_http_certificate: settings.tls && settings.allow_untrusted,
            ..Default::default()
        })
        .map_err(|error| error.to_string())?;

        let inbox = self.inbox.clone();
        remote
            .set_observer(self.musikcore.core(), move |_| {
                inbox.borrow_mut().push(Event::Remote);
            })
            .map_err(|error| error.to_string())?;

        /* the binding owns callback storage; this adapter only keeps the UI
        generation and ticket used to reject obsolete connection results. */
        let ticket = self.ticket.get() + 1;
        self.ticket.set(ticket);
        let completion = Delivery {
            inbox: self.inbox.clone(),
            source: self.source_revision,
            query: self.generation,
            ticket,
            kind: Kind::Connect,
        };
        let request = remote
            .connect(self.musikcore.core(), move |result| {
                completion
                    .finish(result.map(|_| Payload::Connected).map_err(|error| error.to_string()));
            })
            .map_err(|error| error.to_string())?;
        self.requests.insert(ticket, (request, Kind::Connect));
        self.remote = Some(remote);
        self.connecting = true;
        self.report(format!("Connecting to {}…", settings.host), false, false);
        Ok(())
    }
    pub fn disconnect(&mut self) -> Result<()> {
        let was_remote = self.using_remote;
        if was_remote {
            self.select(false)?;
        }
        self.source_revision += 1;
        self.connecting = false;
        for (_, (id, _)) in std::mem::take(&mut self.requests) {
            let _ = id.cancel();
        }
        self.remote_library = None;
        self.remote = None;
        /* a failed connection must still leave a usable local browser. */
        self.refresh()?;
        self.refresh_lists()?;
        self.art_track = (None, String::new(), String::new());
        self.update_cover()
    }
    pub fn dispatch(&mut self, ui: &egui::Context) -> Result<()> {
        self.musikcore.dispatch()?;
        let mut notifications = Vec::new();
        for event in self.events.take_events() {
            notifications.push(match event {
                ::musikcore::ContextEvent::LibraryChanged {
                    ..
                } => Event::Library,
                ::musikcore::ContextEvent::PlaylistChanged {
                    ..
                } => Event::Playlists,
                ::musikcore::ContextEvent::EqualizerChanged => Event::Playback,
            });
        }
        if !self.playback.borrow().take_events().is_empty() {
            notifications.push(Event::Playback);
        }
        if self.playback.borrow().take_queue_changed() {
            notifications.push(Event::Queue);
        }
        notifications.extend(self.indexer.take_events().into_iter().map(Event::Index));
        self.inbox.borrow_mut().extend(notifications);

        while let Some(ready) = self.cache.poll() {
            if ready.epoch != self.art_revision || ready.cover != self.cover_id {
                continue;
            }
            if let Some(image) = ready.image {
                #[cfg(feature = "checks")]
                {
                    self.artwork_cached = ready.cached;
                }
                self.cover_pending = false;
                self.artwork = Some(ui.load_texture(
                    format!("cover-{}-{}", ready.epoch, ready.cover),
                    image,
                    egui::TextureOptions::LINEAR,
                ));
            } else if ready.cached {
                self.fetch_cover(ready.cover, ready.epoch)?;
            } else {
                self.cover_pending = false;
            }
        }
        let events = std::mem::take(&mut *self.inbox.borrow_mut());
        let mut playback = false;
        let mut queue = false;
        let mut playlists = false;
        let mut library_changed = false;
        for event in events {
            match event {
                Event::Playback => playback = true,
                Event::Library | Event::Remote => library_changed = true,
                Event::Queue => queue = true,
                Event::Playlists => playlists = true,
                Event::Index(event) => {
                    let count = match event {
                        ::musikcore::IndexerEvent::Started(n)
                        | ::musikcore::IndexerEvent::Progress(n)
                        | ::musikcore::IndexerEvent::Finished(n)
                        | ::musikcore::IndexerEvent::Cancelled(n)
                        | ::musikcore::IndexerEvent::Unknown(_, n) => n,
                    };
                    self.index_updates = count;
                    self.refresh_index()?;
                    if matches!(event, ::musikcore::IndexerEvent::Started(_)) {
                        self.saw_index_progress = false;
                    } else {
                        self.dirty_rows.extend(self.rows.values().map(|row| row.id));
                        self.index_dirty = true;
                        if !self.saw_index_progress
                            || matches!(event, ::musikcore::IndexerEvent::Finished(_))
                            || matches!(event, ::musikcore::IndexerEvent::Cancelled(_))
                        {
                            self.next_index_refresh = Instant::now();
                            self.saw_index_progress = true;
                        }
                    }
                }
                Event::Completion(c) => {
                    if self.requests.remove(&c.ticket).is_none() {
                        continue;
                    }
                    if c.source != self.source_revision {
                        continue;
                    }
                    if matches!(c.kind, Kind::Search(_) | Kind::Facet(_) | Kind::Page(_))
                        && c.query != self.generation
                    {
                        continue;
                    }
                    let payload = match c.result {
                        Ok(payload) => payload,
                        Err(error) => {
                            match c.kind {
                                Kind::Page(offset) => {
                                    self.pending_pages.remove(&offset);
                                    self.failed_pages.insert(offset);
                                }
                                Kind::Search(_) => {
                                    self.cancel_query();
                                    self.searching = false;
                                }
                                Kind::Connect => self.connecting = false,
                                Kind::Thumbnail(_, epoch) if epoch == self.art_revision => {
                                    self.cover_pending = false
                                }
                                _ => {}
                            }
                            if !matches!(c.kind, Kind::Thumbnail(..) | Kind::Albums(_)) {
                                /* native completion errors identify the action;
                                adding another prefix hides the useful failure detail. */
                                self.report(error, true, false);
                            }
                            continue;
                        }
                    };
                    match (c.kind, payload) {
                        (Kind::Search(part), Payload::Tracks(tracks)) => {
                            if let Some(slot) = self.query_parts.get_mut(&part) {
                                *slot = Some(tracks.ids().collect());
                                self.finish_search()?;
                            }
                        }
                        (Kind::Facet(i), Payload::Choices(choices)) => {
                            self.facets[i].replace(choices)
                        }
                        (Kind::Playlists, Payload::Playlists(choices)) => {
                            if c.ticket != self.playlist_ticket {
                                continue;
                            }
                            self.playlists = choices;
                            if let View::Playlist(id) = self.page
                                && !self.playlists.iter().any(|p| p.id.as_raw() == id)
                            {
                                self.navigate(View::Library)?;
                            }
                        }
                        (Kind::Page(offset), Payload::Rows(page)) => {
                            if self.pending_pages.remove(&offset) != Some(c.ticket) {
                                continue;
                            }
                            for (i, row) in page.rows().enumerate() {
                                let text = |field| {
                                    row.get(field)
                                        .map(|s| s.unwrap_or_default().to_owned())
                                        .map_err(|e| e.to_string())
                                };
                                let value = Row {
                                    id: row.id(),
                                    title: text(0)?,
                                    artist: text(1)?,
                                    album: text(2)?,
                                    duration: text(3)?.parse().unwrap_or(0.0),
                                    genre: String::new(),
                                };
                                self.dirty_rows.remove(&value.id);
                                self.rows.insert(offset + i, value);
                            }
                        }
                        (Kind::Write(message), Payload::Written) => {
                            if !message.is_empty() {
                                self.report(message, false, true);
                            }
                            playlists = true;
                        }
                        (Kind::Connect, Payload::Connected) => {
                            self.connecting = false;
                            self.remote_library = Some(
                                self.remote
                                    .as_ref()
                                    .ok_or("Remote session closed")?
                                    .library()
                                    .map_err(|error| error.to_string())?,
                            );
                            self.select(true)?;
                            self.connected_successfully = true;
                        }
                        (Kind::Albums(epoch), Payload::Albums(albums)) => {
                            if epoch != self.art_revision {
                                continue;
                            }
                            self.albums = albums;
                            self.request_cover(ui)?;
                        }
                        (Kind::Thumbnail(id, epoch), Payload::Image(bytes)) => {
                            if id != self.cover_id || epoch != self.art_revision {
                                continue;
                            }
                            if let Some(key) = &self.artwork_key {
                                self.cache.store(key, epoch, id, bytes, ui);
                            } else {
                                self.cache.store(
                                    &format!("uncached:{epoch}:{id}"),
                                    epoch,
                                    id,
                                    bytes,
                                    ui,
                                );
                            }
                        }
                        (
                            Kind::VerifyEdit {
                                playlist,
                                expected,
                                updated,
                                message,
                            },
                            Payload::Tracks(tracks),
                        ) => {
                            if !tracks.ids().eq(expected.iter().copied()) {
                                self.report(
                                    "The playlist changed. Try the action again.",
                                    true,
                                    false,
                                );
                                self.refresh()?;
                            } else {
                                self.replace_playlist_tracks(playlist, &updated, &message)?;
                            }
                        }
                        _ => {}
                    }
                }
            }
        }
        if playback {
            self.update_player();
            self.update_cover()?;
        }
        if queue && self.page == View::Queue {
            self.cancel_query();
            self.refresh_queue()?;
        }
        if playlists {
            self.refresh_playlists()?;
            if matches!(self.page, View::Playlist(_)) {
                self.refresh()?;
            }
        }
        if library_changed && self.using_remote && !self.has_remote() {
            self.disconnect()?;
            self.report("The remote connection ended.", true, false);
        }
        let now = Instant::now();
        if self.index_dirty && !self.using_remote && now >= self.next_index_refresh {
            self.index_dirty = false;
            self.next_index_refresh = now + Duration::from_secs(3);
            self.refresh_lists()?;
            if self.page == View::Library {
                self.refresh()?;
            }
        }
        if self.index_dirty {
            ui.request_repaint_after(self.next_index_refresh.saturating_duration_since(now));
        }
        if self.notice.as_ref().and_then(|n| n.expires).is_some_and(|expiry| now >= expiry) {
            self.notice = None;
        }
        if let Some(expiry) = self.notice.as_ref().and_then(|n| n.expires) {
            ui.request_repaint_after(expiry.saturating_duration_since(now));
        }
        Ok(())
    }
    #[cfg(feature = "checks")]
    pub fn artwork_check_state(&self) -> (i64, bool, bool) {
        (self.cover_id, self.cover_pending, self.artwork_cached)
    }
    pub fn facets_loading(&self) -> bool {
        self.requests.values().any(|(_, kind)| matches!(kind, Kind::Facet(_)))
    }
    pub fn count(&self) -> usize {
        self.ids.len()
    }
    pub fn ids(&self) -> &[i64] {
        &self.ids
    }
    fn selected_key(&self) -> String {
        if self.using_remote {
            self.remote_key.clone()
        } else {
            format!(
                "local:{}",
                std::env::var("XDG_CONFIG_HOME").unwrap_or_else(|_| "default".into())
            )
        }
    }
    pub fn playing_in_view(&self) -> bool {
        self.page == View::Queue
            || self.playback_key.as_ref().is_some_and(|key| *key == self.selected_key())
    }
    pub fn source_revision(&self) -> u64 {
        self.source_revision
    }
    pub fn row(&self, index: usize) -> Option<&Row> {
        self.rows.get(&index)
    }
    pub fn failed(&self, index: usize) -> bool {
        self.failed_pages.contains(&(index / self.page_size() * self.page_size()))
    }
    fn page_size(&self) -> usize {
        if self.using_remote {
            48
        } else {
            128
        }
    }
    pub fn viewport(&mut self, rows: Range<usize>, ui: &egui::Context) {
        let now = Instant::now();
        self.viewport.update(rows.clone(), now);
        if rows.is_empty() {
            return;
        }
        let size = self.page_size();
        let start = rows.start / size;
        let end = (rows.end - 1) / size;
        /* seven pages bound metadata without throwing away overlap on resize. */
        let keep = start.saturating_sub(3) * size..(end + 4) * size;
        self.rows.retain(|row, _| keep.contains(row));
        let delay = self.viewport.remaining(self.using_remote, now);
        if !delay.is_zero() {
            ui.request_repaint_after(delay);
            return;
        }
        for page in start..=end {
            if self.pending_pages.len() >= 2 {
                break;
            }
            let offset = page * size;
            let limit = size.min(self.count().saturating_sub(offset));
            if self.failed_pages.contains(&offset)
                || self.pending_pages.contains_key(&offset)
                || (offset..offset + limit).all(|row| {
                    self.rows.get(&row).is_some_and(|r| !self.dirty_rows.contains(&r.id))
                })
            {
                continue;
            }
            if let Err(error) = self.read_page(offset) {
                self.failed_pages.insert(offset);
                self.report(error, true, false);
            }
        }
    }
    fn read_page(&mut self, offset: usize) -> Result<()> {
        if self.tracks.is_none() {
            return Ok(());
        }
        let ticket = self.request(
            Kind::Page(offset),
            |c, done| {
                c.tracks.as_ref().expect("track selection").read(
                    c.core(),
                    ::musikcore::TrackRange {
                        offset,
                        limit: c.page_size(),
                        fields: &[
                            track_fields::TITLE,
                            track_fields::ARTIST,
                            track_fields::ALBUM,
                            track_fields::DURATION,
                        ],
                    },
                    done,
                )
            },
            Payload::Rows,
        )?;
        self.pending_pages.insert(offset, ticket);
        Ok(())
    }

    pub fn play(&mut self, row: usize, expected: i64) -> Result<()> {
        if self.ids.get(row).copied() != Some(expected) {
            return Err("The track list changed. Select the track again.".into());
        }
        if self.page == View::Queue {
            let queue = self.queue()?;
            self.validate_queue(&queue)?;
            self.playback.borrow_mut().play_row(&queue, row).map_err(|e| e.to_string())?;
        } else {
            self.playback
                .borrow_mut()
                .play(self.tracks.as_ref().ok_or("No track result")?, row)
                .map_err(|e| e.to_string())?;
        }
        self.playback_key = Some(self.selected_key());
        Ok(())
    }

    fn validate_queue(&self, queue: &Queue) -> Result<()> {
        if queue.ids() != self.ids {
            return Err("The queue changed. Try the action again.".into());
        }
        Ok(())
    }

    pub fn play_next(&mut self, row: usize) -> Result<()> {
        let track =
            self.tracks.as_ref().ok_or("No track result")?.track(row).map_err(|e| e.to_string())?;
        self.playback
            .borrow_mut()
            .use_track(&track, ::musikcore::TrackAction::PlayNext)
            .map_err(|e| e.to_string())?;
        self.playback_key = Some(self.selected_key());
        Ok(())
    }

    pub fn reorder(&mut self, from: usize, to: usize) -> Result<()> {
        if from >= self.count() || to >= self.count() || from == to {
            return Ok(());
        }
        match self.page {
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                self.playback.borrow_mut().move_row(&queue, from, to).map_err(|e| e.to_string())?;
                self.cancel_query();
                self.refresh_queue()
            }
            View::Playlist(id) => {
                let mut ids = self.ids.clone();
                model::move_row(&mut ids, from, to);
                self.edit_playlist(id, ids, "")
            }
            _ => Err("Only queues and playlists can be reordered.".into()),
        }
    }
    pub fn writing(&self) -> bool {
        self.requests
            .values()
            .any(|(_, kind)| matches!(kind, Kind::Write(_) | Kind::VerifyEdit { .. }))
    }
    pub fn playlist_name(&self, id: i64) -> String {
        self.playlists
            .iter()
            .find(|p| p.id.as_raw() == id)
            .map_or_else(|| "Playlist".into(), |p| p.name.clone())
    }
    fn playlist_id(&self, id: i64) -> Result<::musikcore::PlaylistId> {
        self.playlists
            .iter()
            .find(|playlist| playlist.id.as_raw() == id)
            .map(|playlist| playlist.id.clone())
            .ok_or_else(|| "This playlist is no longer in the selected catalog.".into())
    }

    fn track_ids_for_edit(&self, ids: &[i64]) -> Result<Vec<::musikcore::TrackId>> {
        ids.iter()
            .map(|&id| self.library().track_id_from_raw(id).map_err(|error| error.to_string()))
            .collect()
    }

    fn edit_playlist(&mut self, playlist: i64, updated: Vec<i64>, message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let kind = Kind::VerifyEdit {
            playlist,
            expected: self.ids.clone(),
            updated,
            message: message.into(),
        };
        let playlist = self.playlist_id(playlist)?;
        self.request(
            kind,
            |c, done| c.library().playlist(c.core(), &playlist, done),
            Payload::Tracks,
        )?;
        Ok(())
    }
    pub fn create_playlist(&mut self, name: &str, ids: &[i64], message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let tracks = self.track_ids_for_edit(ids)?;
        self.request(
            Kind::Write(message.into()),
            |c, done| c.library().create_playlist(c.core(), name, &tracks, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    fn replace_playlist_tracks(&mut self, playlist: i64, ids: &[i64], message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let playlist = self.playlist_id(playlist)?;
        let tracks = self.track_ids_for_edit(ids)?;
        self.request(
            Kind::Write(message.into()),
            |c, done| c.library().replace_playlist_tracks(c.core(), &playlist, &tracks, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    pub fn append(&mut self, playlist: i64, track: i64) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        self.append_to(playlist, track, true)
    }
    pub fn append_from_drop(&mut self, playlist: i64, track: i64) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        self.append_to(playlist, track, false)
    }
    fn append_to(&mut self, playlist: i64, track: i64, notify: bool) -> Result<()> {
        let message = if notify {
            format!("Added to {}.", self.playlist_name(playlist))
        } else {
            String::new()
        };
        let playlist = self.playlist_id(playlist)?;
        let tracks = self.track_ids_for_edit(&[track])?;
        self.request(
            Kind::Write(message),
            |c, done| c.library().append_playlist(c.core(), &playlist, &tracks, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    pub fn rename(&mut self, playlist: i64, name: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let playlist = self.playlist_id(playlist)?;
        self.request(
            Kind::Write("Playlist renamed.".into()),
            |c, done| c.library().rename_playlist(c.core(), &playlist, name, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    pub fn delete(&mut self, playlist: i64) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let playlist = self.playlist_id(playlist)?;
        self.request(
            Kind::Write("Playlist deleted.".into()),
            |c, done| c.library().delete_playlist(c.core(), &playlist, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    pub fn remove(&mut self, row: usize) -> Result<()> {
        match self.page {
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                self.playback.borrow_mut().remove_row(&queue, row).map_err(|e| e.to_string())
            }
            View::Playlist(id) => {
                let mut ids = self.ids.clone();
                if row < ids.len() {
                    ids.remove(row);
                }
                self.edit_playlist(id, ids, "Track removed.")
            }
            _ => Ok(()),
        }
    }
    pub fn control(&self, command: ::musikcore::PlaybackCommand) -> Result<()> {
        self.playback.borrow_mut().control(command).map_err(|e| e.to_string())
    }

    pub fn update_player(&mut self) {
        if let Ok(snapshot) = self.playback.borrow().snapshot() {
            self.snapshot = snapshot;
        }
        self.playing = self
            .playback
            .borrow()
            .current_metadata()
            .ok()
            .and_then(|page| {
                let row = page.row(0)?;
                let text = |key| row.get_named(key).ok().flatten().unwrap_or_default().to_owned();
                Some(Row {
                    id: row.id(),
                    title: text(track_fields::TITLE),
                    artist: text(track_fields::ARTIST),
                    album: text(track_fields::ALBUM),
                    duration: text(track_fields::DURATION).parse().unwrap_or(0.0),
                    genre: text(track_fields::GENRE),
                })
            })
            .unwrap_or_default();
    }

    fn update_cover(&mut self) -> Result<()> {
        let identity =
            (self.playback_key.clone(), self.playing.album.clone(), self.playing.artist.clone());
        if identity == self.art_track {
            return Ok(());
        }
        self.art_track = identity;
        self.art_revision += 1;
        self.cover_id = 0;
        self.cover_pending = false;
        self.artwork = None;
        self.albums.clear();
        self.art_library = None;
        if self.playing.id == 0 {
            return Ok(());
        }
        /* artwork follows the playing track's catalog, even while browsing
        another source. IDs must never cross catalog generations. */
        let Some(library) =
            self.playback.borrow().current_track().ok().and_then(|track| track.library().ok())
        else {
            return Ok(());
        };
        self.art_library = Some(library);
        let epoch = self.art_revision;
        self.request(
            Kind::Albums(epoch),
            |c, done| c.art_library.as_ref().expect("artwork catalog").albums(c.core(), "", done),
            |albums| {
                Payload::Albums(
                    albums
                        .into_iter()
                        .map(|a| Album {
                            name: a.title,
                            artist: a.artist,
                            cover: a.thumbnail_id,
                        })
                        .collect(),
                )
            },
        )?;
        Ok(())
    }
    fn request_cover(&mut self, ui: &egui::Context) -> Result<()> {
        let exact = self.albums.iter().find(|a| {
            a.cover > 0 && a.name == self.playing.album && a.artist == self.playing.artist
        });
        let album_matches: Vec<_> = self
            .albums
            .iter()
            .filter(|a| a.cover > 0 && a.name == self.playing.album)
            .take(2)
            .collect();
        let chosen = exact.or_else(|| {
            if album_matches.len() == 1 {
                Some(album_matches[0])
            } else {
                None
            }
        });
        let Some(id) = chosen.map(|a| a.cover) else {
            return Ok(());
        };
        self.cover_id = id;
        let source = self.playback_key.as_deref();
        let key = source.map(|source| {
            format!(
                "{}:{}:{}:{}:{}:{}:{}",
                source.len(),
                source,
                id,
                self.playing.album.len(),
                self.playing.album,
                self.playing.artist.len(),
                self.playing.artist
            )
        });
        self.artwork_key = key;
        if let Some(key) = &self.artwork_key {
            self.cache.read(key, self.art_revision, id, ui);
        } else {
            self.fetch_cover(id, self.art_revision)?;
        }
        self.cover_pending = true;
        Ok(())
    }
    fn fetch_cover(&mut self, id: i64, epoch: u64) -> Result<()> {
        self.request(
            Kind::Thumbnail(id, epoch),
            |c, done| {
                c.art_library.as_ref().expect("artwork catalog").thumbnail(c.core(), id, done)
            },
            Payload::Image,
        )?;
        Ok(())
    }

    pub fn refresh_index(&mut self) -> Result<()> {
        self.index_state = self.indexer.state().map_err(|e| e.to_string())?;
        self.paths = self.indexer.paths().map_err(|e| e.to_string())?;
        Ok(())
    }

    pub fn index_path(&mut self, path: &str, add: bool) -> Result<()> {
        if add {
            self.indexer.add_path(path)
        } else {
            self.indexer.remove_path(path)
        }
        .map_err(|e| e.to_string())?;
        self.refresh_index()?;
        self.scan()
    }

    pub fn cancel_scan(&mut self) -> Result<()> {
        self.indexer.cancel().map_err(|e| e.to_string())?;
        self.refresh_index()
    }

    pub fn scan(&mut self) -> Result<()> {
        self.indexer.schedule(::musikcore::Scan::Local).map_err(|e| e.to_string())?;
        self.refresh_index()
    }
}
impl Drop for Catalog {
    fn drop(&mut self) {
        let _ = self.core().visualizers().set_spectrum_enabled(false);
        self.remote_library = None;
        self.remote = None;
        /* shutdown settles callbacks while the presentation inbox is alive. */
        if let Err(error) = self.musikcore.close() {
            eprintln!("{error}");
        }
    }
}

#[cfg(feature = "checks")]
#[path = "../tests/integration/adapter.rs"]
pub(crate) mod adapter_checks;
