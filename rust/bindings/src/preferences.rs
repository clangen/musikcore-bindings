use crate::{
    Context, Error, ErrorKind, Result,
    error::{check, owned, text},
    ffi,
};
use std::{ffi::c_void, ptr};

/// Which preference store to read or update.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PreferenceScope {
    /// Persistent application settings.
    Settings,
    /// Session state such as playback position.
    Session,
    /// Keyboard shortcut preferences.
    Hotkeys,
}

impl PreferenceScope {
    fn raw(self) -> u32 {
        match self {
            Self::Settings => ffi::MC_PREFERENCE_SETTINGS,
            Self::Session => ffi::MC_PREFERENCE_SESSION,
            Self::Hotkeys => ffi::MC_PREFERENCE_HOTKEYS,
        }
    }
}

/// A setting with an owned string when it contains text. The variant chooses
/// which C union member is used; callers never need to inspect that union.
#[derive(Clone, Debug, PartialEq)]
pub enum PreferenceValue {
    /// A true/false preference.
    Boolean(bool),
    /// A signed 32-bit preference.
    Integer(i32),
    /// A finite floating-point preference.
    Number(f64),
    /// An owned UTF-8 preference.
    Text(String),
}

/// A known preference with its native value type and storage scope.
#[derive(Clone, Copy)]
pub struct PreferenceKey<T> {
    name: &'static str,
    scope: PreferenceScope,
    encode: fn(T) -> PreferenceValue,
    decode: fn(PreferenceValue) -> Option<T>,
}

impl<T> PreferenceKey<T> {
    /// The underlying key name.
    pub const fn as_str(&self) -> &'static str {
        self.name
    }

    /// The store that owns the key.
    pub const fn scope(&self) -> PreferenceScope {
        self.scope
    }

    const fn settings(
        name: &'static str,
        encode: fn(T) -> PreferenceValue,
        decode: fn(PreferenceValue) -> Option<T>,
    ) -> Self {
        Self {
            name,
            scope: PreferenceScope::Settings,
            encode,
            decode,
        }
    }
}

impl PreferenceKey<bool> {
    pub(crate) const fn boolean(name: &'static str) -> Self {
        Self::settings(name, PreferenceValue::Boolean, |value| match value {
            PreferenceValue::Boolean(value) => Some(value),
            _ => None,
        })
    }
}

impl PreferenceKey<i32> {
    pub(crate) const fn integer(name: &'static str) -> Self {
        Self::settings(name, PreferenceValue::Integer, |value| match value {
            PreferenceValue::Integer(value) => Some(value),
            _ => None,
        })
    }
}

impl PreferenceKey<String> {
    pub(crate) const fn text(name: &'static str) -> Self {
        Self::settings(name, PreferenceValue::Text, |value| match value {
            PreferenceValue::Text(value) => Some(value),
            _ => None,
        })
    }
}

impl PreferenceValue {
    pub(crate) fn raw(&self) -> Result<ffi::mc_preference_value> {
        let (kind, data) = match self {
            Self::Boolean(value) => (
                ffi::MC_PREFERENCE_BOOLEAN,
                ffi::mc_preference_data {
                    boolean: *value,
                },
            ),
            Self::Integer(value) => (
                ffi::MC_PREFERENCE_INTEGER,
                ffi::mc_preference_data {
                    integer: *value,
                },
            ),
            Self::Number(value) => (
                ffi::MC_PREFERENCE_NUMBER,
                ffi::mc_preference_data {
                    number: *value,
                },
            ),
            Self::Text(value) => (
                ffi::MC_PREFERENCE_TEXT,
                ffi::mc_preference_data {
                    text: text(value)?,
                },
            ),
        };
        Ok(ffi::mc_preference_value {
            type_: kind,
            data,
        })
    }
    pub(crate) unsafe fn from_raw(value: &ffi::mc_preference_value) -> Result<Self> {
        unsafe {
            match value.type_ {
                ffi::MC_PREFERENCE_BOOLEAN => Ok(Self::Boolean(value.data.boolean)),
                ffi::MC_PREFERENCE_INTEGER => Ok(Self::Integer(value.data.integer)),
                ffi::MC_PREFERENCE_NUMBER => Ok(Self::Number(value.data.number)),
                ffi::MC_PREFERENCE_TEXT => Ok(Self::Text(owned(value.data.text)?)),
                _ => Err(Error::binding(
                    ErrorKind::InvalidResponse,
                    "read preference",
                    "unknown preference type",
                )),
            }
        }
    }
}

unsafe extern "C" fn read(data: *mut c_void, value: *const ffi::mc_preference_value) {
    unsafe {
        *data.cast::<Result<PreferenceValue>>() = PreferenceValue::from_raw(&*value);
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
pub struct Preferences<'a> {
    context: &'a Context,
    scope: PreferenceScope,
}

impl Context {
    /// Read a built-in preference from its store with the declared value type.
    pub fn read_preference<T>(&self, key: PreferenceKey<T>, fallback: T) -> Result<T> {
        let value = self.preferences(key.scope).read_custom(key.name, (key.encode)(fallback))?;
        (key.decode)(value).ok_or_else(|| {
            Error::binding(
                ErrorKind::InvalidResponse,
                "read preference",
                "wrong native preference type",
            )
        })
    }

    /// Update a built-in preference in memory. Save its store to persist the change.
    pub fn write_preference<T>(&self, key: PreferenceKey<T>, value: T) -> Result<()> {
        self.preferences(key.scope).write_custom(&[(key.name, (key.encode)(value))])
    }

    /// Open a preference store. This does not read or write it yet.
    pub fn preferences(&self, scope: PreferenceScope) -> Preferences<'_> {
        Preferences {
            context: self,
            scope,
        }
    }
}

impl Preferences<'_> {
    /// Read using the fallback's type. Missing/incompatible values use the
    /// fallback; native semantics also replace empty text with nonempty fallback.
    pub fn read_custom(&self, key: &str, fallback: PreferenceValue) -> Result<PreferenceValue> {
        self.context.ensure_running()?;

        let key = text(key)?;

        let fallback = fallback.raw()?;

        let mut out = Err(Error::binding(
            ErrorKind::InvalidResponse,
            "read preference",
            "missing inline result",
        ));
        check("read preference", unsafe {
            ffi::mc_preferences_read(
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
    pub fn write_custom(&mut self, entries: &[(&str, PreferenceValue)]) -> Result<()> {
        self.context.ensure_running()?;

        let entries: Vec<_> = entries
            .iter()
            .map(|(key, value)| {
                Ok(ffi::mc_preference_entry {
                    key: text(key)?,
                    value: value.raw()?,
                })
            })
            .collect::<Result<_>>()?;
        check("write preferences", unsafe {
            ffi::mc_preferences_write(self.scope.raw(), entries.as_ptr(), entries.len())
        })
    }
    /// Persist the store. Disk errors are reported rather than discarded.
    pub fn save(&mut self) -> Result<()> {
        self.context.ensure_running()?;
        check("save preferences", unsafe { ffi::mc_preferences_save(self.scope.raw()) })
    }
    /// List the current keys, copying callback-scoped text into owned strings.
    pub fn keys(&self) -> Result<Vec<String>> {
        self.context.ensure_running()?;

        let mut out = Ok(Vec::new());
        check("list preferences", unsafe {
            ffi::mc_preferences_list_keys(
                self.scope.raw(),
                Some(key),
                ptr::from_mut(&mut out).cast(),
            )
        })?;
        out
    }
}
