use crate::{
    Context, Error, ErrorKind, Request, Result,
    context::Pending,
    error::{check, owned, string, text},
    ffi,
};
use std::{ffi::c_void, ptr};

/* each native owner has one destructor. the marker keeps thread-affine
operations on the same thread even when no context is retained. */
macro_rules! handle {
    ($name:ident, $native:ident, $destroy:ident, $doc:literal) => {
        #[doc = $doc]
        #[doc = "Move-only; not Clone, Copy, Send, or Sync. Drop releases the handle."]
        pub struct $name {
            pub(crate) raw: *mut ffi::$native,
            _thread: std::marker::PhantomData<std::rc::Rc<()>>,
        }
        impl $name {
            pub(crate) unsafe fn adopt(raw: *mut ffi::$native) -> Result<Self> {
                if raw.is_null() {
                    return Err($crate::Error::binding(
                        $crate::ErrorKind::InvalidResponse,
                        "adopt handle",
                        "successful response had no handle",
                    ));
                }
                Ok(Self {
                    raw,
                    _thread: std::marker::PhantomData,
                })
            }
            /// Access the native handle without transferring ownership.
            pub fn as_raw(&self) -> *mut ffi::$native {
                self.raw
            }
        }
        impl Drop for $name {
            fn drop(&mut self) {
                unsafe {
                    ffi::$destroy(&mut self.raw);
                }
            }
        }
    };
}
pub(crate) use handle;
handle!(
    Library,
    mc_library,
    mc_library_destroy,
    "A catalog identity. Accepted requests retain it after this handle is dropped."
);
handle!(
    TrackResult,
    mc_track_result,
    mc_track_result_destroy,
    "An ordered track selection. Membership and order stay fixed while metadata can change."
);
handle!(
    TrackRef,
    mc_track_ref,
    mc_track_ref_destroy,
    "One track in its originating catalog. Use this rather than passing an ID between catalogs."
);
handle!(
    TrackPage,
    mc_track_page,
    mc_track_page_destroy,
    "Owned metadata. Its strings can be read without copying until this page is dropped."
);

/// How search text matches metadata.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum SearchMode {
    #[default]
    /// Match a literal substring.
    Substring,
    /// Match a regular expression.
    Regex,
}

impl SearchMode {
    pub(crate) fn raw(self) -> u32 {
        match self {
            Self::Substring => ffi::MC_TRACK_SEARCH_SUBSTRING,
            Self::Regex => ffi::MC_TRACK_SEARCH_REGEX,
        }
    }
}

/// The order of tracks in a search result.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum Sort {
    #[default]
    /// Album grouping or album order.
    Album,
    /// Track title order.
    Title,
    /// Artist grouping or artist order.
    Artist,
    /// Sort by added, lowest or earliest first.
    DateAddedAscending,
    /// Sort by added, highest or latest first.
    DateAddedDescending,
    /// Sort by updated, lowest or earliest first.
    DateUpdatedAscending,
    /// Sort by updated, highest or latest first.
    DateUpdatedDescending,
    /// Sort by last played, lowest or earliest first.
    LastPlayedAscending,
    /// Sort by last played, highest or latest first.
    LastPlayedDescending,
    /// Sort by rating, lowest or earliest first.
    RatingAscending,
    /// Sort by rating, highest or latest first.
    RatingDescending,
    /// Sort by play count, lowest or earliest first.
    PlayCountAscending,
    /// Sort by play count, highest or latest first.
    PlayCountDescending,
    /// Genre grouping or genre order.
    Genre,
    /// Track duration order.
    Duration,
}

