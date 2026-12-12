use crate::{
    Context, Error, ErrorKind, Result,
    error::{check, owned, text},
    ffi,
};
use std::{ffi::c_void, ptr};

/// Which setting store to read or update.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SettingScope {
    /// Persistent application settings.
    Settings,
    /// Session state such as playback position.
    Session,
    /// Keyboard shortcut settings.
    Hotkeys,
}

impl SettingScope {
    fn raw(self) -> u32 {
        match self {
            Self::Settings => ffi::MC_SETTINGS_APPLICATION,
            Self::Session => ffi::MC_SETTINGS_SESSION,
            Self::Hotkeys => ffi::MC_SETTINGS_HOTKEYS,
        }
    }
}

/// A setting with an owned string when it contains text. The variant chooses
/// which C union member is used; callers never need to inspect that union.
#[derive(Clone, Debug, PartialEq)]
pub enum SettingValue {
    /// A true/false setting.
    Boolean(bool),
    /// A signed 32-bit setting.
    Integer(i32),
    /// A finite floating-point setting.
    Number(f64),
    /// An owned UTF-8 setting.
    Text(String),
}

/// A known setting with its native value type and storage scope.
#[derive(Clone, Copy)]
pub struct SettingKey<T> {
    name: &'static str,
    scope: SettingScope,
    encode: fn(T) -> SettingValue,
    decode: fn(SettingValue) -> Option<T>,
}

impl<T> SettingKey<T> {
    /// The underlying key name.
    pub const fn as_str(&self) -> &'static str {
        self.name
    }

    /// The store that owns the key.
    pub const fn scope(&self) -> SettingScope {
        self.scope
    }

    const fn settings(
        name: &'static str,
        encode: fn(T) -> SettingValue,
        decode: fn(SettingValue) -> Option<T>,
    ) -> Self {
        Self {
            name,
            scope: SettingScope::Settings,
            encode,
            decode,
        }
    }
}

impl SettingKey<bool> {
    /// Define a boolean key for the application settings store.
    pub const fn boolean(name: &'static str) -> Self {
        Self::settings(name, SettingValue::Boolean, |value| match value {
            SettingValue::Boolean(value) => Some(value),
            _ => None,
        })
    }
}

impl SettingKey<i32> {
    /// Define a integer key for the application settings store.
    pub const fn integer(name: &'static str) -> Self {
        Self::settings(name, SettingValue::Integer, |value| match value {
            SettingValue::Integer(value) => Some(value),
            _ => None,
        })
    }
}

impl SettingKey<String> {
    /// Define a text key for the application settings store.
    pub const fn text(name: &'static str) -> Self {
        Self::settings(name, SettingValue::Text, |value| match value {
            SettingValue::Text(value) => Some(value),
            _ => None,
        })
    }
}

impl SettingValue {
    pub(crate) fn raw(&self) -> Result<ffi::mc_setting_value> {
        let (kind, data) = match self {
            Self::Boolean(value) => (
                ffi::MC_SETTING_BOOLEAN,
                ffi::mc_setting_data {
                    boolean: *value,
                },
            ),
            Self::Integer(value) => (
                ffi::MC_SETTING_INTEGER,
                ffi::mc_setting_data {
                    integer: *value,
                },
            ),
            Self::Number(value) => (
                ffi::MC_SETTING_NUMBER,
                ffi::mc_setting_data {
                    number: *value,
                },
            ),
            Self::Text(value) => (
                ffi::MC_SETTING_TEXT,
                ffi::mc_setting_data {
                    text: text(value)?,
                },
            ),
        };
        Ok(ffi::mc_setting_value {
            type_: kind,
            data,
        })
    }
    pub(crate) unsafe fn from_raw(value: &ffi::mc_setting_value) -> Result<Self> {
        unsafe {
            match value.type_ {
                ffi::MC_SETTING_BOOLEAN => Ok(Self::Boolean(value.data.boolean)),
                ffi::MC_SETTING_INTEGER => Ok(Self::Integer(value.data.integer)),
                ffi::MC_SETTING_NUMBER => Ok(Self::Number(value.data.number)),
                ffi::MC_SETTING_TEXT => Ok(Self::Text(owned(value.data.text)?)),
                _ => Err(Error::binding(
                    ErrorKind::InvalidResponse,
                    "read setting",
                    "unknown setting type",
                )),
            }
        }
    }
}

