use crate::{
    Context, Error, ErrorKind, Result,
    error::{check, owned, text},
    ffi,
};
use std::{ffi::c_void, ptr};
/// Server settings. Defaults leave listeners disabled; enabling them is an
/// explicit host choice. Debug is omitted to avoid printing the password.
#[derive(Clone, PartialEq)]
pub struct ServerConfiguration {
    /// Whether the metadata listener is enabled.
    pub metadata_enabled: bool,
    /// Whether the audio listener is enabled.
    pub audio_enabled: bool,
    /// Whether listeners bind using IPv6.
    pub ipv6: bool,
    /// Whether audio transcoding is synchronous.
    pub synchronous_transcoding: bool,
    /// Metadata listener port. Must be nonzero.
    pub metadata_port: u16,
    /// Audio listener port. Must be nonzero.
    pub audio_port: u16,
    /// Maximum cached transcodes. Zero disables caching.
    pub cache_count: i32,
    /// Maximum concurrent transcodes. Zero disables transcoding.
    pub active_transcode_limit: i32,
    /// Authentication password, copied at creation or configuration.
    pub password: String,
}

impl Default for ServerConfiguration {
    fn default() -> Self {
        Self {
            metadata_enabled: false,
            audio_enabled: false,
            ipv6: false,
            synchronous_transcoding: false,
            metadata_port: ffi::MC_SERVER_DEFAULT_METADATA_PORT as u16,
            audio_port: ffi::MC_SERVER_DEFAULT_AUDIO_PORT as u16,
            cache_count: ffi::MC_SERVER_DEFAULT_CACHE_COUNT as i32,
            active_transcode_limit: ffi::MC_SERVER_DEFAULT_ACTIVE_TRANSCODE_LIMIT as i32,
            password: String::new(),
        }
    }
}

unsafe extern "C" fn configuration(data: *mut c_void, value: *const ffi::mc_server_configuration) {
    let value = unsafe { &*value };
    let result = unsafe { owned(value.password) }.map(|password| ServerConfiguration {
        metadata_enabled: value.metadata_enabled,
        audio_enabled: value.audio_enabled,
        ipv6: value.ipv6,
        synchronous_transcoding: value.synchronous_transcoding,
        metadata_port: value.metadata_port,
        audio_port: value.audio_port,
        cache_count: value.cache_count,
        active_transcode_limit: value.active_transcode_limit,
        password,
    });
    unsafe {
        *data.cast::<Result<ServerConfiguration>>() = result;
    }
}

/// Configure the optional server plugin. Not Clone or Copy. Unsupported means
/// the plugin is unavailable, rather than an empty or default configuration.
pub struct Server<'a> {
    context: &'a Context,
}

impl Context {
    /// Access server controls without enabling any listeners.
    pub fn server(&self) -> Server<'_> {
        Server {
            context: self,
        }
    }
}

impl Server<'_> {
    /// Read an owned configuration, including its authentication password.
    pub fn configuration(&self) -> Result<ServerConfiguration> {
        self.context.ensure_running()?;

        let mut out =
            Err(Error::binding(ErrorKind::InvalidResponse, "read server", "missing inline result"));
        check("read server", unsafe {
            ffi::mc_server_read_configuration(Some(configuration), ptr::from_mut(&mut out).cast())
        })?;
        out
    }
    /// Validate, persist, and reload the server. This can open network listeners
    /// when the supplied configuration enables them.
    pub fn configure(&mut self, configuration: &ServerConfiguration) -> Result<()> {
        self.context.ensure_running()?;

        let value = ffi::mc_server_configuration {
            metadata_enabled: configuration.metadata_enabled,
            audio_enabled: configuration.audio_enabled,
            ipv6: configuration.ipv6,
            synchronous_transcoding: configuration.synchronous_transcoding,
            metadata_port: configuration.metadata_port,
            audio_port: configuration.audio_port,
            cache_count: configuration.cache_count,
            active_transcode_limit: configuration.active_transcode_limit,
            password: text(&configuration.password)?,
        };
        check("configure server", unsafe { ffi::mc_server_configure(&value) })
    }
}