impl Sort {
    pub(crate) fn raw(self) -> u32 {
        match self {
            Self::Album => ffi::MC_TRACK_SEARCH_ALBUM,
            Self::Title => ffi::MC_TRACK_SEARCH_TITLE,
            Self::Artist => ffi::MC_TRACK_SEARCH_ARTIST,
            Self::DateAddedAscending => ffi::MC_TRACK_SEARCH_DATE_ADDED_ASC,
            Self::DateAddedDescending => ffi::MC_TRACK_SEARCH_DATE_ADDED_DESC,
            Self::DateUpdatedAscending => ffi::MC_TRACK_SEARCH_DATE_UPDATED_ASC,
            Self::DateUpdatedDescending => ffi::MC_TRACK_SEARCH_DATE_UPDATED_DESC,
            Self::LastPlayedAscending => ffi::MC_TRACK_SEARCH_LAST_PLAYED_ASC,
            Self::LastPlayedDescending => ffi::MC_TRACK_SEARCH_LAST_PLAYED_DESC,
            Self::RatingAscending => ffi::MC_TRACK_SEARCH_RATING_ASC,
            Self::RatingDescending => ffi::MC_TRACK_SEARCH_RATING_DESC,
            Self::PlayCountAscending => ffi::MC_TRACK_SEARCH_PLAY_COUNT_ASC,
            Self::PlayCountDescending => ffi::MC_TRACK_SEARCH_PLAY_COUNT_DESC,
            Self::Genre => ffi::MC_TRACK_SEARCH_GENRE,
            Self::Duration => ffi::MC_TRACK_SEARCH_DURATION,
        }
    }
}

/// Search text, matching style, and sort order. Empty text matches all tracks.
#[derive(Clone, Copy, Debug, Default)]
pub struct Search<'a> {
    /// Search text. Empty matches all visible tracks.
    pub text: &'a str,
    /// How text is matched; substring by default.
    pub mode: SearchMode,
    /// Track ordering; album order by default.
    pub sort: Sort,
}

/// Which rows and metadata keys to read. Zero limit uses the context default;
/// an empty field list requests the title. Inputs are copied before returning.
#[derive(Clone, Copy, Debug, Default)]
pub struct TrackRange<'a> {
    /// Number of rows to skip, starting at zero.
    pub offset: usize,
    /// Maximum rows to read. Zero uses the context default.
    pub limit: usize,
    /// Metadata keys in the desired output order. Empty requests title.
    pub fields: &'a [&'a str],
}

/// A host-configured catalog to select.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LibraryKind {
    /// The host's local catalog or local scan paths.
    Local,
    /// A remote server catalog.
    Remote,
}

impl LibraryKind {
    pub(crate) fn raw(self) -> u32 {
        match self {
            Self::Local => ffi::MC_LIBRARY_LOCAL,
            Self::Remote => ffi::MC_LIBRARY_REMOTE,
        }
    }
}

/// A browse column. Constraints intersect when listing other columns.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Facet {
    /// Genre grouping or genre order.
    Genre,
    /// Artist grouping or artist order.
    Artist,
    /// Album grouping or album order.
    Album,
}

impl Facet {
    fn raw(self) -> u32 {
        match self {
            Self::Genre => ffi::MC_FACET_GENRE,
            Self::Artist => ffi::MC_FACET_ARTIST,
            Self::Album => ffi::MC_FACET_ALBUM,
        }
    }
}

/// One category value; its ID belongs to the queried catalog and field.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Category {
    /// Identifier scoped to the originating catalog, driver, or plugin.
    pub id: i64,
    /// Current value, using the declared type.
    pub value: String,
}

/// A saved playlist in the queried catalog.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Playlist {
    /// Identifier scoped to the originating catalog, driver, or plugin.
    pub id: i64,
    /// Human-readable display name.
    pub name: String,
}

/// An album and its catalog-scoped cover ID. Zero means no cover.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Album {
    /// Identifier scoped to the originating catalog, driver, or plugin.
    pub id: i64,
    /// Display title.
    pub title: String,
    /// Display name of the album artist.
    pub artist: String,
    /// Catalog-scoped cover ID. Zero means no artwork.
    pub thumbnail_id: i64,
}

pub(crate) unsafe fn status<T>(
    code: i32,
    error: *const ffi::mc_error,
    operation: &'static str,
    value: impl FnOnce() -> Result<T>,
) -> Result<T> {
    if code == 0 {
        value()
    } else {
        Err(unsafe { Error::native(operation, code, error) })
    }
}
pub(crate) unsafe fn slice<'a, T>(data: *const T, count: usize) -> Result<&'a [T]> {
    if count == 0 {
        return Ok(&[]);
    }
    if data.is_null() || count > isize::MAX as usize / size_of::<T>().max(1) {
        return Err(Error::binding(
            ErrorKind::InvalidResponse,
            "read response",
            "invalid native array",
        ));
    }
    Ok(unsafe { std::slice::from_raw_parts(data, count) })
}