unsafe extern "C" fn read(data: *mut c_void, value: *const ffi::mc_setting_value) {
    unsafe {
        *data.cast::<Result<SettingValue>>() = SettingValue::from_raw(&*value);
    }
}

unsafe extern "C" fn key(data: *mut c_void, value: ffi::mc_string_view) {
    let out = unsafe { &mut *data.cast::<Result<Vec<String>>>() };
    if let Ok(keys) = out {
        match unsafe { owned(value) } {
            Ok(key) => keys.push(key),
            Err(error) => *out = Err(error),
        }
    }
}

/// Access settings while the owning runtime is alive. Not Clone or Copy.
/// Writes update memory; call save when the changes should survive a restart.
pub struct Settings<'a> {
    context: &'a Context,
    scope: SettingScope,
}

impl Context {
    /// Read a setting from its store with the declared value type.
    pub fn read_setting<T>(&self, key: SettingKey<T>, fallback: T) -> Result<T> {
        let value = self.settings(key.scope).read_custom(key.name, (key.encode)(fallback))?;
        (key.decode)(value).ok_or_else(|| {
            Error::binding(ErrorKind::InvalidResponse, "read setting", "wrong native setting type")
        })
    }

    /// Update a setting in memory. Save its store to persist the change.
    pub fn write_setting<T>(&self, key: SettingKey<T>, value: T) -> Result<()> {
        self.settings(key.scope).write_custom(&[(key.name, (key.encode)(value))])
    }

    /// Open a setting store. This does not read or write it yet.
    pub fn settings(&self, scope: SettingScope) -> Settings<'_> {
        Settings {
            context: self,
            scope,
        }
    }
}

impl Settings<'_> {
    /// Read using the fallback's type. Missing/incompatible values use the
    /// fallback; native semantics also replace empty text with nonempty fallback.
    pub fn read_custom(&self, key: &str, fallback: SettingValue) -> Result<SettingValue> {
        self.context.ensure_running()?;

        let key = text(key)?;

        let fallback = fallback.raw()?;

        let mut out = Err(Error::binding(
            ErrorKind::InvalidResponse,
            "read setting",
            "missing inline result",
        ));
        check("read setting", unsafe {
            ffi::mc_settings_read(
                self.scope.raw(),
                key,
                &fallback,
                Some(read),
                ptr::from_mut(&mut out).cast(),
            )
        })?;
        out
    }
    /// Apply a batch as one update. Duplicate keys use the last value, and
    /// invalid values reject the entire batch without changing the store.
    pub fn write_custom(&mut self, entries: &[(&str, SettingValue)]) -> Result<()> {
        self.context.ensure_running()?;

        let entries: Vec<_> = entries
            .iter()
            .map(|(key, value)| {
                Ok(ffi::mc_setting_entry {
                    key: text(key)?,
                    value: value.raw()?,
                })
            })
            .collect::<Result<_>>()?;
        check("write settings", unsafe {
            ffi::mc_settings_write(self.scope.raw(), entries.as_ptr(), entries.len())
        })
    }
    /// Persist the store. Disk errors are reported rather than discarded.
    pub fn save(&mut self) -> Result<()> {
        self.context.ensure_running()?;
        check("save settings", unsafe { ffi::mc_settings_save(self.scope.raw()) })
    }
    /// List the current keys, copying callback-scoped text into owned strings.
    pub fn keys(&self) -> Result<Vec<String>> {
        self.context.ensure_running()?;

        let mut out = Ok(Vec::new());
        check("list settings", unsafe {
            ffi::mc_settings_list_keys(self.scope.raw(), Some(key), ptr::from_mut(&mut out).cast())
        })?;
        out
    }
}
