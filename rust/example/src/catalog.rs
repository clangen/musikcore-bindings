/* the SDK adapter owns every native handle on the UI thread. completions copy
callback-scoped values into an inbox; rendering never waits for database/network I/O. */
use crate::{
    engine::{Engine, Result, Wake, ffi::*, require, view},
    model::{self, Choice, Facet, Page as View, Row, Viewport},
};
use eframe::egui;
use std::{
    cell::{Cell, RefCell},
    collections::{BTreeMap, HashMap, HashSet},
    ffi::c_void,
    mem::size_of,
    ops::Range,
    path::Path,
    ptr,
    rc::Rc,
    time::{Duration, Instant},
};

pub struct Tracks(pub *mut mc_track_result);
impl Tracks {
    pub fn ids(&self) -> Vec<i64> {
        (0..unsafe { mc_track_result_get_count(self.0) })
            .map(|i| unsafe { mc_track_result_get_id(self.0, i) })
            .collect()
    }
}
impl Drop for Tracks {
    fn drop(&mut self) {
        unsafe { mc_track_result_destroy(&mut self.0) };
    }
}
struct TrackPage(*mut mc_track_page);
impl Drop for TrackPage {
    fn drop(&mut self) {
        unsafe { mc_track_page_destroy(&mut self.0) };
    }
}
struct Queue(*mut mc_play_queue);
impl Drop for Queue {
    fn drop(&mut self) {
        unsafe { mc_play_queue_destroy(&mut self.0) };
    }
}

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
        name: String,
        expected: Vec<i64>,
        updated: Vec<i64>,
        message: String,
    },
}
enum Payload {
    Tracks(Tracks),
    Choices(Vec<Choice>),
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
    Index(u32, i32),
}
type Inbox = Rc<RefCell<Vec<Event>>>;
struct Request {
    inbox: Inbox,
    source: u64,
    query: u64,
    ticket: u64,
    kind: Kind,
}
impl Request {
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

/* views expire at callback return; empty values may legally have null data. */
pub unsafe fn copy(value: mc_string_view) -> String {
    if value.data.is_null() || value.length == 0 {
        String::new()
    } else {
        String::from_utf8_lossy(unsafe {
            std::slice::from_raw_parts(value.data.cast(), value.length)
        })
        .into_owned()
    }
}
fn outcome(status: mc_result, error: *const mc_error) -> Result<()> {
    if status == MC_OK as mc_result {
        return Ok(());
    }
    if !error.is_null() {
        let message = unsafe { copy(mc_error_get_message(error)) };
        if !message.is_empty() {
            return Err(message);
        }
    }
    Err(format!("musikcore status {status}"))
}
unsafe extern "C" fn tracks_done(
    status: mc_result,
    tracks: *mut mc_track_result,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    let tracks = Tracks(tracks);
    request.finish(outcome(status, error).map(|()| Payload::Tracks(tracks)));
}
unsafe extern "C" fn page_done(
    status: mc_result,
    page: *mut mc_track_page,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    let page = TrackPage(page);
    request.finish(outcome(status, error).map(|()| Payload::Rows(page)));
}
unsafe extern "C" fn categories_done(
    status: mc_result,
    entries: *const mc_category_entry,
    count: usize,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    let result = outcome(status, error).map(|()| {
        Payload::Choices(if count == 0 {
            Vec::new()
        } else {
            unsafe { std::slice::from_raw_parts(entries, count) }
                .iter()
                .map(|e| Choice {
                    id: e.id,
                    name: unsafe { copy(e.value) },
                })
                .collect()
        })
    });
    request.finish(result);
}
unsafe extern "C" fn playlists_done(
    status: mc_result,
    entries: *const mc_playlist_entry,
    count: usize,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    let result = outcome(status, error).map(|()| {
        Payload::Choices(if count == 0 {
            Vec::new()
        } else {
            unsafe { std::slice::from_raw_parts(entries, count) }
                .iter()
                .map(|e| Choice {
                    id: e.id,
                    name: unsafe { copy(e.name) },
                })
                .collect()
        })
    });
    request.finish(result);
}
#[derive(Clone)]
struct Album {
    name: String,
    artist: String,
    cover: i64,
}
unsafe extern "C" fn albums_done(
    status: mc_result,
    entries: *const mc_album_entry,
    count: usize,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    request.finish(outcome(status, error).map(|()| {
        Payload::Albums(if count == 0 {
            Vec::new()
        } else {
            unsafe { std::slice::from_raw_parts(entries, count) }
                .iter()
                .map(|e| Album {
                    name: unsafe { copy(e.title) },
                    artist: unsafe { copy(e.artist) },
                    cover: e.thumbnail_id,
                })
                .collect()
        })
    }));
}
unsafe extern "C" fn thumbnail_done(
    status: mc_result,
    image: mc_byte_view,
    error: *const mc_error,
    data: *mut c_void,
) {
    let request = unsafe { Box::from_raw(data.cast::<Request>()) };
    request.finish(outcome(status, error).map(|()| {
        Payload::Image(if image.length == 0 {
            Vec::new()
        } else {
            unsafe { std::slice::from_raw_parts(image.data, image.length) }.to_vec()
        })
    }));
}
unsafe extern "C" fn written(status: mc_result, _: i64, error: *const mc_error, data: *mut c_void) {
    unsafe { Box::from_raw(data.cast::<Request>()) }
        .finish(outcome(status, error).map(|()| Payload::Written));
}
unsafe extern "C" fn connected(
    status: mc_result,
    _: u32,
    error: *const mc_error,
    data: *mut c_void,
) {
    unsafe { Box::from_raw(data.cast::<Request>()) }
        .finish(outcome(status, error).map(|()| Payload::Connected));
}
unsafe extern "C" fn playback_changed(data: *mut c_void, _: mc_playback_event) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Playback);
}
unsafe extern "C" fn library_changed(data: *mut c_void, _: bool) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Library);
}
/* the session can change while Local is selected; dispatch still wakes the UI. */
unsafe extern "C" fn remote_changed(data: *mut c_void, _: u32) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Remote);
}
unsafe extern "C" fn queue_changed(data: *mut c_void) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Queue);
}
unsafe extern "C" fn playlists_changed(data: *mut c_void, _: u32, _: i64) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Playlists);
}
unsafe extern "C" fn indexed(data: *mut c_void, event: u32, updates: i32) {
    unsafe { &*data.cast::<RefCell<Vec<Event>>>() }
        .borrow_mut()
        .push(Event::Index(event, updates));
}
unsafe extern "C" fn read_paths(data: *mut c_void, paths: *const mc_string_view, count: usize) {
    if count != 0 {
        unsafe { &mut *data.cast::<Vec<String>>() }.extend(
            unsafe { std::slice::from_raw_parts(paths, count) }
                .iter()
                .map(|v| unsafe { copy(*v) }),
        );
    }
}