fn fields(values: &[&str]) -> Result<Vec<ffi::mc_string_view>> {
    values.iter().map(|s| text(s)).collect()
}

/* C transfers handle payloads but only lends diagnostics and list storage.
adopt handles before inspecting status so either branch releases them; copy
callback-scoped values before invoking the Rust closure through Pending. */
unsafe extern "C" fn result_done(
    code: i32,
    raw: *mut ffi::mc_track_result,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    let handle = if raw.is_null() {
        None
    } else {
        Some(unsafe { TrackResult::adopt(raw) })
    };
    unsafe {
        Pending::finish(data, || {
            status(code, error, "open tracks", || {
                handle.unwrap_or_else(|| TrackResult::adopt(ptr::null_mut()))
            })
        });
    }
}

unsafe extern "C" fn page_done(
    code: i32,
    raw: *mut ffi::mc_track_page,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    let handle = if raw.is_null() {
        None
    } else {
        Some(unsafe { TrackPage::adopt(raw) })
    };
    unsafe {
        Pending::finish(data, || {
            status(code, error, "read metadata", || {
                handle.unwrap_or_else(|| TrackPage::adopt(ptr::null_mut()))
            })
        });
    }
}

unsafe extern "C" fn categories_done(
    code: i32,
    entries: *const ffi::mc_category_entry,
    count: usize,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::<Vec<Category>>::finish(data, || {
            status(code, error, "list categories", || {
                slice(entries, count)?
                    .iter()
                    .map(|e| {
                        Ok(Category {
                            id: e.id,
                            value: owned(e.value)?,
                        })
                    })
                    .collect()
            })
        });
    }
}

unsafe extern "C" fn fields_done(
    code: i32,
    entries: *const ffi::mc_string_view,
    count: usize,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::<Vec<String>>::finish(data, || {
            status(code, error, "list fields", || {
                slice(entries, count)?.iter().map(|e| owned(*e)).collect()
            })
        });
    }
}

unsafe extern "C" fn playlists_done(
    code: i32,
    entries: *const ffi::mc_playlist_entry,
    count: usize,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::<Vec<Playlist>>::finish(data, || {
            status(code, error, "list playlists", || {
                slice(entries, count)?
                    .iter()
                    .map(|e| {
                        Ok(Playlist {
                            id: e.id,
                            name: owned(e.name)?,
                        })
                    })
                    .collect()
            })
        });
    }
}

unsafe extern "C" fn albums_done(
    code: i32,
    entries: *const ffi::mc_album_entry,
    count: usize,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::<Vec<Album>>::finish(data, || {
            status(code, error, "list albums", || {
                slice(entries, count)?
                    .iter()
                    .map(|e| {
                        Ok(Album {
                            id: e.id,
                            title: owned(e.title)?,
                            artist: owned(e.artist)?,
                            thumbnail_id: e.thumbnail_id,
                        })
                    })
                    .collect()
            })
        });
    }
}

unsafe extern "C" fn thumbnail_done(
    code: i32,
    image: ffi::mc_byte_view,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::finish(data, || {
            status(code, error, "read thumbnail", || Ok(slice(image.data, image.length)?.to_vec()))
        });
    }
}

unsafe extern "C" fn write_done(
    code: i32,
    id: i64,
    error: *const ffi::mc_error,
    data: *mut c_void,
) {
    unsafe {
        Pending::finish(data, || status(code, error, "write playlist", || Ok(id)));
    }
}

unsafe extern "C" fn rating_done(code: i32, error: *const ffi::mc_error, data: *mut c_void) {
    unsafe {
        Pending::finish(data, || status(code, error, "set rating", || Ok(())));
    }
}

impl Context {
    /// Retain the currently selected catalog. No selection returns NotFound.
    pub fn library(&self) -> Result<Library> {
        self.ensure_running()?;

        let mut raw = ptr::null_mut();
        check("get library", unsafe { ffi::mc_context_get_library(self.as_raw(), &mut raw) })?;
        unsafe { Library::adopt(raw) }
    }
    /// Select a catalog. Clearing is supported only without managed catalogs.
    pub fn set_library(&self, library: Option<&Library>) -> Result<()> {
        self.ensure_running()?;

        check("set library", unsafe {
            ffi::mc_context_set_library(self.as_raw(), library.map_or(ptr::null(), |l| l.raw))
        })
    }
    /// Select a host-configured catalog, including its playback connection.
    pub fn select_library(&self, kind: LibraryKind) -> Result<()> {
        self.ensure_running()?;

        check("select library", unsafe {
            ffi::mc_context_select_library(self.as_raw(), kind.raw())
        })
    }
    /// Retry the host-configured remote catalog using its saved settings.
    pub fn reconnect_remote(&self) -> Result<()> {
        self.ensure_running()?;

        check("reconnect remote", unsafe {
            ffi::mc_context_reconnect_remote_library(self.as_raw())
        })
    }
}

