use crate::context::{State, live};
use crate::{
    Context, Error, ErrorKind, Result,
    error::check,
    ffi,
    library::slice,
};
use std::{
    cell::RefCell,
    ffi::c_void,
    ptr,
    rc::{Rc, Weak},
};

/// Which files to scan. Rebuild discards and rebuilds the local index.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Scan {
    /// All configured scan sources.
    All,
    /// Scan the configured local folders.
    Local,
    /// Rebuild the local index.
    Rebuild,
}

impl Scan {
    fn raw(self) -> u32 {
        match self {
            Self::All => ffi::MC_INDEXER_SCAN_ALL,
            Self::Local => ffi::MC_INDEXER_SCAN_LOCAL,
            Self::Rebuild => ffi::MC_INDEXER_REBUILD,
        }
    }
}

/// Current local indexer state, independent of the selected catalog.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum IndexerState {
    /// No scan is running.
    Idle,
    /// A scan is running.
    Indexing,
    /// Cancellation or shutdown is in progress.
    Stopping,
    /// The transport or service is stopped.
    Stopped,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// A scan notification. Progress notifications can be coalesced before dispatch.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum IndexerEvent {
    /// A scan started; carries its processed item count.
    Started(i32),
    /// Scan progress; carries its processed item count.
    Progress(i32),
    /// A scan finished; carries the number of processed items.
    Finished(i32),
    /// A scan was cancelled; carries the number of processed items.
    Cancelled(i32),
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32, i32),
}

unsafe extern "C" fn event(data: *mut c_void, kind: u32, updates: i32) {
    let value = match kind {
        ffi::MC_INDEXER_STARTED => IndexerEvent::Started(updates),
        ffi::MC_INDEXER_PROGRESS => IndexerEvent::Progress(updates),
        ffi::MC_INDEXER_FINISHED => IndexerEvent::Finished(updates),
        ffi::MC_INDEXER_CANCELLED => IndexerEvent::Cancelled(updates),
        other => IndexerEvent::Unknown(other, updates),
    };
    unsafe { &*data.cast::<RefCell<Vec<IndexerEvent>>>() }.borrow_mut().push(value);
}

unsafe extern "C" fn paths(data: *mut c_void, values: *const *const std::ffi::c_char, count: usize) {
    let result = unsafe { slice(values, count) }
        .and_then(|values| values.iter().map(|value| unsafe { crate::error::copy_c_string(*value) }).collect());
    unsafe {
        *data.cast::<Result<Vec<String>>>() = result;
    }
}

/// Access the local indexer on its context thread. Not Clone or Copy. Dropping
/// this view removes its event subscription; it does not cancel a scan.
/// Events arrive during Context::dispatch and are drained with take_events.
/// It may outlive the context; subsequent operations then return Closed.
pub struct Indexer {
    context: Weak<State>,
    events: Box<RefCell<Vec<IndexerEvent>>>,
    active: bool,
}

impl Context {
    /// Open an indexer view. Without indexer services this returns Unsupported.
    /// Only one indexer event view may be active for a context at a time.
    pub fn indexer(&self) -> Result<Indexer> {
        self.ensure_running()?;

        if self.state.indexer_open.get() {
            return Err(Error::binding(
                ErrorKind::Busy,
                "open indexer",
                "an indexer view is already active",
            ));
        }
        let mut indexer = Indexer {
            context: Rc::downgrade(&self.state),
            events: Box::new(RefCell::new(Vec::new())),
            active: false,
        };
        check("observe indexer", unsafe {
            ffi::mc_indexer_set_callback(
                self.as_raw(),
                Some(event),
                ptr::from_mut(indexer.events.as_mut()).cast(),
            )
        })?;
        indexer.active = true;
        self.state.indexer_open.set(true);
        Ok(indexer)
    }
}

impl Indexer {
    /// Read scan state. A delivered terminal event may describe an earlier scan.
    pub fn state(&self) -> Result<IndexerState> {
        let mut value = 0;
        check("read indexer", unsafe {
            ffi::mc_indexer_get_state(live(&self.context)?.handle.get(), &mut value)
        })?;
        Ok(match value {
            ffi::MC_INDEXER_IDLE => IndexerState::Idle,
            ffi::MC_INDEXER_INDEXING => IndexerState::Indexing,
            ffi::MC_INDEXER_STOPPING => IndexerState::Stopping,
            ffi::MC_INDEXER_STOPPED => IndexerState::Stopped,
            other => IndexerState::Unknown(other),
        })
    }
    /// Copy the configured scan paths. Remote selection does not change them.
    pub fn paths(&self) -> Result<Vec<String>> {
        let mut result = Ok(Vec::new());
        check("read index paths", unsafe {
            ffi::mc_indexer_read_paths(
                live(&self.context)?.handle.get(),
                Some(paths),
                ptr::from_mut(&mut result).cast(),
            )
        })?;
        result
    }
    /// Add a local directory to the configured scan paths.
    pub fn add_path(&mut self, path: &str) -> Result<()> {
        let path = crate::error::c_string(path)?;
        check("add index path", unsafe {
            ffi::mc_indexer_add_path(live(&self.context)?.handle.get(), path.as_ptr())
        })
    }
    /// Remove a configured directory. This does not interrupt an active scan.
    pub fn remove_path(&mut self, path: &str) -> Result<()> {
        let path = crate::error::c_string(path)?;
        check("remove index path", unsafe {
            ffi::mc_indexer_remove_path(live(&self.context)?.handle.get(), path.as_ptr())
        })
    }
    /// Queue a scan without waiting for it to complete.
    pub fn schedule(&mut self, scan: Scan) -> Result<()> {
        check("schedule scan", unsafe {
            ffi::mc_indexer_schedule(live(&self.context)?.handle.get(), scan.raw())
        })
    }
    /// Cooperatively stop the current scan and discard already queued scans.
    /// Committed metadata stays saved; a later scan can still be scheduled.
    pub fn cancel(&mut self) -> Result<()> {
        check("cancel scan", unsafe { ffi::mc_indexer_cancel(live(&self.context)?.handle.get()) })
    }
    /// Take notifications delivered since the last call.
    pub fn take_events(&self) -> Vec<IndexerEvent> {
        self.events.take()
    }
}

impl Drop for Indexer {
    fn drop(&mut self) {
        if !self.active {
            return;
        }
        let Ok(state) = live(&self.context) else {
            return;
        };
        state.indexer_open.set(false);
        if unsafe { ffi::mc_indexer_set_callback(state.handle.get(), None, ptr::null_mut()) } != 0 {
            std::process::abort();
        }
    }
}
