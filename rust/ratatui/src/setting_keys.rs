use musikcore::SettingKey;

pub const ASYNC_TRACK_LIST_QUERIES: SettingKey<bool> = SettingKey::boolean("AsyncTrackListQueries");
pub const AUDDIO_API_TOKEN: SettingKey<String> = SettingKey::text("AuddioApiToken");
pub const INDEXER_LOG_ENABLED: SettingKey<bool> = SettingKey::boolean("IndexerLogEnabled");
pub const INDEXER_THREAD_COUNT: SettingKey<i32> = SettingKey::integer("IndexerThreadCount");
pub const INDEXER_TRANSACTION_INTERVAL: SettingKey<i32> =
    SettingKey::integer("IndexerTransactionInterval");
pub const PLAYBACK_TRACK_QUERY_TIMEOUT_MS: SettingKey<i32> =
    SettingKey::integer("PlaybackTrackQueryTimeoutMs");
pub const REMOTE_LIBRARY_CONNECT_LOCAL: SettingKey<bool> =
    SettingKey::boolean("RemoteLibraryConnectLocal");
pub const REMOTE_LIBRARY_HOSTNAME: SettingKey<String> = SettingKey::text("RemoteLibraryHostname");
pub const REMOTE_LIBRARY_HTTP_PORT: SettingKey<i32> = SettingKey::integer("RemoteLibraryHttpPort");
pub const REMOTE_LIBRARY_HTTP_TLS: SettingKey<bool> = SettingKey::boolean("RemoteLibraryHttpTls");
pub const REMOTE_LIBRARY_IGNORE_VERSION_MISMATCH: SettingKey<i32> =
    SettingKey::integer("RemoteLibraryIgnoreVersionMismatch");
pub const REMOTE_LIBRARY_LATENCY_TIMEOUT_MS: SettingKey<i32> =
    SettingKey::integer("RemoteLibraryLatencyTimeoutMs");
pub const REMOTE_LIBRARY_PASSWORD: SettingKey<String> = SettingKey::text("RemoteLibraryPassword");
pub const REMOTE_LIBRARY_TLS_WARNING_SUPPRESSED: SettingKey<bool> =
    SettingKey::boolean("RemoteLibraryTlsWarningSuppressed");
pub const REMOTE_LIBRARY_TRANSCODER_BITRATE: SettingKey<i32> =
    SettingKey::integer("RemoteLibraryTranscoderBitrate");
pub const REMOTE_LIBRARY_TRANSCODER_ENABLED: SettingKey<bool> =
    SettingKey::boolean("RemoteLibraryTranscoderEnabled");
pub const REMOTE_LIBRARY_TRANSCODER_FORMAT: SettingKey<String> =
    SettingKey::text("RemoteLibraryTranscoderFormat");
pub const REMOTE_LIBRARY_VIEWED: SettingKey<bool> = SettingKey::boolean("RemoteLibraryViewed");
pub const REMOTE_LIBRARY_WSS_PORT: SettingKey<i32> = SettingKey::integer("RemoteLibraryWssPort");
pub const REMOTE_LIBRARY_WSS_TLS: SettingKey<bool> = SettingKey::boolean("RemoteLibraryWssTls");
pub const REMOVE_MISSING_FILES: SettingKey<bool> = SettingKey::boolean("RemoveMissingFiles");
pub const RESUME_PLAYBACK_ON_STARTUP: SettingKey<bool> =
    SettingKey::boolean("ResumePlaybackOnStartup");
pub const SAVE_SESSION_ON_EXIT: SettingKey<bool> = SettingKey::boolean("SaveSessionOnExit");
pub const SYNC_ON_STARTUP: SettingKey<bool> = SettingKey::boolean("SyncOnStartup");