impl Library {
    /// Open a local database identity. This does not start an indexer or player.
    pub fn local(directory: &std::path::Path) -> Result<Self> {
        let path = directory.to_str().ok_or_else(|| {
            Error::binding(ErrorKind::InvalidUtf8, "open library", "path must be UTF-8")
        })?;

        let options = ffi::mc_library_options {
            struct_size: size_of::<ffi::mc_library_options>() as u32,
            kind: ffi::MC_LIBRARY_LOCAL,
            locator: text(path)?,
        };
        let mut raw = ptr::null_mut();
        check("open library", unsafe { ffi::mc_library_create(&options, &mut raw) })?;
        unsafe { Self::adopt(raw) }
    }
    /// Build a selection without a query. Order and duplicate IDs are preserved.
    pub fn make_tracks(&self, ids: &[i64]) -> Result<TrackResult> {
        let mut raw = ptr::null_mut();
        check("make tracks", unsafe {
            ffi::mc_library_make_track_result(self.raw, ids.as_ptr(), ids.len(), &mut raw)
        })?;
        unsafe { TrackResult::adopt(raw) }
    }
    /// Search asynchronously. `done` runs once during context dispatch or shutdown,
    /// never before this method returns. Dropping Request does not cancel it.
    pub fn search(
        &self,
        context: &Context,
        search: Search<'_>,
        done: impl FnOnce(Result<TrackResult>) + 'static,
    ) -> Result<Request> {
        let options = ffi::mc_track_search {
            struct_size: size_of::<ffi::mc_track_search>() as u32,
            text: text(search.text)?,
            mode: search.mode.raw(),
            order: search.sort.raw(),
        };
        context.submit("search tracks", done, |data, id| unsafe {
            ffi::mc_library_open_track_search_async(
                context.as_raw(),
                self.raw,
                &options,
                Some(result_done),
                data,
                id,
            )
        })
    }
    /// Read a metadata page matching a title substring. `done` runs on dispatch;
    /// the page owns its text after the callback returns.
    pub fn query(
        &self,
        context: &Context,
        search: &str,
        range: TrackRange<'_>,
        done: impl FnOnce(Result<TrackPage>) + 'static,
    ) -> Result<Request> {
        let keys = fields(range.fields)?;

        let query = ffi::mc_track_query {
            struct_size: size_of::<ffi::mc_track_query>() as u32,
            search: text(search)?,
            fields: keys.as_ptr(),
            field_count: keys.len(),
            offset: range.offset,
            limit: range.limit,
            flags: 0,
        };
        context.submit("query tracks", done, |data, id| unsafe {
            ffi::mc_library_query_tracks_async(
                context.as_raw(),
                self.raw,
                &query,
                Some(page_done),
                data,
                id,
            )
        })
    }
    /// Open a saved playlist, preserving order and repeated tracks.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn playlist(
        &self,
        context: &Context,
        playlist: i64,
        done: impl FnOnce(Result<TrackResult>) + 'static,
    ) -> Result<Request> {
        context.submit("playlist", done, |data, id| unsafe {
            ffi::mc_library_open_playlist_async(
                context.as_raw(),
                self.raw,
                playlist,
                Some(result_done),
                data,
                id,
            )
        })
    }
    /// Open tracks belonging to a category in this catalog.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn category(
        &self,
        context: &Context,
        field: &str,
        category: i64,
        sort: Sort,
        done: impl FnOnce(Result<TrackResult>) + 'static,
    ) -> Result<Request> {
        let field = text(field)?;
        context.submit("category", done, |data, id| unsafe {
            ffi::mc_library_open_category_async(
                context.as_raw(),
                self.raw,
                field,
                category,
                sort.raw(),
                Some(result_done),
                data,
                id,
            )
        })
    }
    /// Open the ordered tracks below a directory.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn directory(
        &self,
        context: &Context,
        directory: &str,
        done: impl FnOnce(Result<TrackResult>) + 'static,
    ) -> Result<Request> {
        let directory = text(directory)?;
        context.submit("directory", done, |data, id| unsafe {
            ffi::mc_library_open_directory_async(
                context.as_raw(),
                self.raw,
                directory,
                Some(result_done),
                data,
                id,
            )
        })
    }
    /// List metadata keys available for browsing.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn category_fields(
        &self,
        context: &Context,
        done: impl FnOnce(Result<Vec<String>>) + 'static,
    ) -> Result<Request> {
        context.submit("category fields", done, |data, id| unsafe {
            ffi::mc_library_list_category_fields_async(
                context.as_raw(),
                self.raw,
                Some(fields_done),
                data,
                id,
            )
        })
    }
    /// List values of a metadata key matching the supplied text.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn categories(
        &self,
        context: &Context,
        field: &str,
        filter: &str,
        mode: SearchMode,
        done: impl FnOnce(Result<Vec<Category>>) + 'static,
    ) -> Result<Request> {
        let field = text(field)?;

        let filter = text(filter)?;
        context.submit("categories", done, |data, id| unsafe {
            ffi::mc_library_list_categories_async(
                context.as_raw(),
                self.raw,
                field,
                filter,
                mode.raw(),
                Some(categories_done),
                data,
                id,
            )
        })
    }
    /// List browse choices within the intersection of the supplied selections.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn facets(
        &self,
        context: &Context,
        field: Facet,
        search: &str,
        selections: &[(Facet, i64)],
        done: impl FnOnce(Result<Vec<Category>>) + 'static,
    ) -> Result<Request> {
        let search = text(search)?;

        let selections: Vec<_> = selections
            .iter()
            .map(|(field, id)| ffi::mc_facet_selection {
                field: field.raw(),
                id: *id,
            })
            .collect();
        context.submit("facets", done, |data, id| unsafe {
            ffi::mc_library_list_facets_async(
                context.as_raw(),
                self.raw,
                field.raw(),
                search,
                selections.as_ptr(),
                selections.len(),
                Some(categories_done),
                data,
                id,
            )
        })
    }
    /// List albums matching a substring, including their cover IDs.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn albums(
        &self,
        context: &Context,
        filter: &str,
        done: impl FnOnce(Result<Vec<Album>>) + 'static,
    ) -> Result<Request> {
        let filter = text(filter)?;
        context.submit("albums", done, |data, id| unsafe {
            ffi::mc_library_list_albums_async(
                context.as_raw(),
                self.raw,
                filter,
                Some(albums_done),
                data,
                id,
            )
        })
    }
    /// Read encoded artwork. Missing covers return NotFound.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn thumbnail(
        &self,
        context: &Context,
        thumbnail: i64,
        done: impl FnOnce(Result<Vec<u8>>) + 'static,
    ) -> Result<Request> {
        context.submit("thumbnail", done, |data, id| unsafe {
            ffi::mc_library_read_thumbnail_async(
                context.as_raw(),
                self.raw,
                thumbnail,
                Some(thumbnail_done),
                data,
                id,
            )
        })
    }
    /// List saved playlists with independently owned names.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn playlists(
        &self,
        context: &Context,
        done: impl FnOnce(Result<Vec<Playlist>>) + 'static,
    ) -> Result<Request> {
        context.submit("playlists", done, |data, id| unsafe {
            ffi::mc_library_list_playlists_async(
                context.as_raw(),
                self.raw,
                Some(playlists_done),
                data,
                id,
            )
        })
    }
    /// Create a playlist with ID zero, or replace an existing one. Order and duplicates are preserved.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn save_playlist(
        &self,
        context: &Context,
        playlist: i64,
        name: &str,
        tracks: &[i64],
        done: impl FnOnce(Result<i64>) + 'static,
    ) -> Result<Request> {
        let name = text(name)?;
        context.submit("save playlist", done, |data, id| unsafe {
            ffi::mc_library_save_playlist_async(
                context.as_raw(),
                self.raw,
                playlist,
                name,
                tracks.as_ptr(),
                tracks.len(),
                Some(write_done),
                data,
                id,
            )
        })
    }
    /// Rename a playlist. For OutcomeUnknown, reread before retrying.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn rename_playlist(
        &self,
        context: &Context,
        playlist: i64,
        name: &str,
        done: impl FnOnce(Result<i64>) + 'static,
    ) -> Result<Request> {
        let name = text(name)?;
        context.submit("rename playlist", done, |data, id| unsafe {
            ffi::mc_library_rename_playlist_async(
                context.as_raw(),
                self.raw,
                playlist,
                name,
                Some(write_done),
                data,
                id,
            )
        })
    }
    /// Delete a saved playlist. For OutcomeUnknown, reread before retrying.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn delete_playlist(
        &self,
        context: &Context,
        playlist: i64,
        done: impl FnOnce(Result<i64>) + 'static,
    ) -> Result<Request> {
        context.submit("delete playlist", done, |data, id| unsafe {
            ffi::mc_library_delete_playlist_async(
                context.as_raw(),
                self.raw,
                playlist,
                Some(write_done),
                data,
                id,
            )
        })
    }
    /// Append tracks in order, retaining duplicates. For OutcomeUnknown, reread before retrying.
    /// Accepted callbacks run once during context dispatch or shutdown.
    pub fn append_playlist(
        &self,
        context: &Context,
        playlist: i64,
        tracks: &[i64],
        done: impl FnOnce(Result<i64>) + 'static,
    ) -> Result<Request> {
        context.submit("append playlist", done, |data, id| unsafe {
            ffi::mc_library_append_playlist_async(
                context.as_raw(),
                self.raw,
                playlist,
                tracks.as_ptr(),
                tracks.len(),
                Some(write_done),
                data,
                id,
            )
        })
    }
}

