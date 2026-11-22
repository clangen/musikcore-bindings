/*! experimental wrappers and raw bindings for the public musikcore C API.

`ffi` exposes the installed SDK directly. `Engine` owns a context and optional
URI player on their creating thread; it is not a complete safe Rust API.
UI frameworks provide a thread-safe wakeup callback and drive dispatch.
*/

use std::{cell::Cell, ffi::c_void, mem::size_of, path::Path, ptr, thread};

#[allow(dead_code, non_camel_case_types, non_upper_case_globals)]
/* raw declarations are generated from the staged C headers at build time. */
pub mod ffi {
    include!(concat!(env!("OUT_DIR"), "/musikcore.rs"));
}

pub use ffi::{
    MC_PLAYER_BUFFERING, MC_PLAYER_FAILED, MC_PLAYER_FINISHED, MC_PLAYER_PAUSED, MC_PLAYER_PLAYING,
    MC_PLAYER_STOPPED, mc_player_snapshot as Snapshot,
};

pub type Result<T> = std::result::Result<T, String>;

/* a wakeup only signals the host loop. callbacks may run on core workers and
must not dispatch, destroy the engine, or panic across the native boundary. */
pub enum Wake {
    Callback(Box<dyn Fn() + Send + Sync>),
    Thread(thread::Thread),
}

/* Core can invoke this hook from a worker. It only signals the owner thread. */
unsafe extern "C" fn wakeup(data: *mut c_void) {
    unsafe {
        match &*data.cast::<Wake>() {
            Wake::Callback(signal) => signal(),
            Wake::Thread(owner) => owner.unpark(),
        }
    }
}

/* Dispatch runs this callback on the owner thread. Copy the borrowed snapshot. */
unsafe extern "C" fn changed(data: *mut c_void, snapshot: *const Snapshot) {
    unsafe { (&*data.cast::<Cell<Option<Snapshot>>>()).set(Some(*snapshot)) };
}

/* owns native services on the creating thread. dropping closes the player and
context before callback storage; raw pointers intentionally prevent Send/Sync. */
pub struct Engine {
    context: *mut ffi::mc_context,
    player: *mut ffi::mc_player,
    _wake: Box<Wake>,
    notification: Box<Cell<Option<Snapshot>>>,
}

/* convert synchronous C status codes into the initial wrapper error type. */
pub fn require(operation: &str, status: ffi::mc_result) -> Result<()> {
    if status == ffi::MC_OK as ffi::mc_result {
        Ok(())
    } else {
        Err(format!("{operation} failed (musikcore status {status})"))
    }
}

/* this view does not extend the string lifetime. use it only while value lives,
such as an input to a C function that copies text before returning. */
pub fn view(value: &str) -> ffi::mc_string_view {
    ffi::mc_string_view {
        data: value.as_ptr().cast(),
        length: value.len(),
    }
}

impl Engine {
    pub fn new(plugins: &Path, wake: Wake) -> Result<Self> {
        Self::with_services(plugins, wake, ffi::MC_SERVICE_PLUGINS)
    }

    pub fn catalog(plugins: &Path, wake: Wake) -> Result<Self> {
        Self::with_services(plugins, wake, ffi::MC_SERVICE_ALL)
    }

    pub fn context(&self) -> *mut ffi::mc_context {
        self.context
    }

    fn with_services(plugins: &Path, wake: Wake, services: ffi::mc_services) -> Result<Self> {
        let plugins = plugins.to_str().ok_or("The plugin path must be UTF-8")?;
        let mut engine = Self {
            context: ptr::null_mut(),
            player: ptr::null_mut(),
            _wake: Box::new(wake),
            notification: Box::new(Cell::new(None)),
        };
        let options = ffi::mc_context_options {
            struct_size: size_of::<ffi::mc_context_options>() as u32,
            plugin_directory: view(plugins),
            wakeup: Some(wakeup),
            wakeup_user_data: ptr::from_ref(engine._wake.as_ref()).cast_mut().cast(),
            services,
            flags: if services == ffi::MC_SERVICE_ALL {
                ffi::MC_CONTEXT_START_LOCAL
            } else {
                0
            },
            ..Default::default()
        };
        unsafe {
            require(
                "Create context",
                ffi::mc_context_create(&options, &mut engine.context, ptr::null_mut()),
            )?;
            if services != ffi::MC_SERVICE_PLUGINS {
                return Ok(engine);
            }
            require(
                "Create player",
                ffi::mc_player_create(engine.context, &mut engine.player),
            )?;
            require(
                "Register callback",
                ffi::mc_player_set_callback(
                    engine.player,
                    Some(changed),
                    ptr::from_ref(engine.notification.as_ref())
                        .cast_mut()
                        .cast(),
                ),
            )?;
        }
        Ok(engine)
    }

    pub fn dispatch(&self) -> Result<()> {
        require("Dispatch", unsafe {
            ffi::mc_context_dispatch(self.context)
        })
    }

    pub fn notification(&self) -> Option<Snapshot> {
        self.notification.take()
    }

    pub fn snapshot(&self) -> Result<Snapshot> {
        let mut snapshot = Snapshot {
            struct_size: size_of::<Snapshot>() as u32,
            ..Default::default()
        };
        require("Read player", unsafe {
            ffi::mc_player_get_snapshot(self.player, &mut snapshot)
        })?;
        Ok(snapshot)
    }

    pub fn play(&self, uri: &str) -> Result<()> {
        self.notification.take();
        require("Play", unsafe {
            ffi::mc_player_play_uri(self.player, view(uri))
        })
    }
    pub fn pause(&self) -> Result<()> {
        require("Pause", unsafe { ffi::mc_player_pause(self.player) })
    }
    pub fn resume(&self) -> Result<()> {
        require("Resume", unsafe { ffi::mc_player_resume(self.player) })
    }
    pub fn stop(&self) -> Result<()> {
        require("Stop", unsafe { ffi::mc_player_stop(self.player) })
    }
    pub fn seek(&self, seconds: f64) -> Result<()> {
        require("Seek", unsafe { ffi::mc_player_seek(self.player, seconds) })
    }
    pub fn close(&mut self) -> Result<()> {
        require("Destroy player", unsafe {
            ffi::mc_player_destroy(&mut self.player)
        })?;
        require("Destroy context", unsafe {
            ffi::mc_context_destroy(&mut self.context)
        })
    }
}

impl Drop for Engine {
    fn drop(&mut self) {
        if let Err(error) = self.close() {
            eprintln!("{error}");
            /* An unsuccessful shutdown can leave callbacks installed. */
            std::process::abort();
        }
    }
}

/* the SDK chosen at build time also supplies the default runtime plugins. */
pub fn default_plugin_directory() -> &'static Path {
    Path::new(env!("MUSIKCORE_DEFAULT_PLUGIN_DIR"))
}
