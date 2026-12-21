/* coordinate typed requests and presentation caches on the UI thread. the
binding layer owns native callbacks and handles; rendering never waits for
library or network I/O. */
use crate::{
    model::{self, CATEGORY_PAGE_SIZE, Category, Choice, Page as View, Row, Viewport},
    musikcore::{Result, Runtime},
};
use ::musikcore::track_fields;
use eframe::egui;
use std::{
    cell::RefCell,
    collections::{BTreeMap, HashMap, HashSet},
    ops::Range,
    rc::{Rc, Weak},
    time::{Duration, Instant},
};

type Tracks = ::musikcore::TrackList;
type TrackPage = ::musikcore::TrackPage;
type Queue = ::musikcore::PlayQueue;
type Done<T> = Box<dyn FnOnce(::musikcore::Result<T>)>;

/* an owned query captures a category drag's intent even if browsing changes. */
#[derive(Clone)]
pub struct CategoryQuery {
    text: String,
    selections: Vec<(usize, i64)>,
    sort: ::musikcore::Sort,
    descending: bool,
    empty: bool,
}
#[derive(Clone)]
pub enum CategoryAction {
    Play,
    Append(i64),
    Queue(::musikcore::InsertPosition),
}
const CATEGORY_FIELDS: [::musikcore::TrackField<'static>; 3] =
    [track_fields::GENRE, track_fields::ARTIST, track_fields::ALBUM];

#[derive(Clone)]
enum Kind {
    Search(usize),
    Category(usize, usize),
    CategoryNames(usize, usize),
    RevealCategoryName(usize),
    RevealCategoryAnchor(usize, Choice),
    CategoryAction(CategoryAction, bool),
    Playlists,
    Sources,
    Page(usize),
    Write(String),
    Connect,
    CoverId(u64),
    Thumbnail(i64, u64),
}
enum Payload {
    Tracks(Tracks),
    Choices(::musikcore::CategoryPage),
    Playlists(Vec<::musikcore::Playlist>),
    Sources(Vec<::musikcore::LibrarySource>),
    Rows(TrackPage),
    Written,
    Connected,
    CoverId(i64),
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

pub struct Notice {
    pub text: String,
    pub error: bool,
    pub expires: Option<Instant>,
}

/* tracks pending work and rejects completions from replaced sources or queries. */
#[derive(Default)]
struct Requests {
    inbox: Inbox,
    source_revision: u64,
    generation: u64,
    ticket: u64,
    active: BTreeMap<u64, (::musikcore::Request, Kind)>,
    parts: BTreeMap<usize, Option<Vec<i64>>>,
    playlist_ticket: u64,
}

/* retains loaded track rows while missing metadata arrives asynchronously. */
#[derive(Default)]
struct TrackWindow {
    tracks: Option<Tracks>,
    ids: Vec<i64>,
    rows: BTreeMap<usize, Row>,
    dirty_rows: HashSet<i64>,
    pending_pages: BTreeMap<usize, u64>,
    failed_pages: HashSet<usize>,
    viewport: Viewport,
}

/* keeps the playing track's cover and its pending cache reads together. */
#[derive(Default)]
pub struct Artwork {
    id: i64,
    revision: u64,
    track: (Option<String>, String, String),
    library: Option<::musikcore::Library>,
    pending: bool,
    pub texture: Option<egui::TextureHandle>,
    #[cfg(feature = "checks")]
    cached: bool,
    cache: crate::artwork::Cache,
    key: Option<String>,
}

/* holds the controls and lists shown for the selected library scope. */
#[derive(Default)]
pub struct Browsing {
    category_order: Vec<usize>,
    pub page: View,
    pub categories: [Category; 3],
    pub category_scroll: [Option<usize>; 3],
    pending_category_reveal: [Option<String>; 3],
    pub playlists: Vec<::musikcore::Playlist>,
    pub sources: Vec<::musikcore::LibrarySource>,
    pub source: Option<::musikcore::SourceId>,
    pub sources_loading: bool,
    pub filter: String,
    pub order: ::musikcore::Sort,
    pub descending: bool,
    pub searching: bool,
    pub revision: u64,
    pub source_changed: bool,
}

impl Requests {
    fn next_ticket(&mut self) -> u64 {
        self.ticket += 1;
        self.ticket
    }
}

/* coordinates runtime services with browsing, request, row and artwork state.
callbacks run only during dispatch on the thread that created the library. */
pub struct Library {
    musikcore: Runtime,
    local: ::musikcore::Library,
    remote: Option<::musikcore::RemoteSession>,
    remote_subscription: Option<::musikcore::RemoteSubscription>,
    remote_library: Option<::musikcore::Library>,
    // The browser owns playback. Queue views observe that same session.
    playback: Weak<RefCell<::musikcore::Playback>>,
    events: ::musikcore::ContextEvents,
    indexer: ::musikcore::Indexer,
    saw_index_progress: bool,
    remote_key: String,
    control_playback_on_server: bool,
    playback_key: Option<String>,
    queue_snapshot: Option<Queue>,
    pub using_remote: bool,
    pub connecting: bool,
    pub notice: Option<Notice>,
    pub paths: Vec<String>,
    pub index_state: ::musikcore::IndexerState,
    pub index_updates: i32,
    index_dirty: bool,
    next_index_refresh: Instant,
    pub playing: Row,
    pub playback_state: ::musikcore::PlaybackState,
    pub connected_successfully: bool,
    requests: Requests,
    window: TrackWindow,
    pub artwork: Artwork,
    pub browse: Browsing,
}
impl Library {
    pub fn new(musikcore: Runtime, playback: &Rc<RefCell<::musikcore::Playback>>) -> Result<Self> {
        let local = musikcore.core().library().map_err(|e| e.to_string())?;
        let events = musikcore.core().events().map_err(|e| e.to_string())?;
        let indexer = musikcore.core().indexer().map_err(|e| e.to_string())?;
        musikcore.core().visualizers().set_spectrum_enabled(true).map_err(|e| e.to_string())?;
        let playback_state = playback.borrow().state().map_err(|e| e.to_string())?;
        let mut c = Self {
            musikcore,
            local,
            remote: None,
            remote_subscription: None,
            remote_library: None,
            playback: Rc::downgrade(playback),
            events,
            indexer,
            saw_index_progress: false,
            remote_key: String::new(),
            control_playback_on_server: false,
            playback_key: None,
            queue_snapshot: None,
            using_remote: false,
            connecting: false,
            notice: None,
            paths: Vec::new(),
            index_state: ::musikcore::IndexerState::Idle,
            index_updates: 0,
            index_dirty: false,
            next_index_refresh: Instant::now(),
            playing: Row::default(),
            playback_state,
            connected_successfully: false,
            requests: Requests::default(),
            window: TrackWindow::default(),
            artwork: Artwork::default(),
            browse: Browsing::default(),
        };
        c.refresh_index()?;
        c.update_player();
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
    pub(crate) fn library(&self) -> &::musikcore::Library {
        if self.using_remote {
            self.remote_library.as_ref().expect("selected remote library")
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
        let ticket = self.requests.next_ticket();
        let completion = Delivery {
            inbox: self.requests.inbox.clone(),
            source: self.requests.source_revision,
            query: self.requests.generation,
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
        self.requests.active.insert(ticket, (request, kind));
        Ok(ticket)
    }

    fn cancel_query(&mut self) {
        self.requests.generation += 1;
        let obsolete: Vec<_> = self
            .requests
            .active
            .iter()
            .filter(|(_, (_, kind))| {
                matches!(
                    kind,
                    Kind::Search(_)
                        | Kind::Category(..)
                        | Kind::CategoryNames(..)
                        | Kind::Page(_)
                        | Kind::RevealCategoryName(_)
                        | Kind::RevealCategoryAnchor(..)
                )
            })
            .map(|(ticket, _)| *ticket)
            .collect();
        for ticket in obsolete {
            if let Some((id, kind)) = self.requests.active.remove(&ticket) {
                if let Kind::CategoryNames(field, _) = kind {
                    self.browse.categories[field].matching_keys = None;
                }
                let _ = id.cancel();
            }
        }
        self.requests.parts.clear();
        self.browse.category_scroll = [None; 3];
        self.browse.pending_category_reveal = Default::default();
        self.window.pending_pages.clear();
        self.window.failed_pages.clear();
    }
    pub fn navigate(&mut self, page: View) -> Result<()> {
        if self.browse.page != page {
            self.browse.page = page;
            self.window.tracks = None;
            self.window.ids.clear();
            self.window.rows.clear();
            self.browse.revision += 1;
            self.window.viewport = Viewport::default();
        }
        self.refresh()
    }
    /* choices form a chain: replacing an earlier choice retires its descendants,
    while choosing any All entry starts over, including the text search. */
    pub fn select_category(&mut self, field: usize, choice: Option<Choice>) {
        self.select_category_with_modifiers(field, choice, false, false);
    }
    pub fn select_category_with_modifiers(
        &mut self,
        field: usize,
        choice: Option<Choice>,
        extend: bool,
        toggle: bool,
    ) -> bool {
        let Some(choice) = choice else {
            self.reset_library_filters();
            return true;
        };
        if !extend && !toggle && self.browse.categories[field].selected == vec![choice.clone()] {
            return false;
        }
        if !self.browse.categories[field].select(choice, extend, toggle) {
            self.report("Some categories in that selection have not loaded yet. Scroll through the range first.", true, false);
            return false;
        }
        self.retire_category_descendants(field);
        if self.browse.categories[field].active() {
            self.browse.category_order.push(field);
        }
        true
    }
    pub fn reset_library_filters(&mut self) {
        self.clear_category_filters();
        self.browse.filter.clear();
    }
    pub fn open_unfiltered_library(&mut self) -> Result<()> {
        self.reset_library_filters();
        if self.browse.source.is_some() && self.browse.page != View::Queue {
            return self.select_library_source(None);
        }
        self.select_library_source(None)?;
        self.navigate(View::Library)
    }
    pub fn unfiltered_library_ready(&self) -> bool {
        self.browse.page == View::Library
            && !self.browse.searching
            && self.browse.source.is_none()
            && self.browse.filter.is_empty()
            && self.browse.categories.iter().all(|category| !category.active())
    }
    pub fn clear_category_filters(&mut self) {
        self.browse.category_order.clear();
        for category in &mut self.browse.categories {
            category.selected.clear();
            category.name_filter.clear();
            category.matching_keys = None;
            category.anchor = None;
        }
    }
    fn retire_category_descendants(&mut self, field: usize) {
        let position = self.category_rank(field).unwrap_or(self.browse.category_order.len());
        for descendant in self.browse.category_order.drain(position..) {
            if descendant != field {
                self.browse.categories[descendant].selected.clear();
                self.browse.categories[descendant].name_filter.clear();
                self.browse.categories[descendant].matching_keys = None;
            }
        }
    }
    pub fn filter_category(&mut self, field: usize, text: String) {
        /* another keystroke can arrive after an old completion is queued but
        before the debounce starts its replacement. retire that work before
        clearing the filter state it would otherwise try to update. */
        self.cancel_query();
        self.retire_category_descendants(field);
        let category = &mut self.browse.categories[field];
        category.selected.clear();
        category.name_filter = text;
        category.matching_keys = None;
        if category.active() {
            self.browse.category_order.push(field);
        }
    }
    fn selections(&self, fields: &[usize]) -> Vec<(usize, i64)> {
        fields
            .iter()
            .flat_map(|field| {
                self.browse.categories[*field].keys().into_iter().map(move |key| (*field, key))
            })
            .collect()
    }
    fn category_matches_nothing(&self) -> bool {
        self.browse.categories.iter().any(|category| {
            !category.name_filter.is_empty()
                && category.selected.is_empty()
                && category.matching_keys.as_ref().is_some_and(Vec::is_empty)
        })
    }
    pub fn category_query(&self) -> Result<CategoryQuery> {
        if self
            .browse
            .categories
            .iter()
            .any(|category| !category.name_filter.is_empty() && category.matching_keys.is_none())
            || self
                .requests
                .active
                .values()
                .any(|(_, kind)| matches!(kind, Kind::CategoryNames(..)))
        {
            return Err("Wait for the category filter to finish.".into());
        }
        Ok(CategoryQuery {
            text: self.browse.filter.clone(),
            selections: self.selections(&[0, 1, 2]),
            sort: self.browse.order,
            descending: self.browse.descending,
            empty: self.category_matches_nothing(),
        })
    }
    pub fn run_category(&mut self, query: CategoryQuery, action: CategoryAction) -> Result<()> {
        if query.empty {
            return Ok(());
        }
        let selections: Vec<_> = query
            .selections
            .iter()
            .map(|(field, key)| ::musikcore::CategorySelection::new(CATEGORY_FIELDS[*field], *key))
            .collect();
        self.request(
            Kind::CategoryAction(action, query.descending),
            |c, done| {
                c.library().search(
                    c.core(),
                    ::musikcore::Search {
                        filter: ::musikcore::LibraryFilter {
                            track_filter: &query.text,
                            selections: &selections,
                            ..Default::default()
                        },
                        sort: query.sort,
                    },
                    done,
                )
            },
            Payload::Tracks,
        )?;
        Ok(())
    }

    pub fn category_rank(&self, field: usize) -> Option<usize> {
        self.browse.category_order.iter().position(|i| *i == field)
    }
    /* a selected list depends only on earlier choices. an unselected list sees
    the whole chain, allowing any category to become the next filtering step. */
    fn category_predecessors(&self, field: usize) -> &[usize] {
        &self.browse.category_order
            [..self.category_rank(field).unwrap_or(self.browse.category_order.len())]
    }
    pub fn refresh(&mut self) -> Result<()> {
        self.browse.category_order.retain(|i| self.browse.categories[*i].active());
        for i in 0..self.browse.categories.len() {
            if self.browse.categories[i].active() && !self.browse.category_order.contains(&i) {
                self.browse.category_order.push(i);
            }
        }
        self.cancel_query();
        if self.browse.page == View::Library {
            let unresolved: Vec<_> = (0..3)
                .filter(|i| {
                    !self.browse.categories[*i].name_filter.is_empty()
                        && self.browse.categories[*i].matching_keys.is_none()
                })
                .collect();
            if !unresolved.is_empty() {
                self.browse.searching = true;
                for field in unresolved {
                    self.browse.categories[field].matching_keys = Some(Vec::new());
                    self.request_category_names(field, 0)?;
                }
                return Ok(());
            }
        }
        if self.browse.page == View::Library && self.category_matches_nothing() {
            let empty = self.make_result(&[])?;
            self.adopt(empty);
            for category in &mut self.browse.categories {
                category.apply_page(0, 0, Vec::new());
            }
            self.browse.searching = false;
            return Ok(());
        }
        match self.browse.page {
            View::Queue => {
                self.browse.searching = false;
                self.refresh_queue()?;
            }
            View::Playlist(id) => {
                let playlist = self.playlist_id(id)?;
                self.browse.searching = true;
                self.requests.parts.insert(0, None);
                self.request(
                    Kind::Search(0),
                    |c, done| c.library().playlist(c.core(), &playlist, done),
                    Payload::Tracks,
                )?;
            }
            View::Library => {
                self.browse.searching = true;
                let text = self.browse.filter.trim().to_owned();
                let keys = self.selections(&[0, 1, 2]);
                let selections: Vec<_> = keys
                    .iter()
                    .map(|(field, key)| {
                        ::musikcore::CategorySelection::new(CATEGORY_FIELDS[*field], *key)
                    })
                    .collect();
                self.requests.parts.insert(0, None);
                self.request(
                    Kind::Search(0),
                    |c, done| {
                        c.library().search(
                            c.core(),
                            ::musikcore::Search {
                                filter: ::musikcore::LibraryFilter {
                                    track_filter: &text,
                                    selections: &selections,
                                    ..Default::default()
                                },
                                sort: c.browse.order,
                            },
                            done,
                        )
                    },
                    Payload::Tracks,
                )?;
                for i in 0..3 {
                    self.request_category_page(i, 0)?;
                }
            }
        }
        Ok(())
    }

    fn request_category_names(&mut self, field: usize, offset: usize) -> Result<()> {
        self.request(
            Kind::CategoryNames(field, offset),
            |c, done| {
                let mut query = ::musikcore::CategoryNameQuery::new(CATEGORY_FIELDS[field]);
                query.name_filter = &c.browse.categories[field].name_filter;
                query.offset = offset;
                query.limit = 1000;
                c.library().filter_categories_by_name(c.core(), &query, done)
            },
            Payload::Choices,
        )?;
        Ok(())
    }
    fn request_category_page(&mut self, field: usize, offset: usize) -> Result<()> {
        let keys = self.selections(self.category_predecessors(field));
        let selections: Vec<_> = keys
            .iter()
            .map(|(field, key)| ::musikcore::CategorySelection::new(CATEGORY_FIELDS[*field], *key))
            .collect();
        let text = self.browse.filter.trim().to_owned();
        let anchor = self.browse.categories[field].selected.first().map(|choice| choice.id);
        self.request(
            Kind::Category(field, offset),
            |view, done| {
                let mut query = ::musikcore::RelatedCategoriesQuery::new(CATEGORY_FIELDS[field]);
                query.filter = ::musikcore::LibraryFilter {
                    track_filter: &text,
                    selections: &selections,
                    ..Default::default()
                };
                query.name_filter = &view.browse.categories[field].name_filter;
                query.anchor_key = anchor;
                query.offset = offset;
                query.limit = CATEGORY_PAGE_SIZE;
                view.library().get_related_categories(view.core(), &query, done)
            },
            Payload::Choices,
        )?;
        Ok(())
    }

    pub fn reveal_playing_categories(&mut self) -> Result<()> {
        for (field, name) in
            [self.playing.genre.clone(), self.playing.artist.clone(), self.playing.album.clone()]
                .into_iter()
                .enumerate()
        {
            if name.is_empty() {
                continue;
            }
            if !self.category_initial_loading(field)
                && let Some((&row, _)) = self.browse.categories[field]
                    .choices
                    .iter()
                    .find(|(_, choice)| choice.name.eq_ignore_ascii_case(&name))
            {
                self.browse.category_scroll[field] = Some(row);
                continue;
            }
            let mut pattern = String::from("^");
            for ch in name.chars() {
                if r"\.^$|()[]{}*+?".contains(ch) {
                    pattern.push('\\');
                }
                pattern.push(ch);
            }
            pattern.push('$');
            self.request(
                Kind::RevealCategoryName(field),
                |c, done| {
                    let mut query = ::musikcore::CategoryNameQuery::new(CATEGORY_FIELDS[field]);
                    query.name_filter = &pattern;
                    query.name_match_mode = ::musikcore::SearchMode::Regex;
                    c.library().filter_categories_by_name(c.core(), &query, done)
                },
                Payload::Choices,
            )?;
            self.browse.pending_category_reveal[field] = Some(name);
        }
        Ok(())
    }

    fn reveal_category_from_page(&mut self, field: usize) {
        let Some(name) = &self.browse.pending_category_reveal[field] else {
            return;
        };
        let Some((&row, _)) = self.browse.categories[field]
            .choices
            .iter()
            .find(|(_, choice)| choice.name.eq_ignore_ascii_case(name))
        else {
            return;
        };
        self.browse.pending_category_reveal[field] = None;
        self.browse.category_scroll[field] = Some(row);
        let redundant: Vec<_> = self.requests.active.iter().filter_map(|(ticket, (_, kind))| {
            matches!(kind, Kind::RevealCategoryName(index) | Kind::RevealCategoryAnchor(index, _) if *index == field)
                .then_some(*ticket)
        }).collect();
        for ticket in redundant {
            if let Some((request, _)) = self.requests.active.remove(&ticket) {
                let _ = request.cancel();
            }
        }
    }
    pub fn category_initial_loading(&self, field: usize) -> bool {
        self.requests
            .active
            .values()
            .any(|(_, kind)| matches!(kind, Kind::Category(index, 0) if *index == field))
    }

    /// Load missing pages in the visible range, including jumps to distant rows.
    pub fn category_viewport(&mut self, field: usize, rows: Range<usize>) -> Result<()> {
        if self.browse.page != View::Library || field >= self.browse.categories.len() {
            return Ok(());
        }
        let pending: Vec<_> = self
            .requests
            .active
            .values()
            .filter_map(|(_, kind)| {
                if let Kind::Category(index, offset) = kind
                    && *index == field
                {
                    Some(*offset)
                } else {
                    None
                }
            })
            .collect();
        /* the first page establishes the refreshed total before later pages can be admitted. */
        if pending.contains(&0) || pending.len() >= 2 {
            return Ok(());
        }
        let offsets: Vec<_> = self.browse.categories[field]
            .missing_pages(rows)
            .into_iter()
            .filter(|offset| !pending.contains(offset))
            .take(2 - pending.len())
            .collect();
        for offset in offsets {
            if let Err(error) = self.request_category_page(field, offset) {
                self.browse.categories[field].failed_pages.insert(offset);
                return Err(error);
            }
        }
        Ok(())
    }

    pub fn retry_category_page(&mut self, field: usize, offset: usize) -> Result<()> {
        let Some(category) = self.browse.categories.get_mut(field) else {
            return Ok(());
        };
        if !category.failed_pages.remove(&offset) {
            return Ok(());
        }
        if let Err(error) = self.request_category_page(field, offset) {
            self.browse.categories[field].failed_pages.insert(offset);
            return Err(error);
        }
        Ok(())
    }

    pub fn category_loading(&self, field: usize) -> bool {
        self.requests
            .active
            .values()
            .any(|(_, kind)| matches!(kind, Kind::Category(index, _) if *index == field))
    }

    fn finish_search(&mut self) -> Result<()> {
        if self.requests.parts.is_empty() || self.requests.parts.values().any(Option::is_none) {
            return Ok(());
        }
        let mut parts = std::mem::take(&mut self.requests.parts);
        let ids = parts.remove(&0).flatten().unwrap_or_default();
        let categories: [Option<Vec<i64>>; 3] =
            std::array::from_fn(|i| parts.remove(&(i + 1)).flatten());
        let constraints = categories.iter().flatten().cloned().collect::<Vec<_>>();
        let visible = model::intersect(
            ids.clone(),
            &constraints,
            self.browse.page == View::Library && self.browse.descending,
        );
        let tracks = self.make_result(&visible)?;
        self.adopt(tracks);
        self.browse.searching = false;
        Ok(())
    }
    fn make_result(&self, ids: &[i64]) -> Result<Tracks> {
        self.library().make_tracks(ids).map_err(|error| error.to_string())
    }

    fn adopt(&mut self, tracks: Tracks) {
        let ids = tracks.ids().collect::<Vec<_>>();
        for (_, ticket) in std::mem::take(&mut self.window.pending_pages) {
            if let Some((id, _)) = self.requests.active.remove(&ticket) {
                let _ = id.cancel();
            }
        }
        let same_source = self.window.tracks.as_ref().is_some_and(|old| {
            let origin = |list: &Tracks| list.track(0).and_then(|track| track.library()).ok();
            matches!((origin(old), origin(&tracks)), (Some(a), Some(b)) if a.same_library(&b))
        });
        if !same_source {
            self.window.rows.clear();
        }
        if !same_source || ids != self.window.ids {
            /* carry metadata by identity across a reorder; positional caches cannot
            be reused directly because duplicates and moved rows have new indices. */
            let cache: HashMap<_, _> =
                self.window.rows.values().map(|row| (row.id, row.clone())).collect();
            self.window.rows = ids
                .iter()
                .enumerate()
                .filter_map(|(i, id)| cache.get(id).map(|row| (i, row.clone())))
                .collect();
            self.window.ids = ids;
            self.browse.revision += 1;
        }
        self.window.tracks = Some(tracks);
    }
    pub fn refresh_lists(&mut self) -> Result<()> {
        self.browse.sources_loading = true;
        self.request(
            Kind::Sources,
            |c, done| c.library().sources(c.core(), done),
            Payload::Sources,
        )?;
        self.refresh_playlists()
    }

    pub fn select_library_source(&mut self, source: Option<::musikcore::SourceId>) -> Result<()> {
        if self.browse.source == source {
            return Ok(());
        }
        self.library()
            .set_scope(&::musikcore::LibraryScope {
                sources: source.clone().map(|id| vec![id]),
            })
            .map_err(|error| error.to_string())?;
        self.browse.source = source;
        /* the library identity stays the same. retire browsing requests through
        their query generation, preserving queue and artwork deliveries. */
        self.browse.categories = Default::default();
        self.browse.category_order.clear();
        self.browse.playlists.clear();
        if self.browse.page != View::Queue {
            self.browse.source_changed = true;
            self.window.viewport = Viewport::default();
            self.browse.page = View::Library;
            self.window.tracks = None;
            self.window.ids.clear();
            self.window.rows.clear();
            self.refresh()?;
        } else {
            self.cancel_query();
        }
        self.refresh_lists()
    }
    fn refresh_playlists(&mut self) -> Result<()> {
        self.requests.playlist_ticket = self.request(
            Kind::Playlists,
            |c, done| c.library().playlists(c.core(), done),
            Payload::Playlists,
        )?;
        Ok(())
    }

    fn queue(&self) -> Result<Queue> {
        self.playback()?.borrow().queue().map_err(|e| e.to_string())
    }

    fn refresh_queue(&mut self) -> Result<()> {
        let queue = self.queue()?;
        if self.window.tracks.is_some()
            && self.queue_snapshot.as_ref().is_some_and(|old| queue.same_rows(old))
        {
            self.queue_snapshot = Some(queue);
            return Ok(());
        }
        match queue.tracks() {
            Ok(tracks) => self.adopt(tracks),
            Err(error) if error.kind == ::musikcore::ErrorKind::NotFound => {
                self.window.ids.clear();
                self.window.rows.clear();
                self.window.tracks = None;
            }
            Err(error) => return Err(error.to_string()),
        }
        self.queue_snapshot = Some(queue);
        Ok(())
    }

    pub fn select(&mut self, remote: bool) -> Result<()> {
        if remote && self.remote_library.is_none() {
            return Err("Connect to a remote library first.".into());
        }
        let library = if remote {
            self.remote_library.as_ref().expect("connected library")
        } else {
            &self.local
        };
        if self.control_playback_on_server {
            let destination = if remote {
                ::musikcore::PlaybackDestination::Remote(Some(library))
            } else {
                ::musikcore::PlaybackDestination::Local
            };
            self.core().configure_playback_destination(destination).map_err(|e| e.to_string())?;
        }
        self.core().set_library(Some(library)).map_err(|e| e.to_string())?;
        self.requests.source_revision += 1;
        self.using_remote = remote;
        self.browse.filter.clear();
        self.browse.sources.clear();
        self.browse.source =
            self.library().scope().map_err(|error| error.to_string())?.sources.and_then(
                |mut ids| {
                    if ids.len() == 1 {
                        ids.pop()
                    } else {
                        None
                    }
                },
            );
        self.playback_key = None;
        self.update_player();
        self.browse.page = View::Library;
        self.browse.categories = Default::default();
        self.browse.category_order.clear();
        self.browse.playlists.clear();
        self.artwork.texture = None;
        self.artwork.id = 0;
        self.artwork.pending = false;
        self.artwork.track = (None, String::new(), String::new());
        self.window.tracks = None;
        self.window.ids.clear();
        self.window.rows.clear();
        self.browse.source_changed = true;
        self.window.viewport = Viewport::default();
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
        self.connecting
            || (self.using_remote && self.browse.searching && self.window.tracks.is_none())
    }
    pub fn connect(&mut self, settings: &crate::settings::Server) -> Result<()> {
        let endpoint = settings.endpoint(self.core())?;
        self.disconnect()?;
        self.control_playback_on_server = settings.control_playback_on_server;
        self.remote_key = format!("remote:{}:{}", endpoint.identity(), endpoint.allow_untrusted);
        let mut remote = ::musikcore::RemoteSession::new(::musikcore::RemoteOptions {
            host: endpoint.host.trim(),
            password: &endpoint.password,
            websocket_port: endpoint.metadata_port,
            http_port: endpoint.audio_port,
            websocket_tls: endpoint.tls,
            http_tls: endpoint.tls,
            allow_untrusted_http_certificate: endpoint.tls && endpoint.allow_untrusted,
            ..Default::default()
        })
        .map_err(|error| error.to_string())?;

        let inbox = self.requests.inbox.clone();
        let subscription = remote
            .register_listener(self.musikcore.core(), move |_| {
                inbox.borrow_mut().push(Event::Remote);
            })
            .map_err(|error| error.to_string())?;

        /* the binding owns callback storage; this adapter only keeps the UI
        generation and ticket used to reject obsolete connection results. */
        let ticket = self.requests.next_ticket();
        let completion = Delivery {
            inbox: self.requests.inbox.clone(),
            source: self.requests.source_revision,
            query: self.requests.generation,
            ticket,
            kind: Kind::Connect,
        };
        let request = remote
            .connect(self.musikcore.core(), move |result| {
                completion
                    .finish(result.map(|_| Payload::Connected).map_err(|error| error.to_string()));
            })
            .map_err(|error| error.to_string())?;
        self.requests.active.insert(ticket, (request, Kind::Connect));
        self.remote_subscription = Some(subscription);
        self.remote = Some(remote);
        self.connecting = true;
        self.report(format!("Connecting to {}…", endpoint.host), false, false);
        Ok(())
    }
    pub fn disconnect(&mut self) -> Result<()> {
        let was_remote = self.using_remote;
        if was_remote {
            self.select(false)?;
        }
        self.requests.source_revision += 1;
        self.connecting = false;
        for (_, (id, _)) in std::mem::take(&mut self.requests.active) {
            let _ = id.cancel();
        }
        self.remote_library = None;
        self.remote = None;
        /* a failed connection must still leave a usable local browser. */
        self.refresh()?;
        self.refresh_lists()?;
        self.artwork.track = (None, String::new(), String::new());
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
        if !self.playback()?.borrow().take_events().is_empty() {
            notifications.push(Event::Playback);
        }
        if self.playback()?.borrow().take_queue_changed() {
            notifications.push(Event::Queue);
        }
        notifications.extend(self.indexer.take_events().into_iter().map(Event::Index));
        self.requests.inbox.borrow_mut().extend(notifications);

        while let Some(ready) = self.artwork.cache.poll() {
            if ready.epoch != self.artwork.revision || ready.cover != self.artwork.id {
                continue;
            }
            if let Some(image) = ready.image {
                #[cfg(feature = "checks")]
                {
                    self.artwork.cached = ready.cached;
                }
                self.artwork.pending = false;
                self.artwork.texture = Some(ui.load_texture(
                    format!("cover-{}-{}", ready.epoch, ready.cover),
                    image,
                    egui::TextureOptions::LINEAR,
                ));
            } else if ready.cached {
                self.fetch_cover(ready.cover, ready.epoch)?;
            } else {
                self.artwork.pending = false;
            }
        }
        let events = std::mem::take(&mut *self.requests.inbox.borrow_mut());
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
                        self.window.dirty_rows.extend(self.window.rows.values().map(|row| row.id));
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
                    if self.requests.active.remove(&c.ticket).is_none() {
                        continue;
                    }
                    if c.source != self.requests.source_revision {
                        continue;
                    }
                    if matches!(
                        c.kind,
                        Kind::Search(_)
                            | Kind::Category(..)
                            | Kind::CategoryNames(..)
                            | Kind::RevealCategoryName(_)
                            | Kind::RevealCategoryAnchor(..)
                            | Kind::Page(_)
                    ) && c.query != self.requests.generation
                    {
                        continue;
                    }
                    if matches!(c.kind, Kind::Playlists)
                        && c.ticket != self.requests.playlist_ticket
                    {
                        continue;
                    }
                    let payload = match c.result {
                        Ok(payload) => payload,
                        Err(error) => {
                            match c.kind {
                                Kind::Category(index, offset) => {
                                    self.browse.categories[index].failed_pages.insert(offset);
                                }
                                Kind::Page(offset) => {
                                    self.window.pending_pages.remove(&offset);
                                    self.window.failed_pages.insert(offset);
                                }
                                Kind::CategoryNames(field, _) => {
                                    self.browse.categories[field].matching_keys = None;
                                    self.cancel_query();
                                    self.browse.searching = false;
                                }
                                Kind::Search(_) => {
                                    self.cancel_query();
                                    self.browse.searching = false;
                                }
                                Kind::Connect => self.connecting = false,
                                Kind::Sources => self.browse.sources_loading = false,
                                Kind::Thumbnail(_, epoch) if epoch == self.artwork.revision => {
                                    self.artwork.pending = false
                                }
                                _ => {}
                            }
                            if !matches!(c.kind, Kind::Thumbnail(..) | Kind::CoverId(_)) {
                                /* native completion errors identify the action;
                                adding another prefix hides the useful failure detail. */
                                self.report(error, true, false);
                            }
                            continue;
                        }
                    };
                    match (c.kind, payload) {
                        (Kind::Sources, Payload::Sources(sources)) => {
                            self.browse.sources = sources;
                            self.browse.sources_loading = false;
                        }
                        (Kind::Search(part), Payload::Tracks(tracks)) => {
                            if let Some(slot) = self.requests.parts.get_mut(&part) {
                                *slot = Some(tracks.ids().collect());
                                self.finish_search()?;
                            }
                        }
                        (Kind::CategoryNames(field, offset), Payload::Choices(page)) => {
                            if page.total > ::musikcore::MAX_FILTER_SELECTIONS
                                || (page.entries.is_empty() && offset < page.total)
                            {
                                self.browse.categories[field].matching_keys = None;
                                self.cancel_query();
                                self.browse.searching = false;
                                self.report("Category filter returned too many matches or changed. Refine the filter and try again.", true, false);
                                continue;
                            }
                            let next = offset + page.entries.len();
                            let keys = self.browse.categories[field]
                                .matching_keys
                                .as_mut()
                                .expect("pending category filter");
                            keys.extend(page.entries.iter().map(|entry| entry.key));
                            if next < page.total {
                                self.request_category_names(field, next)?;
                            } else if !self
                                .requests
                                .active
                                .values()
                                .any(|(_, kind)| matches!(kind, Kind::CategoryNames(..)))
                            {
                                self.refresh()?;
                            }
                        }
                        (Kind::CategoryAction(action, descending), Payload::Tracks(tracks)) => {
                            let mut ids: Vec<_> = tracks.ids().collect();
                            if descending {
                                ids.reverse();
                            }
                            if !ids.is_empty() {
                                let result = match action {
                                    CategoryAction::Play => {
                                        let result = self.make_result(&ids)?;
                                        self.play_result(&result)
                                    }
                                    CategoryAction::Queue(position) => {
                                        let result = self.make_result(&ids)?;
                                        self.insert(&result, position)
                                    }
                                    CategoryAction::Append(playlist) => {
                                        self.append_tracks(playlist, &ids, false)
                                    }
                                };
                                self.action(result);
                            }
                        }
                        (Kind::RevealCategoryName(field), Payload::Choices(page)) => {
                            let name =
                                [&self.playing.genre, &self.playing.artist, &self.playing.album]
                                    [field];
                            if let Some(entry) = page
                                .entries
                                .iter()
                                .find(|entry| entry.value.eq_ignore_ascii_case(name))
                            {
                                self.request(
                                    Kind::RevealCategoryAnchor(
                                        field,
                                        Choice {
                                            id: entry.key,
                                            name: entry.value.clone(),
                                        },
                                    ),
                                    |c, done| {
                                        let mut query = ::musikcore::RelatedCategoriesQuery::new(
                                            CATEGORY_FIELDS[field],
                                        );
                                        query.anchor_key = Some(entry.key);
                                        query.limit = 1;
                                        c.library().get_related_categories(c.core(), &query, done)
                                    },
                                    Payload::Choices,
                                )?;
                            } else {
                                self.browse.pending_category_reveal[field] = None;
                            }
                        }
                        (Kind::RevealCategoryAnchor(field, choice), Payload::Choices(page)) => {
                            self.browse.pending_category_reveal[field] = None;
                            let category = &mut self.browse.categories[field];
                            if let Some(row) =
                                page.anchor_index.filter(|_| category.total == page.total)
                            {
                                category.choices.entry(row).or_insert(choice);
                            }
                            self.browse.category_scroll[field] = page.anchor_index;
                        }
                        (Kind::Category(index, offset), Payload::Choices(page)) => {
                            if offset == 0 && page.anchor_index.is_some() {
                                self.browse.category_scroll[index] = page.anchor_index;
                            }
                            let choices = page
                                .entries
                                .into_iter()
                                .map(|value| Choice {
                                    id: value.key,
                                    name: value.value,
                                })
                                .collect();
                            match self.browse.categories[index]
                                .apply_page(offset, page.total, choices)
                            {
                                model::CategoryPageUpdate::Applied => {
                                    self.reveal_category_from_page(index)
                                }
                                model::CategoryPageUpdate::Changed => {
                                    // Each page observes a fresh snapshot. Restart on detected shifts.
                                    self.refresh()?;
                                }
                                model::CategoryPageUpdate::Empty => {
                                    self.report("Category page returned no results before its advertised end.", true, false);
                                }
                            }
                        }
                        (Kind::Playlists, Payload::Playlists(choices)) => {
                            self.browse.playlists = choices;
                            if let View::Playlist(id) = self.browse.page
                                && !self.browse.playlists.iter().any(|p| p.id.as_raw() == id)
                            {
                                self.navigate(View::Library)?;
                            }
                        }
                        (Kind::Page(offset), Payload::Rows(page)) => {
                            if self.window.pending_pages.remove(&offset) != Some(c.ticket) {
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
                                    source_id: text(4)?.parse::<i32>().ok().filter(|id| *id >= 0),
                                    title: text(0)?,
                                    artist: text(1)?,
                                    album: text(2)?,
                                    duration: text(3)?.parse().unwrap_or(0.0),
                                    genre: String::new(),
                                };
                                self.window.dirty_rows.remove(&value.id);
                                self.window.rows.insert(offset + i, value);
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
                        (Kind::CoverId(epoch), Payload::CoverId(id)) => {
                            if epoch != self.artwork.revision {
                                continue;
                            }
                            self.request_cover(ui, id)?;
                        }
                        (Kind::Thumbnail(id, epoch), Payload::Image(bytes)) => {
                            if id != self.artwork.id || epoch != self.artwork.revision {
                                continue;
                            }
                            if let Some(key) = &self.artwork.key {
                                self.artwork.cache.store(key, epoch, id, bytes, ui);
                            } else {
                                self.artwork.cache.store(
                                    &format!("uncached:{epoch}:{id}"),
                                    epoch,
                                    id,
                                    bytes,
                                    ui,
                                );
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
        if (queue || playback) && self.browse.page == View::Queue {
            self.refresh_queue()?;
        }
        if playlists {
            self.refresh_playlists()?;
            if matches!(self.browse.page, View::Playlist(_)) {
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
            // Indexing changes which playlist entries are visible when media comes and goes.
            if self.browse.page != View::Queue {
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
        (self.artwork.id, self.artwork.pending, self.artwork.cached)
    }
    pub fn categories_loading(&self) -> bool {
        self.requests.active.values().any(|(_, kind)| matches!(kind, Kind::Category(..)))
    }
    pub fn count(&self) -> usize {
        self.window.ids.len()
    }
    pub fn ids(&self) -> &[i64] {
        &self.window.ids
    }
    fn local_key() -> String {
        format!("local:{}", std::env::var("XDG_CONFIG_HOME").unwrap_or_else(|_| "default".into()))
    }
    fn selected_key(&self) -> String {
        if self.using_remote {
            self.remote_key.clone()
        } else {
            Self::local_key()
        }
    }
    pub fn playing_in_view(&self) -> bool {
        self.has_active_track()
            && (self.browse.page == View::Queue
                || self.playback_key.as_ref().is_some_and(|key| *key == self.selected_key()))
    }
    pub fn has_active_track(&self) -> bool {
        self.playing.id > 0
            && matches!(
                self.playback_state.transport_state,
                ::musikcore::PlaybackTransportState::Playing
                    | ::musikcore::PlaybackTransportState::Paused
                    | ::musikcore::PlaybackTransportState::Prepared
            )
    }
    pub fn current_queue_row(&self) -> Option<usize> {
        self.queue_snapshot.as_ref().and_then(Queue::current_row)
    }
    pub fn source_revision(&self) -> u64 {
        self.requests.source_revision
    }
    pub fn row(&self, index: usize) -> Option<&Row> {
        self.window.rows.get(&index)
    }
    pub fn failed(&self, index: usize) -> bool {
        self.window.failed_pages.contains(&(index / self.page_size() * self.page_size()))
    }
    fn page_size(&self) -> usize {
        if self.using_remote {
            48
        } else {
            128
        }
    }
    pub fn viewport(&mut self, rows: Range<usize>, ui: &egui::Context) {
        self.update_viewport(rows, ui, false);
    }
    pub fn jump_viewport(&mut self, rows: Range<usize>, ui: &egui::Context) {
        self.update_viewport(rows, ui, true);
    }
    fn update_viewport(&mut self, rows: Range<usize>, ui: &egui::Context, jump: bool) {
        let now = Instant::now();
        self.window.viewport.update(rows.clone(), now);
        if rows.is_empty() {
            return;
        }
        let size = self.page_size();
        let start = rows.start / size;
        let end = (rows.end - 1) / size;
        /* seven pages bound metadata without throwing away overlap on resize. */
        let keep = start.saturating_sub(3) * size..(end + 4) * size;
        self.window.rows.retain(|row, _| keep.contains(row));
        if jump {
            let obsolete: Vec<_> = self
                .window
                .pending_pages
                .keys()
                .copied()
                .filter(|offset| !(start..=end).contains(&(offset / size)))
                .collect();
            for offset in obsolete {
                if let Some(ticket) = self.window.pending_pages.remove(&offset)
                    && let Some((request, _)) = self.requests.active.remove(&ticket)
                {
                    let _ = request.cancel();
                }
            }
        }
        let delay = self.window.viewport.remaining(self.using_remote && !jump, now);
        if !delay.is_zero() {
            ui.request_repaint_after(delay);
            return;
        }
        for page in start..=end {
            if self.window.pending_pages.len() >= 2 {
                break;
            }
            let offset = page * size;
            let limit = size.min(self.count().saturating_sub(offset));
            if self.window.failed_pages.contains(&offset)
                || self.window.pending_pages.contains_key(&offset)
                || (offset..offset + limit).all(|row| {
                    self.window
                        .rows
                        .get(&row)
                        .is_some_and(|r| !self.window.dirty_rows.contains(&r.id))
                })
            {
                continue;
            }
            if let Err(error) = self.read_page(offset) {
                self.window.failed_pages.insert(offset);
                self.report(error, true, false);
            }
        }
    }
    fn read_page(&mut self, offset: usize) -> Result<()> {
        if self.window.tracks.is_none() {
            return Ok(());
        }
        let ticket = self.request(
            Kind::Page(offset),
            |c, done| {
                c.window.tracks.as_ref().expect("track selection").read(
                    c.core(),
                    ::musikcore::TrackRange {
                        offset,
                        limit: c.page_size(),
                        fields: &[
                            track_fields::TITLE,
                            track_fields::ARTIST,
                            track_fields::ALBUM,
                            track_fields::DURATION,
                            track_fields::SOURCE_ID,
                        ],
                    },
                    done,
                )
            },
            Payload::Rows,
        )?;
        self.window.pending_pages.insert(offset, ticket);
        Ok(())
    }

    pub fn play(&mut self, row: usize, expected: i64) -> Result<()> {
        if self.window.ids.get(row).copied() != Some(expected) {
            return Err("The track list changed. Select the track again.".into());
        }
        if self.browse.page == View::Queue {
            let queue = self.queue()?;
            self.validate_queue(&queue)?;
            self.playback()?.borrow_mut().play_row(&queue, row).map_err(|e| e.to_string())?;
        } else {
            self.playback()?
                .borrow_mut()
                .play(self.window.tracks.as_ref().ok_or("No track result")?, row)
                .map_err(|e| e.to_string())?;
        }
        Ok(())
    }

    fn validate_queue(&self, queue: &Queue) -> Result<()> {
        if !self.queue_snapshot.as_ref().is_some_and(|shown| queue.same_rows(shown)) {
            return Err("The queue changed. Try the action again.".into());
        }
        Ok(())
    }

    fn play_result(&mut self, tracks: &Tracks) -> Result<()> {
        self.playback()?.borrow_mut().play(tracks, 0).map_err(|e| e.to_string())?;
        Ok(())
    }
    fn selection_origin(&self) -> Result<::musikcore::Library> {
        if self.browse.page == View::Queue {
            self.validate_queue(&self.queue()?)?;
        }
        self.window
            .tracks
            .as_ref()
            .ok_or("No track selection")?
            .track(0)
            .and_then(|track| track.library())
            .map_err(|error| error.to_string())
    }

    pub fn check_playlist_selection(&self) -> Result<()> {
        if !self.selection_origin()?.same_library(self.library()) {
            return Err("Choose a playlist in the tracks’ own library.".into());
        }
        Ok(())
    }

    fn selection(&self, ids: &[i64]) -> Result<Tracks> {
        self.selection_origin()?.make_tracks(ids).map_err(|error| error.to_string())
    }

    pub fn play_ids(&mut self, ids: &[i64]) -> Result<()> {
        let tracks = self.selection(ids)?;
        self.play_result(&tracks)
    }
    pub fn queue_ids(&mut self, ids: &[i64], position: ::musikcore::InsertPosition) -> Result<()> {
        let result = self.selection(ids)?;
        self.insert(&result, position)
    }
    fn insert(&mut self, tracks: &Tracks, position: ::musikcore::InsertPosition) -> Result<()> {
        self.playback()?.borrow_mut().insert(tracks, position).map_err(|e| e.to_string())?;
        Ok(())
    }
    pub fn remove_rows(&mut self, rows: &[usize]) -> Result<()> {
        self.validate_rows(rows)?;
        match self.browse.page {
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                /* each removal changes the queue revision. refresh the snapshot
                for the next position; remove backwards to keep positions valid. */
                for row in rows.iter().rev() {
                    let queue = self.queue()?;
                    self.playback()?
                        .borrow_mut()
                        .remove_row(&queue, *row)
                        .map_err(|e| e.to_string())?;
                }
                Ok(())
            }
            View::Playlist(id) => {
                if self.writing() {
                    return Err("Wait for the current playlist edit to finish.".into());
                }
                if !self.manual_target(id) {
                    return Err("Smart playlist membership is determined by its rules.".into());
                }
                let playlist = self.playlist_id(id)?;
                self.request(
                    Kind::Write("Tracks removed.".into()),
                    |c, done| c.library().remove_playlist_rows(c.core(), &playlist, rows, done),
                    |_| Payload::Written,
                )?;
                Ok(())
            }
            _ => Ok(()),
        }
    }
    fn validate_rows(&self, rows: &[usize]) -> Result<()> {
        if rows.is_empty()
            || rows.windows(2).any(|pair| pair[0] >= pair[1])
            || rows.last().is_some_and(|row| *row >= self.count())
        {
            return Err("The track selection changed. Select the tracks again.".into());
        }
        Ok(())
    }
    pub fn reorder_rows(&mut self, rows: &[usize], insertion: usize) -> Result<Vec<usize>> {
        self.validate_rows(rows)?;
        let mut ids = self.window.ids.clone();
        let positions =
            model::move_rows(&mut ids, rows, insertion).ok_or("Invalid drop position")?;
        match self.browse.page {
            View::Playlist(id) => {
                if self.writing() {
                    return Err("Wait for the current playlist edit to finish.".into());
                }
                if !self.manual_target(id) {
                    return Err("Smart playlist membership is determined by its rules.".into());
                }
                let playlist = self.playlist_id(id)?;
                self.request(
                    Kind::Write(String::new()),
                    |c, done| {
                        c.library().move_playlist_rows(c.core(), &playlist, rows, insertion, done)
                    },
                    |_| Payload::Written,
                )?;
            }
            View::Queue => {
                let queue = self.queue()?;
                self.validate_queue(&queue)?;
                let mut current: Vec<_> = (0..self.count()).collect();
                let mut moves: Vec<_> =
                    rows.iter().copied().zip(positions.iter().copied()).collect();
                /* move the trailing selected row first when shifting right,
                so later moves cannot displace a row already put in its slot. */
                if positions[0] >= rows[0] {
                    moves.reverse();
                }
                for (original, target) in moves {
                    let from =
                        current.iter().position(|row| *row == original).expect("selected row");
                    if from != target {
                        let queue = self.queue()?;
                        self.playback()?
                            .borrow_mut()
                            .move_row(&queue, from, target)
                            .map_err(|e| e.to_string())?;
                        model::move_row(&mut current, from, target);
                    }
                }
                self.cancel_query();
                self.refresh_queue()?;
            }
            _ => return Err("Only queues and playlists can be reordered.".into()),
        }
        Ok(positions)
    }
    #[cfg(feature = "checks")]
    pub fn reorder(&mut self, from: usize, to: usize) -> Result<()> {
        self.reorder_rows(&[from], to + usize::from(to > from)).map(|_| ())
    }
    pub fn writing(&self) -> bool {
        self.requests.active.values().any(|(_, kind)| matches!(kind, Kind::Write(_)))
    }
    pub fn supports_smart_playlists(&self) -> bool {
        use ::musikcore::LibraryCapabilities as Caps;
        !self.remote_loading()
            && self.library().status().is_ok_and(|status| {
                status.capabilities.contains(Caps::WRITE)
                    && status.capabilities.contains(Caps::SMART_PLAYLISTS)
            })
    }

    fn manual_target(&self, id: i64) -> bool {
        self.browse
            .playlists
            .iter()
            .any(|p| p.id.as_raw() == id && p.kind == ::musikcore::PlaylistKind::Manual)
    }

    pub fn mutable_rows(&self) -> bool {
        match self.browse.page {
            View::Queue => true,
            View::Playlist(id) => self.manual_target(id),
            View::Library => false,
        }
    }

    // A fixed copy must use the snapshot the user opened. A fresh evaluation
    // could change its membership while the name prompt is on screen.
    pub fn open_snapshot(&self, id: i64, revision: u64) -> Option<&::musikcore::TrackList> {
        if self.browse.page != View::Playlist(id)
            || self.browse.revision != revision
            || self.browse.searching
        {
            return None;
        }
        self.window.tracks.as_ref()
    }

    pub fn open_saved(&mut self, entry: ::musikcore::Playlist) -> Result<()> {
        if entry.source.is_some() && self.browse.source.is_some() {
            self.select_library_source(entry.source.clone())?;
        }
        let id = entry.id.as_raw();
        self.browse.playlists.retain(|p| p.id != entry.id);
        self.browse.playlists.push(entry);
        self.browse.source_changed = true;
        self.refresh_playlists()?;
        self.navigate(View::Playlist(id))
    }

    pub fn playlist_name(&self, id: i64) -> String {
        self.browse
            .playlists
            .iter()
            .find(|p| p.id.as_raw() == id)
            .map_or_else(|| "Playlist".into(), |p| p.name.clone())
    }
    fn playlist_id(&self, id: i64) -> Result<::musikcore::PlaylistId> {
        self.browse
            .playlists
            .iter()
            .find(|playlist| playlist.id.as_raw() == id)
            .map(|playlist| playlist.id.clone())
            .ok_or_else(|| "This playlist is no longer in the selected library.".into())
    }

    fn track_ids_for_edit(&self, ids: &[i64]) -> Result<Vec<::musikcore::TrackId>> {
        ids.iter()
            .map(|&id| self.library().track_id_from_raw(id).map_err(|error| error.to_string()))
            .collect()
    }

    pub fn create_playlist(&mut self, name: &str, ids: &[i64], message: &str) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        let tracks = self.track_ids_for_edit(ids)?;
        self.request(
            Kind::Write(message.into()),
            |c, done| {
                if let Some(source) = &c.browse.source {
                    c.library().create_source_playlist(c.core(), source, name, &tracks, done)
                } else {
                    c.library().create_playlist(c.core(), name, &tracks, done)
                }
            },
            |_| Payload::Written,
        )?;
        Ok(())
    }
    pub fn append_tracks(&mut self, playlist: i64, ids: &[i64], notify: bool) -> Result<()> {
        if self.writing() {
            return Err("Wait for the current playlist edit to finish.".into());
        }
        if !self.manual_target(playlist) {
            return Err("Choose a manual playlist.".into());
        }
        let message = if notify {
            format!("Added to {}.", self.playlist_name(playlist))
        } else {
            String::new()
        };
        let playlist = self.playlist_id(playlist)?;
        let tracks = self.track_ids_for_edit(ids)?;
        self.request(
            Kind::Write(message),
            |c, done| c.library().append_playlist(c.core(), &playlist, &tracks, done),
            |_| Payload::Written,
        )?;
        Ok(())
    }
    #[cfg(feature = "checks")]
    pub fn append(&mut self, playlist: i64, track: i64) -> Result<()> {
        self.append_tracks(playlist, &[track], true)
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
    #[cfg(feature = "checks")]
    pub fn remove(&mut self, row: usize) -> Result<()> {
        self.remove_rows(&[row])
    }
    fn playback(&self) -> Result<Rc<RefCell<::musikcore::Playback>>> {
        self.playback.upgrade().ok_or_else(|| "Playback session is closed.".into())
    }

    pub fn update_player(&mut self) {
        let Some(playback) = self.playback.upgrade() else {
            return;
        };
        if let Ok(playback_state) = playback.borrow().state() {
            self.playback_state = playback_state;
        }
        self.playing = playback
            .borrow()
            .current_metadata()
            .ok()
            .and_then(|page| {
                let row = page.row(0)?;
                let text = |key| row.get_named(key).ok().flatten().unwrap_or_default().to_owned();
                Some(Row {
                    id: row.id(),
                    source_id: text(track_fields::SOURCE_ID).parse().ok(),
                    title: text(track_fields::TITLE),
                    artist: text(track_fields::ARTIST),
                    album: text(track_fields::ALBUM),
                    duration: text(track_fields::DURATION).parse().unwrap_or(0.0),
                    genre: text(track_fields::GENRE),
                })
            })
            .unwrap_or_default();
        self.playback_key =
            playback.borrow().current_track().and_then(|track| track.library()).ok().and_then(
                |origin| {
                    if origin.same_library(&self.local) {
                        Some(Self::local_key())
                    } else if self
                        .remote_library
                        .as_ref()
                        .is_some_and(|remote| origin.same_library(remote))
                    {
                        Some(self.remote_key.clone())
                    } else {
                        None
                    }
                },
            );
    }

    fn update_cover(&mut self) -> Result<()> {
        let identity =
            (self.playback_key.clone(), self.playing.album.clone(), self.playing.artist.clone());
        if identity == self.artwork.track {
            return Ok(());
        }
        self.artwork.track = identity;
        self.artwork.revision += 1;
        self.artwork.id = 0;
        self.artwork.pending = false;
        self.artwork.texture = None;
        self.artwork.library = None;
        if self.playing.id == 0 {
            return Ok(());
        }
        /* artwork follows the playing track's library, even while browsing
        another source. IDs must never cross library generations. */
        let Ok(track) = self.playback()?.borrow().current_track() else {
            return Ok(());
        };
        self.artwork.library = Some(track.library().map_err(|error| error.to_string())?);
        let epoch = self.artwork.revision;
        self.request(
            Kind::CoverId(epoch),
            move |c, done| track.read(c.core(), &[track_fields::THUMBNAIL_ID], done),
            |page| {
                Payload::CoverId(
                    page.row(0)
                        .and_then(|row| row.get(0).ok().flatten())
                        .and_then(|value| value.parse().ok())
                        .unwrap_or(0),
                )
            },
        )?;
        Ok(())
    }
    fn request_cover(&mut self, ui: &egui::Context, id: i64) -> Result<()> {
        if id <= 0 {
            return Ok(());
        }
        self.artwork.id = id;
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
        self.artwork.key = key;
        if let Some(key) = &self.artwork.key {
            self.artwork.cache.read(key, self.artwork.revision, id, ui);
        } else {
            self.fetch_cover(id, self.artwork.revision)?;
        }
        self.artwork.pending = true;
        Ok(())
    }
    fn fetch_cover(&mut self, id: i64, epoch: u64) -> Result<()> {
        self.request(
            Kind::Thumbnail(id, epoch),
            |c, done| {
                c.artwork.library.as_ref().expect("artwork library").thumbnail(c.core(), id, done)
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
impl Drop for Library {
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