impl TrackResult {
    /// Number of tracks, including repeated IDs.
    pub fn len(&self) -> usize {
        unsafe { ffi::mc_track_result_get_count(self.raw) }
    }
    /// Whether the selection has no tracks.
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
    /// Track ID at a row, or None if the row is out of bounds.
    pub fn id(&self, row: usize) -> Option<i64> {
        (row < self.len()).then(|| unsafe { ffi::mc_track_result_get_id(self.raw, row) })
    }
    /// Iterate in selection order without allocating an ID vector.
    pub fn ids(&self) -> impl ExactSizeIterator<Item = i64> + '_ {
        (0..self.len()).map(|i| unsafe { ffi::mc_track_result_get_id(self.raw, i) })
    }
    /// Whether a grouped sort starts a new album at this row.
    pub fn starts_album(&self, row: usize) -> bool {
        unsafe { ffi::mc_track_result_starts_album(self.raw, row) }
    }
    /// Album group duration; zero for rows that do not begin a group.
    pub fn album_duration(&self, row: usize) -> std::time::Duration {
        std::time::Duration::from_secs(unsafe {
            ffi::mc_track_result_get_album_duration(self.raw, row)
        })
    }
    /// Retain a track identity independently of this selection.
    pub fn track(&self, row: usize) -> Result<TrackRef> {
        let mut raw = ptr::null_mut();
        check("get track", unsafe { ffi::mc_track_result_get_ref(self.raw, row, &mut raw) })?;
        unsafe { TrackRef::adopt(raw) }
    }
    /// Read current metadata on dispatch. Removed tracks keep their IDs but
    /// have no values. The accepted request retains this selection.
    pub fn read(
        &self,
        context: &Context,
        range: TrackRange<'_>,
        done: impl FnOnce(Result<TrackPage>) + 'static,
    ) -> Result<Request> {
        let keys = fields(range.fields)?;

        let range = ffi::mc_track_range {
            struct_size: size_of::<ffi::mc_track_range>() as u32,
            offset: range.offset,
            limit: range.limit,
            fields: keys.as_ptr(),
            field_count: keys.len(),
        };
        context.submit("read tracks", done, |data, id| unsafe {
            ffi::mc_track_result_read_async(
                context.as_raw(),
                self.raw,
                &range,
                Some(page_done),
                data,
                id,
            )
        })
    }
}

