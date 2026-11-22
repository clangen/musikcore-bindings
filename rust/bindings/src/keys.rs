use crate::ffi;

/* the installed C header is authoritative. strip its terminating NUL at
compile time rather than duplicating key strings in the maintained wrapper. */
const fn key(bytes: &[u8]) -> &str {
    let (value, _) = bytes.split_at(bytes.len() - 1);
    match std::str::from_utf8(value) {
        Ok(value) => value,
        Err(_) => panic!("musikcore key is not UTF-8"),
    }
}

/// Keys understood by the native preference stores.
pub mod preference_keys {
    use super::{ffi, key};

    /// Key for async track list queries.
    pub const ASYNC_TRACK_LIST_QUERIES: &str = key(ffi::MC_PREFERENCE_KEY_ASYNC_TRACK_LIST_QUERIES);

    /// Key for auddio api token.
    pub const AUDDIO_API_TOKEN: &str = key(ffi::MC_PREFERENCE_KEY_AUDDIO_API_TOKEN);

    /// Key for indexer log enabled.
    pub const INDEXER_LOG_ENABLED: &str = key(ffi::MC_PREFERENCE_KEY_INDEXER_LOG_ENABLED);

    /// Key for indexer thread count.
    pub const INDEXER_THREAD_COUNT: &str = key(ffi::MC_PREFERENCE_KEY_INDEXER_THREAD_COUNT);

    /// Key for indexer transaction interval.
    pub const INDEXER_TRANSACTION_INTERVAL: &str =
        key(ffi::MC_PREFERENCE_KEY_INDEXER_TRANSACTION_INTERVAL);

    /// Key for playback track query timeout ms.
    pub const PLAYBACK_TRACK_QUERY_TIMEOUT_MS: &str =
        key(ffi::MC_PREFERENCE_KEY_PLAYBACK_TRACK_QUERY_TIMEOUT_MS);

    /// Key for remote library hostname.
    pub const REMOTE_LIBRARY_HOSTNAME: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_HOSTNAME);

    /// Key for remote library http port.
    pub const REMOTE_LIBRARY_HTTP_PORT: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_HTTP_PORT);

    /// Key for remote library http tls.
    pub const REMOTE_LIBRARY_HTTP_TLS: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_HTTP_TLS);

    /// Key for remote library ignore version mismatch.
    pub const REMOTE_LIBRARY_IGNORE_VERSION_MISMATCH: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_IGNORE_VERSION_MISMATCH);

    /// Key for remote library latency timeout ms.
    pub const REMOTE_LIBRARY_LATENCY_TIMEOUT_MS: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_LATENCY_TIMEOUT_MS);

    /// Key for remote library password.
    pub const REMOTE_LIBRARY_PASSWORD: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_PASSWORD);

    /// Key for remote library tls warning suppressed.
    pub const REMOTE_LIBRARY_TLS_WARNING_SUPPRESSED: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_TLS_WARNING_SUPPRESSED);

    /// Key for remote library transcoder bitrate.
    pub const REMOTE_LIBRARY_TRANSCODER_BITRATE: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_TRANSCODER_BITRATE);

    /// Key for remote library transcoder enabled.
    pub const REMOTE_LIBRARY_TRANSCODER_ENABLED: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_TRANSCODER_ENABLED);

    /// Key for remote library transcoder format.
    pub const REMOTE_LIBRARY_TRANSCODER_FORMAT: &str =
        key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_TRANSCODER_FORMAT);

    /// Key for remote library viewed.
    pub const REMOTE_LIBRARY_VIEWED: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_VIEWED);

    /// Key for remote library wss port.
    pub const REMOTE_LIBRARY_WSS_PORT: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_WSS_PORT);

    /// Key for remote library wss tls.
    pub const REMOTE_LIBRARY_WSS_TLS: &str = key(ffi::MC_PREFERENCE_KEY_REMOTE_LIBRARY_WSS_TLS);

    /// Key for remove missing files.
    pub const REMOVE_MISSING_FILES: &str = key(ffi::MC_PREFERENCE_KEY_REMOVE_MISSING_FILES);

    /// Key for resume playback on startup.
    pub const RESUME_PLAYBACK_ON_STARTUP: &str =
        key(ffi::MC_PREFERENCE_KEY_RESUME_PLAYBACK_ON_STARTUP);

    /// Key for save session on exit.
    pub const SAVE_SESSION_ON_EXIT: &str = key(ffi::MC_PREFERENCE_KEY_SAVE_SESSION_ON_EXIT);

    /// Key for sync on startup.
    pub const SYNC_ON_STARTUP: &str = key(ffi::MC_PREFERENCE_KEY_SYNC_ON_STARTUP);
}

