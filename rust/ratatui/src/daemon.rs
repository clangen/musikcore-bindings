use crate::setting_keys as keys;
use crate::server::PLUGIN_ID;
use musikcore::{
    Context, Error, ErrorKind, LibraryKind, PlaybackCommand, PlaybackDestination, Result,
    SettingScope, SettingValue as Value,
};
use std::process::{Command, Stdio};

pub const EXECUTABLE_KEY: &str = "DaemonExecutablePath";
const METADATA: &str = "websocket_server_enabled";
const AUDIO: &str = "http_server_enabled";

pub fn active(context: &Context) -> Result<bool> {
    Ok(cfg!(unix) && context.read_setting(keys::REMOTE_LIBRARY_CONNECT_LOCAL, false)?)
}

fn failure(message: impl ToString) -> Error {
    Error {
        kind: ErrorKind::Io,
        operation: "local via daemon",
        message: message.to_string(),
        native_code: None,
    }
}

fn run(context: &Context, action: &str) -> Result<()> {
    let Value::Text(path) = context
        .settings(SettingScope::Settings)?
        .read_custom(EXECUTABLE_KEY, Value::Text(String::new()))?
    else {
        unreachable!()
    };
    let program = if path.is_empty() {
        std::env::current_exe()
            .ok()
            .map(|p| p.with_file_name("musikcubed"))
            .filter(|p| p.is_file())
            .unwrap_or_else(|| "musikcubed".into())
    } else {
        path.into()
    };
    let status = Command::new(&program)
        .arg(action)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .status()
        .map_err(|e| failure(format!("{} {action}: {e}", program.display())))?;
    if status.success() {
        Ok(())
    } else {
        Err(failure(format!("{} {action}: {status}", program.display())))
    }
}

fn save_mode(context: &Context, enabled: bool) -> Result<()> {
    context.write_setting(keys::REMOTE_LIBRARY_CONNECT_LOCAL, enabled)?;
    context.settings(SettingScope::Settings)?.save()
}

fn listeners(context: &Context) -> Result<Vec<(&'static str, Value)>> {
    let fields = context.plugins().settings(PLUGIN_ID)?;
    Ok([METADATA, AUDIO]
        .into_iter()
        .filter(|key| fields.iter().any(|f| f.key == *key && f.value == Value::Boolean(true)))
        .map(|key| (key, Value::Boolean(true)))
        .collect())
}

pub fn enter(context: &Context, playback: &mut musikcore::Playback) -> Result<()> {
    let saved = active(context)?;
    let enabled = listeners(context)?;
    if !enabled.iter().any(|(key, _)| *key == METADATA) {
        return Err(failure("enable the metadata server in server setup first"));
    }
    let mut plugins = context.plugins();
    let stopped: Vec<_> = enabled.iter().map(|(key, _)| (*key, Value::Boolean(false))).collect();
    plugins.write_settings(PLUGIN_ID, &stopped)?;
    let applied = plugins.apply_settings(PLUGIN_ID);
    plugins.write_settings(PLUGIN_ID, &enabled)?;
    let started =
        applied.and_then(|_| save_mode(context, true)).and_then(|_| run(context, "--start"));
    if let Err(error) = started {
        if !saved {
            save_mode(context, false)?;
            plugins.apply_settings(PLUGIN_ID)?;
        }
        return Err(error);
    }
    context.reconnect_remote()?;
    if !playback.status()?.remote {
        playback.control(PlaybackCommand::Stop)?;
    }
    let mut store = context.settings(SettingScope::Settings)?;
    let fallback = store.read_custom("LibraryType", Value::Integer(1))?;
    let selected = context.select_library(LibraryKind::Remote);
    store.write_custom(&[("LibraryType", fallback)])?;
    selected?;
    context.configure_playback_destination(PlaybackDestination::Remote(None))
}

pub fn select(context: &Context, kind: LibraryKind) -> Result<()> {
    let daemon = active(context)?;
    if daemon {
        if !listeners(context)?.is_empty() {
            run(context, "--stop")?;
        }
        save_mode(context, false)?;
        context.reconnect_remote()?;
    }
    let selected = context.select_library(kind);
    if daemon {
        context.settings(SettingScope::Settings)?.save()?;
        context.plugins().apply_settings(PLUGIN_ID)?;
    }
    selected?;
    crate::remote::Form::restore_playback(context)
}

/* the native session preference is consulted inside context creation and shutdown.
use the process settings ABI here since neither boundary has a live Settings view. */
pub struct SessionGuard(bool);

impl SessionGuard {
    pub fn enter() -> Result<Self> {
        use musikcore::ffi::*;
        unsafe extern "C" fn read(data: *mut std::ffi::c_void, value: *const mc_setting_value) {
            unsafe {
                *data.cast::<bool>() = (*value).data.boolean;
            }
        }
        fn flag(key: &str, default: bool) -> Result<bool> {
            let mut result = default;
            let fallback = mc_setting_value {
                type_: MC_SETTING_BOOLEAN,
                data: mc_setting_data {
                    boolean: default,
                },
            };
            let code = unsafe {
                mc_settings_read(
                    MC_SETTINGS_APPLICATION,
                    view(key),
                    &fallback,
                    Some(read),
                    std::ptr::from_mut(&mut result).cast(),
                )
            };
            if code == 0 {
                Ok(result)
            } else {
                Err(failure(format!("read {key}: {code}")))
            }
        }
        let suppress = cfg!(unix)
            && flag(keys::REMOTE_LIBRARY_CONNECT_LOCAL.as_str(), false)?
            && flag(keys::SAVE_SESSION_ON_EXIT.as_str(), true)?;
        if suppress {
            set_session(false)?;
        }
        Ok(Self(suppress))
    }
}

fn view(text: &str) -> musikcore::ffi::mc_string_view {
    musikcore::ffi::mc_string_view {
        data: text.as_ptr().cast(),
        length: text.len(),
    }
}

fn set_session(enabled: bool) -> Result<()> {
    use musikcore::ffi::*;
    let entry = mc_setting_entry {
        key: view(keys::SAVE_SESSION_ON_EXIT.as_str()),
        value: mc_setting_value {
            type_: MC_SETTING_BOOLEAN,
            data: mc_setting_data {
                boolean: enabled,
            },
        },
    };
    let code = unsafe { mc_settings_write(MC_SETTINGS_APPLICATION, &entry, 1) };
    if code == 0 {
        Ok(())
    } else {
        Err(failure(format!("set session preference: {code}")))
    }
}

impl Drop for SessionGuard {
    fn drop(&mut self) {
        if self.0 {
            set_session(true).expect("restore session preference");
        }
    }
}