impl TrackRef {
    /// ID in this track's catalog, not a globally unique ID.
    pub fn id(&self) -> i64 {
        unsafe { ffi::mc_track_ref_get_id(self.raw) }
    }
    /// Retain this track's originating catalog.
    pub fn library(&self) -> Result<Library> {
        let mut raw = ptr::null_mut();
        check("get track library", unsafe { ffi::mc_track_ref_get_library(self.raw, &mut raw) })?;
        unsafe { Library::adopt(raw) }
    }
    /// Read metadata on dispatch; a missing or hidden track returns NotFound.
    pub fn read(
        &self,
        context: &Context,
        keys: &[&str],
        done: impl FnOnce(Result<TrackPage>) + 'static,
    ) -> Result<Request> {
        let keys = fields(keys)?;
        context.submit("read track", done, |data, id| unsafe {
            ffi::mc_track_ref_read_async(
                context.as_raw(),
                self.raw,
                keys.as_ptr(),
                keys.len(),
                Some(page_done),
                data,
                id,
            )
        })
    }
    /// Set a rating from zero to five; zero clears it. Completes on dispatch.
    pub fn set_rating(
        &self,
        context: &Context,
        rating: u32,
        done: impl FnOnce(Result<()>) + 'static,
    ) -> Result<Request> {
        context.submit("set rating", done, |data, id| unsafe {
            ffi::mc_track_set_rating_async(
                context.as_raw(),
                self.raw,
                rating,
                Some(rating_done),
                data,
                id,
            )
        })
    }
}

