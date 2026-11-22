use crate::context::{State, live};
use crate::{Context, Error, ErrorKind, Result, error::check, ffi};
use std::{
    cell::RefCell,
    ffi::c_void,
    ptr,
    rc::{Rc, Weak},
};

/// A saved playlist change. Its ID belongs to the managed local catalog.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PlaylistEvent {
    /// The playlist's ordered track contents changed.
    ContentsChanged,
    /// A playlist was created.
    Created,
    /// A playlist was renamed.
    Renamed,
    /// A playlist was deleted.
    Deleted,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// A service change delivered by Context::dispatch. Reread the corresponding
/// service snapshot; library and equalizer notifications may be coalesced.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ContextEvent {
    /// Selected catalog or connection state changed; reread library_status.
    LibraryChanged {
        /// True when catalog identity changed, rather than only connectivity.
        selection_changed: bool,
    },
    /// A managed local playlist changed.
    PlaylistChanged {
        /// The kind of playlist change.
        event: PlaylistEvent,
        /// ID in the managed local catalog.
        id: i64,
    },
    /// Equalizer settings changed; reread its state.
    EqualizerChanged,
}

unsafe extern "C" fn library(data: *mut c_void, selection_changed: bool) {
    unsafe { &*data.cast::<RefCell<Vec<ContextEvent>>>() }.borrow_mut().push(
        ContextEvent::LibraryChanged {
            selection_changed,
        },
    );
}

unsafe extern "C" fn playlist(data: *mut c_void, kind: u32, id: i64) {
    let event = match kind {
        ffi::MC_PLAYLIST_CONTENTS_CHANGED => PlaylistEvent::ContentsChanged,
        ffi::MC_PLAYLIST_CREATED => PlaylistEvent::Created,
        ffi::MC_PLAYLIST_RENAMED => PlaylistEvent::Renamed,
        ffi::MC_PLAYLIST_DELETED => PlaylistEvent::Deleted,
        v => PlaylistEvent::Unknown(v),
    };
    unsafe { &*data.cast::<RefCell<Vec<ContextEvent>>>() }.borrow_mut().push(
        ContextEvent::PlaylistChanged {
            event,
            id,
        },
    );
}

unsafe extern "C" fn equalizer(data: *mut c_void) {
    unsafe { &*data.cast::<RefCell<Vec<ContextEvent>>>() }
        .borrow_mut()
        .push(ContextEvent::EqualizerChanged);
}

/// A service event subscription for one Context. Not Clone or Copy. Drop
/// unsubscribes and discards pending notifications. Only one view may be open;
/// it does not take over indexer, remote-session, or playback subscriptions.
/// It can outlive the context, whose shutdown retires native delivery first.
pub struct ContextEvents {
    context: Weak<State>,
    events: Box<RefCell<Vec<ContextEvent>>>,
    registered: u8,
}

impl Context {
    /// Subscribe to library, playlist, and equalizer changes. Drive dispatch
    /// normally and drain take_events when your event loop wakes.
    pub fn events(&self) -> Result<ContextEvents> {
        self.ensure_running()?;
        if self.state.events_open.get() {
            return Err(Error::binding(
                ErrorKind::Busy,
                "observe context",
                "an event view is already active",
            ));
        }
        let mut view = ContextEvents {
            context: Rc::downgrade(&self.state),
            events: Box::new(RefCell::new(Vec::new())),
            registered: 0,
        };
        let data = ptr::from_mut(view.events.as_mut()).cast();
        check("observe library", unsafe {
            ffi::mc_context_set_library_changed_callback(self.as_raw(), Some(library), data)
        })?;
        view.registered |= 1;
        check("observe playlists", unsafe {
            ffi::mc_context_set_playlist_changed_callback(self.as_raw(), Some(playlist), data)
        })?;
        view.registered |= 2;
        check("observe equalizer", unsafe {
            ffi::mc_context_set_equalizer_changed_callback(self.as_raw(), Some(equalizer), data)
        })?;
        view.registered |= 4;
        self.state.events_open.set(true);
        Ok(view)
    }
}

impl ContextEvents {
    /// Take changes delivered since the previous drain.
    pub fn take_events(&self) -> Vec<ContextEvent> {
        self.events.take()
    }
}

impl Drop for ContextEvents {
    fn drop(&mut self) {
        let Ok(state) = live(&self.context) else {
            return;
        };

        /* on partial setup only remove subscriptions that were installed. */
        let mut status = 0;
        unsafe {
            if self.registered & 1 != 0 {
                status |= ffi::mc_context_set_library_changed_callback(
                    state.handle.get(),
                    None,
                    ptr::null_mut(),
                );
            }
            if self.registered & 2 != 0 {
                status |= ffi::mc_context_set_playlist_changed_callback(
                    state.handle.get(),
                    None,
                    ptr::null_mut(),
                );
            }
            if self.registered & 4 != 0 {
                status |= ffi::mc_context_set_equalizer_changed_callback(
                    state.handle.get(),
                    None,
                    ptr::null_mut(),
                );
            }
        }
        if status != 0 {
            std::process::abort();
        }
        if self.registered == 7 {
            state.events_open.set(false);
        }
    }
}
