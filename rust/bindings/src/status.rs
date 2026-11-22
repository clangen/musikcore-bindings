use crate::{
    Context, Result,
    error::{check, owned},
    ffi,
};
use std::{ffi::c_void, ptr};
/// Selected catalog type, including an empty selection.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SelectedLibrary {
    /// No selection or failure is present.
    None,
    /// The host's local catalog or local scan paths.
    Local,
    /// A remote server catalog.
    Remote,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// Connectivity of the selected catalog.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LibraryConnection {
    /// No connection is active.
    Disconnected,
    /// A connection attempt is in progress.
    Connecting,
    /// The server connection is usable.
    Connected,
    /// The server rejected authentication.
    AuthenticationFailed,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// Reason for the last selected remote catalog connection failure.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LibraryConnectionError {
    /// No selection or failure is present.
    None,
    /// The operation or connection failed.
    Failed,
    /// The Rust owner has stopped or closed its native runtime.
    Closed,
    /// The server rejected the password.
    InvalidPassword,
    /// The server major/minor version is incompatible with this client.
    IncompatibleVersion,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// An owned status snapshot. Endpoint and server_version remain valid after
/// this call and can be shown when a server rejects the client's version.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct LibraryStatus {
    /// The category of this result.
    pub kind: SelectedLibrary,
    /// Selected catalog connectivity.
    pub connection: LibraryConnection,
    /// Last selected remote connection failure, if any.
    pub error: LibraryConnectionError,
    /// Whether the selected catalog has a configuration.
    pub configured: bool,
    /// Remote endpoint; empty for local catalogs.
    pub endpoint: String,
    /// Version reported by the remote server, when available.
    pub server_version: String,
}

unsafe extern "C" fn read(data: *mut c_void, value: *const ffi::mc_library_status) {
    let value = unsafe { &*value };
    let result = (|| unsafe {
        Ok(LibraryStatus {
            kind: match value.kind {
                ffi::MC_LIBRARY_LOCAL => SelectedLibrary::Local,
                ffi::MC_LIBRARY_REMOTE => SelectedLibrary::Remote,
                ffi::MC_LIBRARY_NONE => SelectedLibrary::None,
                v => SelectedLibrary::Unknown(v),
            },
            connection: match value.state {
                ffi::MC_LIBRARY_DISCONNECTED => LibraryConnection::Disconnected,
                ffi::MC_LIBRARY_CONNECTING => LibraryConnection::Connecting,
                ffi::MC_LIBRARY_CONNECTED => LibraryConnection::Connected,
                ffi::MC_LIBRARY_AUTHENTICATION_FAILED => LibraryConnection::AuthenticationFailed,
                v => LibraryConnection::Unknown(v),
            },
            error: match value.error {
                ffi::MC_LIBRARY_CONNECTION_OK => LibraryConnectionError::None,
                ffi::MC_LIBRARY_CONNECTION_FAILED => LibraryConnectionError::Failed,
                ffi::MC_LIBRARY_CONNECTION_CLOSED => LibraryConnectionError::Closed,
                ffi::MC_LIBRARY_CONNECTION_INVALID_PASSWORD => {
                    LibraryConnectionError::InvalidPassword
                }
                ffi::MC_LIBRARY_CONNECTION_INCOMPATIBLE_VERSION => {
                    LibraryConnectionError::IncompatibleVersion
                }
                v => LibraryConnectionError::Unknown(v),
            },
            configured: value.configured,
            endpoint: owned(value.endpoint)?,
            server_version: owned(value.server_version)?,
        })
    })();
    unsafe {
        *data.cast::<Result<Option<LibraryStatus>>>() = result.map(Some);
    }
}

impl Context {
    /// Read the selected catalog's connection details without starting a
    /// connection or changing the selection. Strings are copied into the result.
    pub fn library_status(&self) -> Result<LibraryStatus> {
        self.ensure_running()?;

        let mut out = Ok(None);
        check("read library status", unsafe {
            ffi::mc_context_read_library_status(
                self.as_raw(),
                Some(read),
                ptr::from_mut(&mut out).cast(),
            )
        })?;
        out?.ok_or_else(|| {
            crate::Error::binding(
                crate::ErrorKind::InvalidResponse,
                "read library status",
                "missing inline result",
            )
        })
    }
}