impl TrackPage {
    /// Number of metadata rows returned.
    pub fn len(&self) -> usize {
        unsafe { ffi::mc_track_page_get_count(self.raw) }
    }
    /// Whether this page has no rows.
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
    /// Number of requested metadata keys.
    pub fn field_count(&self) -> usize {
        unsafe { ffi::mc_track_page_get_field_count(self.raw) }
    }
    /// A requested key, without copying. Invalid indices return None.
    pub fn field_name(&self, field: usize) -> Result<Option<&str>> {
        unsafe { string(ffi::mc_track_page_get_field_name(self.raw, field)) }
    }
    /// Find a requested key by name without allocating or copying strings.
    pub fn field_index(&self, key: &str) -> Result<Option<usize>> {
        for field in 0..self.field_count() {
            if self.field_name(field)? == Some(key) {
                return Ok(Some(field));
            }
        }

        Ok(None)
    }

    /// A view into this page, or None for an invalid row.
    pub fn row(&self, index: usize) -> Option<TrackRow<'_>> {
        (index < self.len()).then_some(TrackRow {
            page: self,
            index,
        })
    }
    /// Iterate rows without copying their metadata.
    pub fn rows(&self) -> impl ExactSizeIterator<Item = TrackRow<'_>> {
        (0..self.len()).map(|index| TrackRow {
            page: self,
            index,
        })
    }
}

/// A view into a page. Copying it copies no strings. It cannot outlive its page.
///
/// ```compile_fail
/// # fn invalid(page: musikcore::TrackPage) {
/// let row = page.row(0).unwrap();
/// drop(page);
/// println!("{:?}", row.get(0));
/// # }
/// ```
#[derive(Clone, Copy)]
pub struct TrackRow<'a> {
    page: &'a TrackPage,
    index: usize,
}

impl<'a> TrackRow<'a> {
    /// ID in the page's originating catalog.
    pub fn id(self) -> i64 {
        unsafe { ffi::mc_track_page_get_id(self.page.raw, self.index) }
    }
    /// First value of a key. Missing is None; empty text is Some("").
    pub fn get(self, field: usize) -> Result<Option<&'a str>> {
        self.value(field, 0)
    }
    /// Read the first value by metadata key, rather than its requested position.
    /// Unknown keys and missing values return None; no strings are copied.
    pub fn get_named(self, key: &str) -> Result<Option<&'a str>> {
        match self.page.field_index(key)? {
            Some(field) => self.get(field),
            None => Ok(None),
        }
    }

    /// Number of values for a key; zero means missing or invalid.
    pub fn value_count(self, field: usize) -> usize {
        unsafe { ffi::mc_track_page_get_value_count(self.page.raw, self.index, field) }
    }
    /// Read one value without copying. Invalid indices return None.
    pub fn value(self, field: usize, value: usize) -> Result<Option<&'a str>> {
        unsafe { string(ffi::mc_track_page_get_string_at(self.page.raw, self.index, field, value)) }
    }
}
