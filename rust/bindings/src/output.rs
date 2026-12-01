use crate::{
    Context, Error, ErrorKind, Result,
    error::{check, owned, text},
    ffi,
    library::slice,
};
use std::{ffi::c_void, ptr};

/// How adjacent tracks transition.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum OutputTransport {
    /// Transition without a gap between tracks.
    Gapless,
    /// Overlap adjacent tracks using the configured fade.
    Crossfade,
    /// An unrecognized native value, retained for diagnostics and forward compatibility.
    Unknown(u32),
}

/// A device ID and display name. An empty ID means the system default.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct OutputDevice {
    /// Identifier scoped to the originating catalog, driver, or plugin.
    pub id: String,
    /// Human-readable display name.
    pub name: String,
}

/// An owned copy of available output drivers, devices, and current selection.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct OutputConfiguration {
    /// Available output driver names.
    pub drivers: Vec<String>,
    /// Effective driver after native fallback.
    pub selected_driver: String,
    /// Available devices for the selected driver.
    pub devices: Vec<OutputDevice>,
    /// Selected device; an empty ID means the system default.
    pub selected_device: OutputDevice,
    /// How adjacent tracks transition.
    pub transport: OutputTransport,
}

unsafe fn device(value: &ffi::mc_output_device) -> Result<OutputDevice> {
    Ok(OutputDevice {
        id: unsafe { owned(value.id)? },
        name: unsafe { owned(value.name)? },
    })
}

unsafe extern "C" fn configuration(data: *mut c_void, value: *const ffi::mc_output_configuration) {
    let value = unsafe { &*value };
    let result = (|| unsafe {
        Ok(OutputConfiguration {
            drivers: slice(value.drivers, value.driver_count)?
                .iter()
                .map(|s| owned(*s))
                .collect::<Result<_>>()?,
            selected_driver: owned(value.selected_driver)?,
            devices: slice(value.devices, value.device_count)?
                .iter()
                .map(|d| device(d))
                .collect::<Result<_>>()?,
            selected_device: device(&value.selected_device)?,
            transport: match value.transport {
                ffi::MC_OUTPUT_GAPLESS => OutputTransport::Gapless,
                ffi::MC_OUTPUT_CROSSFADE => OutputTransport::Crossfade,
                other => OutputTransport::Unknown(other),
            },
        })
    })();
    unsafe {
        *data.cast::<Result<OutputConfiguration>>() = result;
    }
}

/// Configure process-wide audio output on the runtime thread. Not Clone or Copy.
/// Settings apply when the player next reloads output, rather than interrupting
/// playback here. URI players and the catalog player share these settings.
pub struct Output<'a> {
    context: &'a Context,
}

impl Context {
    /// Access output configuration without retaining a native handle.
    pub fn output(&self) -> Output<'_> {
        Output {
            context: self,
        }
    }
}

impl Output<'_> {
    /// Apply the current output configuration.
    pub fn reload(&self) -> Result<()> {
        self.context.ensure_running()?;
        check("reload output", unsafe { ffi::mc_output_reload() })
    }

    /// Read available drivers/devices and the effective fallback selection.
    pub fn configuration(&self) -> Result<OutputConfiguration> {
        self.context.ensure_running()?;

        let mut out =
            Err(Error::binding(ErrorKind::InvalidResponse, "read output", "missing inline result"));
        check("read output", unsafe {
            ffi::mc_output_read_configuration(Some(configuration), ptr::from_mut(&mut out).cast())
        })?;
        out
    }
    /// Select a driver by its advertised name. Unknown drivers return NotFound.
    pub fn select_driver(&mut self, driver: &str) -> Result<()> {
        self.context.ensure_running()?;

        let driver = text(driver)?;
        check("select output driver", unsafe { ffi::mc_output_select_driver(driver) })
    }
    /// Select a device from the given driver. Empty ID restores the default.
    /// Passing the driver prevents applying a stale selection to a new driver.
    pub fn select_device(&mut self, driver: &str, id: &str) -> Result<()> {
        self.context.ensure_running()?;

        let driver = text(driver)?;

        let id = text(id)?;
        check("select output device", unsafe { ffi::mc_output_select_device(driver, id) })
    }
    /// Configure the next output reload. Unsupported combinations are rejected.
    pub fn set_transport(&mut self, transport: OutputTransport) -> Result<()> {
        self.context.ensure_running()?;

        let transport = match transport {
            OutputTransport::Gapless => ffi::MC_OUTPUT_GAPLESS,
            OutputTransport::Crossfade => ffi::MC_OUTPUT_CROSSFADE,
            OutputTransport::Unknown(_) => {
                return Err(Error::binding(
                    ErrorKind::InvalidArgument,
                    "set transport",
                    "unknown output transport",
                ));
            }
        };
        check("set output transport", unsafe { ffi::mc_output_set_transport(transport) })
    }
}
