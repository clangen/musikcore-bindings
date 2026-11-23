/* owned settings snapshots keep callback-scoped SDK strings out of the UI.
credential persistence is separate from ordinary connection metadata. */
use crate::musikcore::Result;
use std::path::{Path, PathBuf};
#[cfg(target_os = "macos")]
use std::{ffi::c_void, ptr};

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
            .or_else(|| {
                if cfg!(target_os = "windows") {
                    std::env::var_os("APPDATA").map(|p| PathBuf::from(p).join("musikcube-egui"))
                } else {
                    None
                }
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
            file.write_all(self.encode().as_bytes()).map_err(|e| e.to_string())?;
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
            std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos()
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
        let _lock = LOCK.lock().map_err(|_| "Credential storage is unavailable.")?;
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
                Err(format!("Connected, but Keychain could not save the password ({status})."))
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
#[derive(Clone)]
pub struct Output {
    pub drivers: Vec<String>,
    pub driver: String,
    pub devices: Vec<Device>,
    pub device: String,
    pub transport: ::musikcore::OutputTransport,
}
impl Output {
    pub fn read(musikcore: &::musikcore::Context) -> Result<Self> {
        let output = musikcore.output().configuration().map_err(|e| e.to_string())?;
        let mut devices = vec![Device {
            id: String::new(),
            name: "System default".into(),
        }];
        devices.extend(output.devices.into_iter().map(|d| Device {
            id: d.id,
            name: d.name,
        }));
        Ok(Self {
            drivers: output.drivers,
            driver: output.selected_driver,
            device: output.selected_device.id,
            devices,
            transport: output.transport,
        })
    }
}
pub use ::musikcore::{PluginInfo as Plugin, PreferenceValue as Value};

pub fn plugins(musikcore: &::musikcore::Context) -> Result<Vec<Plugin>> {
    musikcore.plugins().list().map_err(|e| e.to_string())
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
pub fn plugin_settings(musikcore: &::musikcore::Context, id: &str) -> Result<Vec<Setting>> {
    match musikcore.plugins().settings(id) {
        Ok(values) => Ok(values
            .into_iter()
            .map(|s| Setting {
                key: s.key,
                applied: s.value.clone(),
                value: s.value,
                minimum: s.minimum,
                maximum: s.maximum,
                precision: s.precision,
                choices: s.choices,
                allow_empty: s.allow_empty,
            })
            .collect()),
        Err(error) if error.kind == ::musikcore::ErrorKind::Unsupported => Ok(Vec::new()),
        Err(error) => Err(error.to_string()),
    }
}
pub fn apply_plugin(
    musikcore: &::musikcore::Context,
    plugin: &mut Plugin,
    settings: &mut [Setting],
    enabled: bool,
) -> Result<()> {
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
            musikcore
                .plugins()
                .write_setting(&plugin.id, &setting.key, setting.value.clone())
                .map_err(|e| e.to_string())?;
            setting.applied = setting.value.clone();
        }
    }
    if plugin.enabled != enabled {
        musikcore.plugins().set_enabled(&plugin.filename, enabled).map_err(|e| e.to_string())?;
        plugin.enabled = enabled;
    }
    Ok(())
}
