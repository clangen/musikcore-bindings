/* owned settings snapshots keep callback-scoped SDK strings out of the UI.
credential persistence is separate from ordinary connection metadata. */
use crate::{
    catalog::copy,
    engine::{Result, ffi::*, require, view},
};
use std::{
    ffi::c_void,
    path::{Path, PathBuf},
    ptr,
};

#[derive(Clone, PartialEq, Eq)]
pub struct Server {
    pub host: String,
    pub password: String,
    pub metadata_port: u16,
    pub audio_port: u16,
    pub tls: bool,
    pub allow_untrusted: bool,
}
pub struct LoadedServer {
    pub server: Server,
    pub credential_error: Option<String>,
}
impl Default for Server {
    fn default() -> Self {
        Self {
            host: String::new(),
            password: String::new(),
            metadata_port: 7905,
            audio_port: 7906,
            tls: false,
            allow_untrusted: false,
        }
    }
}
impl Server {
    pub fn identity(&self) -> String {
        format!(
            "{}:{}:{}:{}",
            self.host.trim().to_lowercase(),
            self.metadata_port,
            self.audio_port,
            self.tls
        )
    }
    pub fn validate(&self) -> Result<()> {
        if self.host.trim().is_empty()
            || self.host.contains(['\n', '\r', '\0'])
            || self.metadata_port == 0
            || self.audio_port == 0
        {
            return Err("Enter a host and valid port numbers.".into());
        }
        Ok(())
    }
    fn path() -> PathBuf {
        let base = std::env::var_os("MUSIKCUBE_GUI_CONFIG")
            .map(PathBuf::from)
            .or_else(|| {
                std::env::var_os("XDG_CONFIG_HOME").map(|p| PathBuf::from(p).join("musikcube-egui"))
            })
            .unwrap_or_else(|| {
                PathBuf::from(std::env::var_os("HOME").unwrap_or_default())
                    .join(".config/musikcube-egui")
            });
        base.join("server.conf")
    }
    fn metadata() -> Result<Option<Self>> {
        let path = Self::path();
        if !path.exists() {
            return Ok(None);
        }
        let data = std::fs::read_to_string(path).map_err(|e| e.to_string())?;
        Self::decode(&data).map(Some)
    }
    /* strict loading is reserved for opt-in live-server checks and captures. */
    #[cfg(feature = "checks")]
    pub fn load() -> Result<Option<Self>> {
        let Some(mut server) = Self::metadata()? else {
            return Ok(None);
        };
        server.password = credentials::read(&server.identity())?;
        Ok(Some(server))
    }
    pub fn load_for_ui() -> Result<Option<LoadedServer>> {
        let Some(mut server) = Self::metadata()? else {
            return Ok(None);
        };
        let credential_error = match credentials::read(&server.identity()) {
            Ok(password) => {
                server.password = password;
                None
            }
            Err(error) => Some(error),
        };
        Ok(Some(LoadedServer {
            server,
            credential_error,
        }))
    }
    #[cfg(target_os = "macos")]
    pub fn load_password_interactive(&self) -> Result<String> {
        self.validate()?;
        credentials::read_interactive(&self.identity())
    }
    pub fn decode(data: &str) -> Result<Self> {
        let parts: Vec<_> = data.lines().collect();
        if parts.len() != 6 || parts[0] != "musikcube-server-v1" {
            return Err("Invalid saved server settings.".into());
        }
        let server = Self {
            host: parts[1].into(),
            password: String::new(),
            metadata_port: parts[2].parse().map_err(|_| "Invalid metadata port")?,
            audio_port: parts[3].parse().map_err(|_| "Invalid audio port")?,
            tls: parts[4] == "true",
            allow_untrusted: parts[5] == "true",
        };
        server.validate()?;
        Ok(server)
    }
    pub fn encode(&self) -> String {
        format!(
            "musikcube-server-v1\n{}\n{}\n{}\n{}\n{}\n",
            self.host.trim(),
            self.metadata_port,
            self.audio_port,
            self.tls,
            self.tls && self.allow_untrusted
        )
    }
    pub fn save(&self) -> Result<()> {
        self.save_to(&Self::path(), credentials::write)
    }
    fn save_to(
        &self,
        path: &Path,
        write_credential: impl FnOnce(&str, &str) -> Result<()>,
    ) -> Result<()> {
        self.validate()?;
        let directory = path.parent().ok_or("Invalid settings directory")?;
        std::fs::create_dir_all(directory).map_err(|e| e.to_string())?;
        let temporary = path.with_extension(format!("{}.tmp", std::process::id()));
        let result = (|| {
            use std::io::Write;
            let mut options = std::fs::OpenOptions::new();
            options.write(true).create(true).truncate(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.mode(0o600);
            }
            let mut file = options.open(&temporary).map_err(|e| e.to_string())?;
            file.write_all(self.encode().as_bytes())
                .map_err(|e| e.to_string())?;
            file.sync_all().map_err(|e| e.to_string())?;
            std::fs::rename(&temporary, path).map_err(|e| e.to_string())
        })();
        if result.is_err() {
            let _ = std::fs::remove_file(temporary);
        }
        result?;
        write_credential(&self.identity(), &self.password).map_err(|error| {
            format!(
                "{error} Server settings were retained; enter the password again when reconnecting."
            )
        })
    }
}