/// Built-in metadata keys. Catalogs can also expose additional tag keys.
pub mod track_fields {
    use super::{ffi, key};

    /// Key for id.
    pub const ID: &str = key(ffi::MC_TRACK_FIELD_ID);

    /// Key for title.
    pub const TITLE: &str = key(ffi::MC_TRACK_FIELD_TITLE);

    /// Key for track.
    pub const TRACK: &str = key(ffi::MC_TRACK_FIELD_TRACK);

    /// Key for disc.
    pub const DISC: &str = key(ffi::MC_TRACK_FIELD_DISC);

    /// Key for bpm.
    pub const BPM: &str = key(ffi::MC_TRACK_FIELD_BPM);

    /// Key for duration.
    pub const DURATION: &str = key(ffi::MC_TRACK_FIELD_DURATION);

    /// Key for filesize.
    pub const FILESIZE: &str = key(ffi::MC_TRACK_FIELD_FILESIZE);

    /// Key for filename.
    pub const FILENAME: &str = key(ffi::MC_TRACK_FIELD_FILENAME);

    /// Key for filetime.
    pub const FILETIME: &str = key(ffi::MC_TRACK_FIELD_FILETIME);

    /// Key for thumbnail id.
    pub const THUMBNAIL_ID: &str = key(ffi::MC_TRACK_FIELD_THUMBNAIL_ID);

    /// Key for visual genre id.
    pub const VISUAL_GENRE_ID: &str = key(ffi::MC_TRACK_FIELD_VISUAL_GENRE_ID);

    /// Key for visual artist id.
    pub const VISUAL_ARTIST_ID: &str = key(ffi::MC_TRACK_FIELD_VISUAL_ARTIST_ID);

    /// Key for album artist id.
    pub const ALBUM_ARTIST_ID: &str = key(ffi::MC_TRACK_FIELD_ALBUM_ARTIST_ID);

    /// Key for album id.
    pub const ALBUM_ID: &str = key(ffi::MC_TRACK_FIELD_ALBUM_ID);

    /// Key for path id.
    pub const PATH_ID: &str = key(ffi::MC_TRACK_FIELD_PATH_ID);

    /// Key for source id.
    pub const SOURCE_ID: &str = key(ffi::MC_TRACK_FIELD_SOURCE_ID);

    /// Key for external id.
    pub const EXTERNAL_ID: &str = key(ffi::MC_TRACK_FIELD_EXTERNAL_ID);

    /// Key for rating.
    pub const RATING: &str = key(ffi::MC_TRACK_FIELD_RATING);

    /// Key for lyrics.
    pub const LYRICS: &str = key(ffi::MC_TRACK_FIELD_LYRICS);

    /// Key for last played.
    pub const LAST_PLAYED: &str = key(ffi::MC_TRACK_FIELD_LAST_PLAYED);

    /// Key for play count.
    pub const PLAY_COUNT: &str = key(ffi::MC_TRACK_FIELD_PLAY_COUNT);

    /// Key for date added.
    pub const DATE_ADDED: &str = key(ffi::MC_TRACK_FIELD_DATE_ADDED);

    /// Key for date updated.
    pub const DATE_UPDATED: &str = key(ffi::MC_TRACK_FIELD_DATE_UPDATED);

    /// Key for album.
    pub const ALBUM: &str = key(ffi::MC_TRACK_FIELD_ALBUM);

    /// Key for artist.
    pub const ARTIST: &str = key(ffi::MC_TRACK_FIELD_ARTIST);

    /// Key for album artist.
    pub const ALBUM_ARTIST: &str = key(ffi::MC_TRACK_FIELD_ALBUM_ARTIST);

    /// Key for genre.
    pub const GENRE: &str = key(ffi::MC_TRACK_FIELD_GENRE);

    /// Key for directory.
    pub const DIRECTORY: &str = key(ffi::MC_TRACK_FIELD_DIRECTORY);
}