pub struct Notice {
    pub text: String,
    pub error: bool,
    pub expires: Option<Instant>,
}

/* owns one managed runtime. raw handles never leave the adapter, and callbacks
only run during dispatch on the thread that created it. */
pub struct Catalog {
    engine: Engine,
    inbox: Inbox,
    local: *mut mc_library,
    remote: *mut mc_remote_session,
    remote_library: *mut mc_library,
    playback: *mut mc_playback,
    source_revision: u64,
    generation: u64,
    ticket: Cell<u64>,
    requests: BTreeMap<u64, (mc_request_id, Kind)>,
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
    art_library: *mut mc_library,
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
    pub playlists: Vec<Choice>,
    pub filter: String,
    pub order: u32,
    pub descending: bool,
    pub using_remote: bool,
    pub connecting: bool,
    pub searching: bool,
    pub notice: Option<Notice>,
    pub paths: Vec<String>,
    pub index_state: u32,
    pub index_updates: i32,
    index_dirty: bool,
    next_index_refresh: Instant,
    pub playing: Row,
    pub snapshot: mc_playback_snapshot,
    pub revision: u64,
    pub source_changed: bool,
    pub connected_successfully: bool,
}
impl Catalog {
    pub fn new(plugins: &Path, wake: Wake) -> Result<Self> {
        let mut c = Self {
            engine: Engine::catalog(plugins, wake)?,
            inbox: Rc::default(),
            local: ptr::null_mut(),
            remote: ptr::null_mut(),
            remote_library: ptr::null_mut(),
            playback: ptr::null_mut(),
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
            art_library: ptr::null_mut(),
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
            order: MC_TRACK_SEARCH_ALBUM,
            descending: false,
            using_remote: false,
            connecting: false,
            searching: false,
            notice: None,
            paths: Vec::new(),
            index_state: MC_INDEXER_IDLE,
            index_updates: 0,
            index_dirty: false,
            next_index_refresh: Instant::now(),
            playing: Row::default(),
            snapshot: mc_playback_snapshot {
                struct_size: size_of::<mc_playback_snapshot>() as u32,
                ..Default::default()
            },
            revision: 0,
            source_changed: false,
            connected_successfully: false,
        };
        let ctx = c.engine.context();
        let data = Rc::as_ptr(&c.inbox).cast_mut().cast();
        unsafe {
            require("Open library", mc_context_get_library(ctx, &mut c.local))?;
            require(
                "Open playback",
                mc_context_get_playback(ctx, &mut c.playback),
            )?;
            require(
                "Watch playback",
                mc_playback_set_changed_callback(
                    c.playback,
                    Some(playback_changed),
                    data,
                    ptr::null(),
                    0,
                ),
            )?;
            require(
                "Watch library",
                mc_context_set_library_changed_callback(ctx, Some(library_changed), data),
            )?;
            require(
                "Watch queue",
                mc_playback_set_queue_changed_callback(c.playback, Some(queue_changed), data),
            )?;
            require(
                "Watch playlists",
                mc_context_set_playlist_changed_callback(ctx, Some(playlists_changed), data),
            )?;
            require(
                "Watch indexer",
                mc_indexer_set_callback(ctx, Some(indexed), data),
            )?;
            require("Capture spectrum", mc_visualizer_set_spectrum_enabled(true))?;
        }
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
    fn library(&self) -> *mut mc_library {
        if self.using_remote {
            self.remote_library
        } else {
            self.local
        }
    }
    fn request(
        &mut self,
        kind: Kind,
        submit: impl FnOnce(*mut c_void, &mut mc_request_id) -> mc_result,
    ) -> Result<u64> {
        let ticket = self.ticket.get() + 1;
        self.ticket.set(ticket);
        let data = Box::into_raw(Box::new(Request {
            inbox: self.inbox.clone(),
            source: self.source_revision,
            query: self.generation,
            ticket,
            kind: kind.clone(),
        }));
        let mut id = 0;
        let status = submit(data.cast(), &mut id);
        if let Err(error) = outcome(status, ptr::null()) {
            drop(unsafe { Box::from_raw(data) });
            return Err(error);
        }
        self.requests.insert(ticket, (id, kind));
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
                unsafe { mc_request_cancel(self.engine.context(), id) };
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
        let position = self
            .facet_order
            .iter()
            .position(|i| *i == field)
            .unwrap_or(self.facet_order.len());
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
        self.facet_order
            .retain(|i| self.facets[*i].selected.is_some());
        for i in 0..self.facets.len() {
            if self.facets[i].selected.is_some() && !self.facet_order.contains(&i) {
                self.facet_order.push(i);
            }
        }
        self.cancel_query();
        let ctx = self.engine.context();
        let library = self.library();
        match self.page {
            View::Queue => {
                self.searching = false;
                self.refresh_queue()?;
            }
            View::Playlist(id) => {
                self.searching = true;
                self.query_parts.insert(0, None);
                self.request(Kind::Search(0), |data, request| unsafe {
                    mc_library_open_playlist_async(
                        ctx,
                        library,
                        id,
                        Some(tracks_done),
                        data,
                        request,
                    )
                })?;
            }
            View::Library => {
                self.searching = true;
                let text = self.filter.trim().to_owned();
                let search = mc_track_search {
                    struct_size: size_of::<mc_track_search>() as u32,
                    text: view(&text),
                    mode: MC_TRACK_SEARCH_SUBSTRING,
                    order: self.order,
                };
                self.query_parts.insert(0, None);
                self.request(Kind::Search(0), |data, request| unsafe {
                    mc_library_open_track_search_async(
                        ctx,
                        library,
                        &search,
                        Some(tracks_done),
                        data,
                        request,
                    )
                })?;
                for i in 0..3 {
                    if let Some(choice) = &self.facets[i].selected {
                        let id = choice.id;
                        let field = ["genre", "artist", "album"][i];
                        let order = self.order;
                        self.query_parts.insert(i + 1, None);
                        self.request(Kind::Search(i + 1), |data, request| unsafe {
                            mc_library_open_category_async(
                                ctx,
                                library,
                                view(field),
                                id,
                                order,
                                Some(tracks_done),
                                data,
                                request,
                            )
                        })?;
                    }
                    let selections: Vec<_> = self
                        .facet_predecessors(i)
                        .iter()
                        .filter_map(|j| {
                            self.facets[*j]
                                .selected
                                .as_ref()
                                .map(|choice| mc_facet_selection {
                                    field: *j as u32 + 1,
                                    id: choice.id,
                                })
                        })
                        .collect();
                    self.request(Kind::Facet(i), |data, request| unsafe {
                        mc_library_list_facets_async(
                            ctx,
                            library,
                            i as u32 + 1,
                            view(&text),
                            selections.as_ptr(),
                            selections.len(),
                            Some(categories_done),
                            data,
                            request,
                        )
                    })?;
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
        let mut tracks = Tracks(ptr::null_mut());
        require("Build ordered result", unsafe {
            mc_library_make_track_result(self.library(), ids.as_ptr(), ids.len(), &mut tracks.0)
        })?;
        Ok(tracks)
    }
    fn adopt(&mut self, tracks: Tracks) {
        let ids = tracks.ids();
        for (_, ticket) in std::mem::take(&mut self.pending_pages) {
            if let Some((id, _)) = self.requests.remove(&ticket) {
                unsafe { mc_request_cancel(self.engine.context(), id) };
            }
        }
        if ids != self.ids {
            /* carry metadata by identity across a reorder; positional caches cannot
            be reused directly because duplicates and moved rows have new indices. */
            let cache: HashMap<_, _> = self
                .rows
                .values()
                .map(|row| (row.id, row.clone()))
                .collect();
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
        let ctx = self.engine.context();
        let library = self.library();
        self.playlist_ticket = self.request(Kind::Playlists, |data, request| unsafe {
            mc_library_list_playlists_async(ctx, library, Some(playlists_done), data, request)
        })?;
        Ok(())
    }
    fn queue(&self) -> Result<Queue> {
        let mut queue = Queue(ptr::null_mut());
        require("Read queue", unsafe {
            mc_playback_get_queue(self.playback, &mut queue.0)
        })?;
        Ok(queue)
    }
    fn refresh_queue(&mut self) -> Result<()> {
        let queue = self.queue()?;
        let mut tracks = Tracks(ptr::null_mut());
        let status = unsafe { mc_play_queue_get_tracks(queue.0, &mut tracks.0) };
        if status == MC_ERROR_NOT_FOUND as mc_result {
            self.ids.clear();
            self.rows.clear();
            self.tracks = None;
            return Ok(());
        }
        require("Read queue tracks", status)?;
        self.adopt(tracks);
        Ok(())
    }
    pub fn select(&mut self, remote: bool) -> Result<()> {
        if remote && self.remote_library.is_null() {
            return Err("Connect to a remote library first.".into());
        }
        let library = if remote {
            self.remote_library
        } else {
            self.local
        };
        require("Select library", unsafe {
            mc_context_set_library(self.engine.context(), library)
        })?;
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
        !self.remote_library.is_null()
            && unsafe { mc_remote_session_state(self.remote) } == MC_REMOTE_CONNECTED
    }
    pub fn connect(&mut self, settings: &crate::settings::Server) -> Result<()> {
        self.disconnect()?;
        self.remote_key = format!(
            "remote:{}:{}",
            settings.identity(),
            settings.allow_untrusted
        );
        let options = mc_remote_options {
            struct_size: size_of::<mc_remote_options>() as u32,
            host: view(settings.host.trim()),
            password: view(&settings.password),
            websocket_port: settings.metadata_port,
            http_port: settings.audio_port,
            websocket_tls: settings.tls,
            http_tls: settings.tls,
            http_tls_allow_untrusted_certificate: u32::from(
                settings.tls && settings.allow_untrusted,
            ),
            max_pending_queries: 0,
        };
        require("Create remote session", unsafe {
            mc_remote_session_create(&options, &mut self.remote)
        })?;
        let ctx = self.engine.context();
        let remote = self.remote;
        require("Observe remote session", unsafe {
            mc_remote_session_set_callback(
                ctx,
                remote,
                Some(remote_changed),
                Rc::as_ptr(&self.inbox).cast_mut().cast(),
            )
        })?;
        self.request(Kind::Connect, |data, id| unsafe {
            mc_remote_session_connect_async(ctx, remote, Some(connected), data, id)
        })?;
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
            unsafe { mc_request_cancel(self.engine.context(), id) };
        }
        unsafe {
            mc_library_destroy(&mut self.remote_library);
            mc_remote_session_destroy(&mut self.remote);
        }
        /* a failed connection must still leave a usable local browser. */
        self.refresh()?;
        self.refresh_lists()?;
        self.art_track = (None, String::new(), String::new());
        self.update_cover()
    }
    pub fn dispatch(&mut self, ui: &egui::Context) -> Result<()> {
        self.engine.dispatch()?;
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
                Event::Index(event, count) => {
                    self.index_updates = count;
                    self.refresh_index()?;
                    if event == MC_INDEXER_STARTED {
                        self.saw_index_progress = false;
                    } else {
                        self.dirty_rows.extend(self.rows.values().map(|row| row.id));
                        self.index_dirty = true;
                        if !self.saw_index_progress
                            || event == MC_INDEXER_FINISHED
                            || event == MC_INDEXER_CANCELLED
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
                                *slot = Some(tracks.ids());
                                self.finish_search()?;
                            }
                        }
                        (Kind::Facet(i), Payload::Choices(choices)) => {
                            self.facets[i].replace(choices)
                        }
                        (Kind::Playlists, Payload::Choices(choices)) => {
                            if c.ticket != self.playlist_ticket {
                                continue;
                            }
                            self.playlists = choices;
                            if let View::Playlist(id) = self.page
                                && !self.playlists.iter().any(|p| p.id == id)
                            {
                                self.navigate(View::Library)?;
                            }
                        }
                        (Kind::Page(offset), Payload::Rows(page)) => {
                            if self.pending_pages.remove(&offset) != Some(c.ticket) {
                                continue;
                            }
                            for i in 0..unsafe { mc_track_page_get_count(page.0) } {
                                let text = |field| unsafe {
                                    copy(mc_track_page_get_string(page.0, i, field))
                                };
                                let row = Row {
                                    id: unsafe { mc_track_page_get_id(page.0, i) },
                                    title: text(0),
                                    artist: text(1),
                                    album: text(2),
                                    duration: text(3).parse().unwrap_or(0.0),
                                    genre: String::new(),
                                };
                                self.dirty_rows.remove(&row.id);
                                self.rows.insert(offset + i, row);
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
                            require("Open remote library", unsafe {
                                mc_remote_session_open_library(
                                    self.remote,
                                    &mut self.remote_library,
                                )
                            })?;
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
                                name,
                                expected,
                                updated,
                                message,
                            },
                            Payload::Tracks(tracks),
                        ) => {
                            if tracks.ids() != expected {
                                self.report(
                                    "The playlist changed. Try the action again.",
                                    true,
                                    false,
                                );
                                self.refresh()?;
                            } else {
                                self.save_playlist(playlist, &name, &updated, &message)?;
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
        if self
            .notice
            .as_ref()
            .and_then(|n| n.expires)
            .is_some_and(|expiry| now >= expiry)
        {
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
        self.requests
            .values()
            .any(|(_, kind)| matches!(kind, Kind::Facet(_)))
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
            || self
                .playback_key
                .as_ref()
                .is_some_and(|key| *key == self.selected_key())
    }
    pub fn source_revision(&self) -> u64 {
        self.source_revision
    }
    pub fn row(&self, index: usize) -> Option<&Row> {
        self.rows.get(&index)
    }
    pub fn failed(&self, index: usize) -> bool {
        self.failed_pages
            .contains(&(index / self.page_size() * self.page_size()))
    }
    fn page_size(&self) -> usize {
        if self.using_remote { 48 } else { 128 }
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
                    self.rows
                        .get(&row)
                        .is_some_and(|r| !self.dirty_rows.contains(&r.id))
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
        let Some(tracks) = &self.tracks else {
            return Ok(());
        };
        let tracks = tracks.0;
        let ctx = self.engine.context();
        let fields = [
            view("title"),
            view("artist"),
            view("album"),
            view("duration"),
        ];
        let range = mc_track_range {
            struct_size: size_of::<mc_track_range>() as u32,
            offset,
            limit: self.page_size(),
            fields: fields.as_ptr(),
            field_count: fields.len(),
        };
        let ticket = self.request(Kind::Page(offset), |data, request| unsafe {
            mc_track_result_read_async(ctx, tracks, &range, Some(page_done), data, request)
        })?;
        self.pending_pages.insert(offset, ticket);
        Ok(())
    }
    pub fn play(&mut self, row: usize, expected: i64) -> Result<()> {
        if self.ids.get(row).copied() != Some(expected) {
            return Err("The track list changed. Select the track again.".into());
        }
        let result = if self.page == View::Queue {
            let queue = self.queue()?;
            self.validate_queue(&queue)?;
            require("Play queue row", unsafe {
                mc_playback_play_queue_row(self.playback, queue.0, row)
            })
        } else {
            let tracks = self.tracks.as_ref().ok_or("No track result")?;
            require("Play track", unsafe {
                mc_playback_play_result(self.playback, tracks.0, row)
            })
        };
        result?;
        self.playback_key = Some(self.selected_key());
        Ok(())
    }
    fn validate_queue(&self, queue: &Queue) -> Result<()> {
        let mut count = 0;
        let ids = unsafe { mc_play_queue_get_ids(queue.0, &mut count) };
        let ids = if count == 0 {
            &[]
        } else {
            unsafe { std::slice::from_raw_parts(ids, count) }
        };
        if ids != self.ids {
            return Err("The queue changed. Try the action again.".into());
        }
        Ok(())
    }
    pub fn play_next(&mut self, row: usize) -> Result<()> {
        let mut track = ptr::null_mut();
        require("Read track identity", unsafe {
            mc_track_result_get_ref(
                self.tracks.as_ref().ok_or("No track result")?.0,
                row,
                &mut track,
            )
        })?;
        let status =
            unsafe { mc_playback_use_track(self.playback, track, MC_PLAYBACK_TRACK_PLAY_NEXT) };
        unsafe { mc_track_ref_destroy(&mut track) };
        require("Play next", status)?;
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
                require("Move queue track", unsafe {
                    mc_playback_queue_move(self.playback, queue.0, from, to)
                })?;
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
            .find(|p| p.id == id)
            .map_or_else(|| "Playlist".into(), |p| p.name.clone())
    }
    fn edit_playlist(&mut self, playlist: i64, updated: Vec<i64>, message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let ctx = self.engine.context();
        let library = self.library();
        let kind = Kind::VerifyEdit {
            playlist,
            name: self.playlist_name(playlist),
            expected: self.ids.clone(),
            updated,
            message: message.into(),
        };
        self.request(kind, |data, request| unsafe {
            mc_library_open_playlist_async(ctx, library, playlist, Some(tracks_done), data, request)
        })?;
        Ok(())
    }
    pub fn save_playlist(&mut self, id: i64, name: &str, ids: &[i64], message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let ctx = self.engine.context();
        let library = self.library();
        self.request(Kind::Write(message.into()), |data, request| unsafe {
            mc_library_save_playlist_async(
                ctx,
                library,
                id,
                view(name),
                ids.as_ptr(),
                ids.len(),
                Some(written),
                data,
                request,
            )
        })?;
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
        let ctx = self.engine.context();
        let library = self.library();
        let message = if notify {
            format!("Added to {}.", self.playlist_name(playlist))
        } else {
            String::new()
        };
        self.request(Kind::Write(message), |data, request| unsafe {
            mc_library_append_playlist_async(
                ctx,
                library,
                playlist,
                &track,
                1,
                Some(written),
                data,
                request,
            )
        })?;
        Ok(())
    }
    pub fn rename(&mut self, playlist: i64, name: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let ctx = self.engine.context();
        let library = self.library();
        self.request(
            Kind::Write("Playlist renamed.".into()),
            |data, request| unsafe {
                mc_library_rename_playlist_async(
                    ctx,
                    library,
                    playlist,
                    view(name),
                    Some(written),
                    data,
                    request,
                )
            },
        )?;
        Ok(())
    }
    pub fn delete(&mut self, playlist: i64) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let ctx = self.engine.context();
        let library = self.library();
        self.request(
            Kind::Write("Playlist deleted.".into()),
            |data, request| unsafe {
                mc_library_delete_playlist_async(
                    ctx,
                    library,
                    playlist,
                    Some(written),
                    data,
                    request,
                )
            },
        )?;
        Ok(())
    }
    pub fn remove(&mut self, row: usize) -> Result<()> {
        match self.page {
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                require("Remove queue row", unsafe {
                    mc_playback_queue_remove(self.playback, queue.0, row)
                })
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
    pub fn control(&self, command: u32, value: f64) -> Result<()> {
        require("Playback", unsafe {
            mc_playback_control(self.playback, command, value)
        })
    }
    pub fn update_player(&mut self) {
        unsafe { mc_playback_get_snapshot(self.playback, &mut self.snapshot) };
        let mut page = TrackPage(ptr::null_mut());
        if unsafe { mc_playback_get_current_track_metadata(self.playback, &mut page.0) }
            == MC_OK as mc_result
        {
            let text = |i| unsafe { copy(mc_track_page_get_string(page.0, 0, i)) };
            self.playing = Row {
                id: unsafe { mc_track_page_get_id(page.0, 0) },
                title: text(0),
                artist: text(1),
                album: text(2),
                duration: text(3).parse().unwrap_or(0.0),
                genre: text(4),
            };
        } else {
            self.playing = Row::default();
        }
    }
    fn update_cover(&mut self) -> Result<()> {
        let identity = (
            self.playback_key.clone(),
            self.playing.album.clone(),
            self.playing.artist.clone(),
        );
        if identity == self.art_track {
            return Ok(());
        }
        self.art_track = identity;
        self.art_revision += 1;
        self.cover_id = 0;
        self.cover_pending = false;
        self.artwork = None;
        self.albums.clear();
        unsafe { mc_library_destroy(&mut self.art_library) };
        if self.playing.id == 0 {
            return Ok(());
        }
        /* resolve artwork against the playing track's origin, which can differ
        from the library currently being browsed. never mix library-scoped IDs. */
        let mut track = ptr::null_mut();
        let status = unsafe { mc_playback_get_current_track(self.playback, &mut track) };
        if status != MC_OK as mc_result {
            return Ok(());
        }
        let status = unsafe { mc_track_ref_get_library(track, &mut self.art_library) };
        unsafe { mc_track_ref_destroy(&mut track) };
        if status != MC_OK as mc_result {
            return Ok(());
        }
        let ctx = self.engine.context();
        let library = self.art_library;
        let epoch = self.art_revision;
        self.request(Kind::Albums(epoch), |data, request| unsafe {
            mc_library_list_albums_async(ctx, library, view(""), Some(albums_done), data, request)
        })?;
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
        let ctx = self.engine.context();
        let library = self.art_library;
        self.request(Kind::Thumbnail(id, epoch), |data, request| unsafe {
            mc_library_read_thumbnail_async(ctx, library, id, Some(thumbnail_done), data, request)
        })?;
        Ok(())
    }
    pub fn refresh_index(&mut self) -> Result<()> {
        let ctx = self.engine.context();
        let mut paths: Vec<String> = Vec::new();
        require("Read indexer state", unsafe {
            mc_indexer_get_state(ctx, &mut self.index_state)
        })?;
        require("Read music folders", unsafe {
            mc_indexer_read_paths(ctx, Some(read_paths), ptr::from_mut(&mut paths).cast())
        })?;
        self.paths = paths;
        Ok(())
    }
    pub fn index_path(&mut self, path: &str, add: bool) -> Result<()> {
        let ctx = self.engine.context();
        require("Update music folders", unsafe {
            if add {
                mc_indexer_add_path(ctx, view(path))
            } else {
                mc_indexer_remove_path(ctx, view(path))
            }
        })?;
        self.refresh_index()?;
        self.scan()
    }
    pub fn cancel_scan(&mut self) -> Result<()> {
        require("Cancel scan", unsafe {
            mc_indexer_cancel(self.engine.context())
        })?;
        self.refresh_index()
    }
    pub fn scan(&mut self) -> Result<()> {
        require("Schedule scan", unsafe {
            mc_indexer_schedule(self.engine.context(), MC_INDEXER_SCAN_LOCAL)
        })?;
        self.refresh_index()
    }
}
impl Drop for Catalog {
    fn drop(&mut self) {
        unsafe {
            mc_context_set_library_changed_callback(self.engine.context(), None, ptr::null_mut());
            mc_context_set_playlist_changed_callback(self.engine.context(), None, ptr::null_mut());
            mc_indexer_set_callback(self.engine.context(), None, ptr::null_mut());
            mc_visualizer_set_spectrum_enabled(false);
            mc_playback_destroy(&mut self.playback);
            mc_library_destroy(&mut self.art_library);
            mc_library_destroy(&mut self.remote_library);
            mc_remote_session_destroy(&mut self.remote);
            mc_library_destroy(&mut self.local);
        }
        self.tracks = None;
        /* shutdown delivers cancelled completions before the inbox and wakeup die. */
        if let Err(error) = self.engine.close() {
            eprintln!("{error}");
        }
    }
}

#[cfg(feature = "checks")]
#[path = "../tests/integration/adapter.rs"]
pub(crate) mod adapter_checks;