#[cfg(test)]
mod persistence_tests {
    use super::*;

    #[test]
    fn credential_failure_retains_latest_metadata() {
        let directory = std::env::temp_dir().join(format!(
            "musikcube-settings-{}-{}",
            std::process::id(),
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        std::fs::create_dir(&directory).unwrap();
        struct Cleanup(PathBuf);
        impl Drop for Cleanup {
            fn drop(&mut self) {
                let _ = std::fs::remove_dir_all(&self.0);
            }
        }
        let _cleanup = Cleanup(directory.clone());
        let path = directory.join("server.conf");
        std::fs::write(
            &path,
            Server {
                host: "old.example".into(),
                ..Default::default()
            }
            .encode(),
        )
        .unwrap();
        let server = Server {
            host: "new.example".into(),
            password: "fixture-secret".into(),
            metadata_port: 8905,
            audio_port: 8906,
            tls: true,
            allow_untrusted: true,
        };
        let result = server.save_to(&path, |identity, password| {
            assert_eq!(identity, server.identity());
            assert_eq!(password, "fixture-secret");
            Err("Fixture credential denial.".into())
        });
        let saved = std::fs::read_to_string(&path).unwrap();
        assert_eq!(saved, server.encode());
        assert!(!saved.contains("fixture-secret"));
        let error = result.unwrap_err();
        assert!(error.contains("retained"));
        assert!(error.contains("password again"));

        /* a metadata failure takes precedence and must leave secure credentials untouched. */
        let invalid_path = path.join("server.conf");
        let mut credential_called = false;
        let result = server.save_to(&invalid_path, |_, _| {
            credential_called = true;
            Ok(())
        });
        assert!(result.is_err());
        assert!(!credential_called);
    }
}

#[cfg(target_os = "macos")]
mod credentials {
    use super::*;
    type Ref = *const c_void;
    #[link(name = "CoreFoundation", kind = "framework")]
    unsafe extern "C" {
        fn CFDictionaryCreateMutable(
            allocator: Ref,
            capacity: isize,
            keys: Ref,
            values: Ref,
        ) -> *mut c_void;
        fn CFDictionarySetValue(dict: *mut c_void, key: Ref, value: Ref);
        fn CFStringCreateWithBytes(
            allocator: Ref,
            bytes: *const u8,
            length: isize,
            encoding: u32,
            external: bool,
        ) -> Ref;
        fn CFDataCreate(allocator: Ref, bytes: *const u8, length: isize) -> Ref;
        fn CFDataGetLength(data: Ref) -> isize;
        fn CFDataGetBytePtr(data: Ref) -> *const u8;
        fn CFRelease(value: Ref);
        static kCFBooleanTrue: Ref;
    }
    #[link(name = "Security", kind = "framework")]
    unsafe extern "C" {
        fn SecItemCopyMatching(query: Ref, result: *mut Ref) -> i32;
        fn SecKeychainGetUserInteractionAllowed(allowed: *mut u8) -> i32;
        fn SecKeychainSetUserInteractionAllowed(allowed: u8) -> i32;
        fn SecItemAdd(attributes: Ref, result: *mut Ref) -> i32;
        fn SecItemUpdate(query: Ref, attributes: Ref) -> i32;
        static kSecClass: Ref;
        static kSecClassGenericPassword: Ref;
        static kSecAttrService: Ref;
        static kSecAttrAccount: Ref;
        static kSecReturnData: Ref;
        static kSecValueData: Ref;
        static kSecUseAuthenticationUI: Ref;
        static kSecUseAuthenticationUIAllow: Ref;
        static kSecUseAuthenticationUIFail: Ref;
    }
    /* dictionary callbacks are null, so retain all values explicitly until the
    synchronous Security call returns. no password appears in argv or a file. */
    struct Query {
        dict: *mut c_void,
        owned: Vec<Ref>,
    }
    impl Query {
        unsafe fn new(account: &str, interactive: bool) -> Self {
            let mut q = Self {
                dict: unsafe {
                    CFDictionaryCreateMutable(ptr::null(), 0, ptr::null(), ptr::null())
                },
                owned: Vec::new(),
            };
            unsafe {
                CFDictionarySetValue(q.dict, kSecClass, kSecClassGenericPassword);
                q.string(kSecAttrService, "org.musikcube.egui.remote");
                q.string(kSecAttrAccount, account);
                CFDictionarySetValue(
                    q.dict,
                    kSecUseAuthenticationUI,
                    if interactive {
                        kSecUseAuthenticationUIAllow
                    } else {
                        kSecUseAuthenticationUIFail
                    },
                );
            }
            q
        }
        unsafe fn string(&mut self, key: Ref, value: &str) {
            let text = unsafe {
                CFStringCreateWithBytes(
                    ptr::null(),
                    value.as_ptr(),
                    value.len() as isize,
                    0x08000100,
                    false,
                )
            };
            self.owned.push(text);
            unsafe { CFDictionarySetValue(self.dict, key, text) };
        }
    }
    impl Drop for Query {
        fn drop(&mut self) {
            unsafe {
                CFRelease(self.dict.cast());
                for value in &self.owned {
                    CFRelease(*value);
                }
            }
        }
    }
    /* legacy ACL prompts can ignore the query's authentication-UI option.
    serialize and restore the process-wide policy; only an explicit password
    recovery request permits authorization UI. */
    fn with_interaction<T>(interactive: bool, operation: impl FnOnce() -> Result<T>) -> Result<T> {
        static LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());
        let _lock = LOCK
            .lock()
            .map_err(|_| "Credential storage is unavailable.")?;
        let mut allowed = 0;
        unsafe {
            if SecKeychainGetUserInteractionAllowed(&mut allowed) != 0
                || SecKeychainSetUserInteractionAllowed(u8::from(interactive)) != 0
            {
                return Err("Keychain access is unavailable. Enter the password again.".into());
            }
        }
        struct Restore(u8);
        impl Drop for Restore {
            fn drop(&mut self) {
                unsafe {
                    SecKeychainSetUserInteractionAllowed(self.0);
                }
            }
        }
        let _restore = Restore(allowed);
        operation()
    }
    pub fn read(account: &str) -> Result<String> {
        read_with_interaction(account, false)
    }
    pub fn read_interactive(account: &str) -> Result<String> {
        read_with_interaction(account, true)
    }
    fn read_with_interaction(account: &str, interactive: bool) -> Result<String> {
        with_interaction(interactive, || unsafe {
            let q = Query::new(account, interactive);
            CFDictionarySetValue(q.dict, kSecReturnData, kCFBooleanTrue);
            let mut data = ptr::null();
            let status = SecItemCopyMatching(q.dict.cast(), &mut data);
            if status == -25300 {
                return Ok(String::new());
            }
            if status != 0 {
                return Err(format!(
                    "Keychain could not read the saved password ({status}). Enter it again."
                ));
            }
            let length = CFDataGetLength(data) as usize;
            let value = if length == 0 {
                String::new()
            } else {
                String::from_utf8_lossy(std::slice::from_raw_parts(CFDataGetBytePtr(data), length))
                    .into_owned()
            };
            CFRelease(data);
            Ok(value)
        })
    }
    pub fn write(account: &str, password: &str) -> Result<()> {
        with_interaction(false, || unsafe {
            let q = Query::new(account, false);
            let data = CFDataCreate(ptr::null(), password.as_ptr(), password.len() as isize);
            let changes = CFDictionaryCreateMutable(ptr::null(), 0, ptr::null(), ptr::null());
            CFDictionarySetValue(changes, kSecValueData, data);
            let mut status = SecItemUpdate(q.dict.cast(), changes.cast());
            if status == -25300 {
                CFDictionarySetValue(q.dict, kSecValueData, data);
                status = SecItemAdd(q.dict.cast(), ptr::null_mut());
            }
            CFRelease(changes.cast());
            CFRelease(data);
            if status == 0 {
                Ok(())
            } else {
                Err(format!(
                    "Connected, but Keychain could not save the password ({status})."
                ))
            }
        })
    }
}
#[cfg(not(target_os = "macos"))]
mod credentials {
    use super::*;
    pub fn read(_: &str) -> Result<String> {
        Ok(String::new())
    }
    pub fn write(_: &str, password: &str) -> Result<()> {
        if password.is_empty() {
            Ok(())
        } else {
            Err("Secure credential storage is not implemented on this platform; the connection remains available for this session.".into())
        }
    }
}

#[derive(Clone)]
pub struct Device {
    pub id: String,
    pub name: String,
}
#[derive(Default, Clone)]
pub struct Output {
    pub drivers: Vec<String>,
    pub driver: String,
    pub devices: Vec<Device>,
    pub device: String,
    pub transport: u32,
}
unsafe extern "C" fn output_read(data: *mut c_void, config: *const mc_output_configuration) {
    let c = unsafe { &*config };
    let out = unsafe { &mut *data.cast::<Output>() };
    out.driver = unsafe { copy(c.selected_driver) };
    out.device = unsafe { copy(c.selected_device.id) };
    out.transport = c.transport;
    if c.driver_count > 0 {
        out.drivers = unsafe { std::slice::from_raw_parts(c.drivers, c.driver_count) }
            .iter()
            .map(|s| unsafe { copy(*s) })
            .collect();
    }
    out.devices.push(Device {
        id: String::new(),
        name: "System default".into(),
    });
    if c.device_count > 0 {
        out.devices.extend(
            unsafe { std::slice::from_raw_parts(c.devices, c.device_count) }
                .iter()
                .map(|d| Device {
                    id: unsafe { copy(d.id) },
                    name: unsafe { copy(d.name) },
                }),
        );
    }
}
impl Output {
    pub fn read() -> Result<Self> {
        let mut out = Self::default();
        require("Read output", unsafe {
            mc_output_read_configuration(Some(output_read), ptr::from_mut(&mut out).cast())
        })?;
        Ok(out)
    }
}
#[derive(Clone)]
pub struct Plugin {
    pub id: String,
    pub name: String,
    pub version: String,
    pub filename: String,
    pub enabled: bool,
}
unsafe extern "C" fn plugin_read(data: *mut c_void, plugin: *const mc_plugin_info) {
    let p = unsafe { &*plugin };
    unsafe { &mut *data.cast::<Vec<Plugin>>() }.push(Plugin {
        id: unsafe { copy(p.id) },
        name: unsafe { copy(p.name) },
        version: unsafe { copy(p.version) },
        filename: unsafe { copy(p.filename) },
        enabled: p.enabled,
    });
}
pub fn plugins() -> Result<Vec<Plugin>> {
    let mut values = Vec::<Plugin>::new();
    require("Read plugins", unsafe {
        mc_plugins_list(Some(plugin_read), ptr::from_mut(&mut values).cast())
    })?;
    Ok(values)
}

#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    Boolean(bool),
    Integer(i32),
    Number(f64),
    Text(String),
}
impl Value {
    fn native(&self) -> mc_preference_value {
        match self {
            Self::Boolean(v) => mc_preference_value {
                type_: MC_PREFERENCE_BOOLEAN,
                data: mc_preference_data { boolean: *v },
            },
            Self::Integer(v) => mc_preference_value {
                type_: MC_PREFERENCE_INTEGER,
                data: mc_preference_data { integer: *v },
            },
            Self::Number(v) => mc_preference_value {
                type_: MC_PREFERENCE_NUMBER,
                data: mc_preference_data { number: *v },
            },
            Self::Text(v) => mc_preference_value {
                type_: MC_PREFERENCE_TEXT,
                data: mc_preference_data { text: view(v) },
            },
        }
    }
}
#[derive(Clone)]
pub struct Setting {
    pub key: String,
    pub value: Value,
    pub applied: Value,
    pub minimum: f64,
    pub maximum: f64,
    pub precision: i32,
    pub choices: Vec<String>,
    pub allow_empty: bool,
}
unsafe extern "C" fn setting_read(data: *mut c_void, setting: *const mc_plugin_setting) {
    let s = unsafe { &*setting };
    let value = unsafe {
        match s.value.type_ {
            MC_PREFERENCE_BOOLEAN => Value::Boolean(s.value.data.boolean),
            MC_PREFERENCE_INTEGER => Value::Integer(s.value.data.integer),
            MC_PREFERENCE_NUMBER => Value::Number(s.value.data.number),
            _ => Value::Text(copy(s.value.data.text)),
        }
    };
    let choices = if s.choice_count == 0 {
        Vec::new()
    } else {
        unsafe { std::slice::from_raw_parts(s.choices, s.choice_count) }
            .iter()
            .map(|s| unsafe { copy(*s) })
            .collect()
    };
    unsafe { &mut *data.cast::<Vec<Setting>>() }.push(Setting {
        key: unsafe { copy(s.key) },
        applied: value.clone(),
        value,
        minimum: s.minimum,
        maximum: s.maximum,
        precision: s.precision,
        choices,
        allow_empty: s.allow_empty,
    });
}
pub fn plugin_settings(id: &str) -> Result<Vec<Setting>> {
    let mut values = Vec::<Setting>::new();
    let status = unsafe {
        mc_plugin_read_settings(
            view(id),
            Some(setting_read),
            ptr::from_mut(&mut values).cast(),
        )
    };
    if status != MC_ERROR_UNSUPPORTED as mc_result {
        require("Read plugin settings", status)?;
    }
    Ok(values)
}
pub fn apply_plugin(plugin: &mut Plugin, settings: &mut [Setting], enabled: bool) -> Result<()> {
    for setting in settings.iter() {
        if let Value::Text(text) = &setting.value
            && text.is_empty()
            && !setting.allow_empty
        {
            return Err(format!("{} requires a value.", setting.key));
        }
    }
    for setting in settings {
        if setting.applied != setting.value {
            let entry = mc_preference_entry {
                key: view(&setting.key),
                value: setting.value.native(),
            };
            require("Write plugin setting", unsafe {
                mc_plugin_write_setting(view(&plugin.id), &entry)
            })?;
            setting.applied = setting.value.clone();
        }
    }
    if plugin.enabled != enabled {
        require("Enable plugin", unsafe {
            mc_plugin_set_enabled(view(&plugin.filename), enabled)
        })?;
        plugin.enabled = enabled;
    }
    Ok(())
}
