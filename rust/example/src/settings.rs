use crate::musikcore::Result;
use std::path::{Path, PathBuf};

#[derive(Clone, PartialEq, Eq)]
pub struct Server {
    pub host: String,
    pub password: String,
    pub metadata_port: u16,
    pub audio_port: u16,
    pub tls: bool,
    pub allow_untrusted: bool,
    pub connect_local: bool,
    pub control_playback_on_server: bool,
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
            connect_local: false,
            control_playback_on_server: false,
        }
    }
}
impl Server {
    pub fn reset_trust_if_identity_changed(&mut self, identity: &mut String) {
        if self.identity() != *identity {
            self.allow_untrusted = false;
            *identity = self.identity();
        }
    }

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
        if self.host.contains(['\n', '\r', '\0'])
            || (!self.connect_local
                && (self.host.trim().is_empty() || self.metadata_port == 0 || self.audio_port == 0))
        {
            return Err("Enter a host and valid port numbers.".into());
        }
        Ok(())
    }
    pub fn endpoint(&self, context: &::musikcore::Context) -> Result<Self> {
        if !self.connect_local {
            return Ok(self.clone());
        }
        use ::musikcore::SettingValue;
        let fields = context
            .plugins()
            .settings("9fc897a3-dfd5-4524-a0fc-b02f46aea4a9")
            .map_err(|error| format!("Could not read the local server settings: {error}"))?;
        let mut endpoint = Self {
            host: "127.0.0.1".into(),
            ..Self::default()
        };
        for field in fields {
            match (field.key.as_str(), field.value) {
                ("use_ipv6", SettingValue::Boolean(true)) => endpoint.host = "localhost".into(),
                ("password", SettingValue::Text(value)) => endpoint.password = value,
                ("websocket_server_port", SettingValue::Integer(value)) => {
                    endpoint.metadata_port =
                        u16::try_from(value).ok().filter(|port| *port != 0).unwrap_or(7905);
                }
                ("http_server_port", SettingValue::Integer(value)) => {
                    endpoint.audio_port =
                        u16::try_from(value).ok().filter(|port| *port != 0).unwrap_or(7906);
                }
                _ => {}
            }
        }
        Ok(endpoint)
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
    pub fn load() -> Result<Option<Self>> {
        match std::fs::read_to_string(Self::path()) {
            Ok(data) => Self::decode(&data).map(Some),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
            Err(error) => Err(error.to_string()),
        }
    }
    pub fn decode(data: &str) -> Result<Self> {
        // The password is the entire remainder, including any line breaks.
        let (version, data) = data.split_once('\n').ok_or("Invalid saved server settings.")?;
        let version = version.trim_end_matches('\r');
        let mut parts = data.splitn(
            if version == "musikcube-server-v3" {
                8
            } else {
                6
            },
            '\n',
        );
        let fields: Vec<_> =
            parts.by_ref().take(5).map(|line| line.trim_end_matches('\r')).collect();
        let (connect_local, control_playback_on_server) = if version == "musikcube-server-v3" {
            (
                parts.next().is_some_and(|value| value.trim_end_matches('\r') == "true"),
                parts.next().is_some_and(|value| value.trim_end_matches('\r') == "true"),
            )
        } else {
            (false, false)
        };
        let remainder = parts.next();
        let password = match (version, remainder) {
            ("musikcube-server-v1", None | Some("")) => "",
            ("musikcube-server-v2" | "musikcube-server-v3", Some(password)) => password,
            _ => return Err("Invalid saved server settings.".into()),
        };
        let [host, metadata_port, audio_port, tls, allow_untrusted] = fields.as_slice() else {
            return Err("Invalid saved server settings.".into());
        };
        let server = Self {
            host: (*host).into(),
            password: password.into(),
            metadata_port: metadata_port.parse().map_err(|_| "Invalid metadata port")?,
            audio_port: audio_port.parse().map_err(|_| "Invalid audio port")?,
            tls: *tls == "true",
            allow_untrusted: *allow_untrusted == "true",
            connect_local,
            control_playback_on_server,
        };
        server.validate()?;
        Ok(server)
    }
    pub fn encode(&self) -> String {
        format!(
            "musikcube-server-v3\n{}\n{}\n{}\n{}\n{}\n{}\n{}\n{}",
            self.host.trim(),
            self.metadata_port,
            self.audio_port,
            self.tls,
            self.tls && self.allow_untrusted,
            self.connect_local,
            self.control_playback_on_server,
            self.password
        )
    }
    pub fn save(&self) -> Result<()> {
        self.save_to(&Self::path())
    }
    fn save_to(&self, path: &Path) -> Result<()> {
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
            drop(file);
            std::fs::rename(&temporary, path).map_err(|e| e.to_string())
        })();
        if result.is_err() {
            let _ = std::fs::remove_file(temporary);
        }
        result
    }
}

#[cfg(test)]
mod persistence_tests {
    use super::*;

    #[test]
    fn editing_connection_details_preserves_password_and_resets_certificate_trust() {
        let saved = Server {
            host: "music.example".into(),
            password: "fixture-secret".into(),
            tls: true,
            allow_untrusted: true,
            ..Default::default()
        };
        for change in 0..4 {
            let mut draft = saved.clone();
            let mut identity = saved.identity();
            match change {
                0 => draft.host.push_str(".org"),
                1 => draft.metadata_port += 1,
                2 => draft.audio_port += 1,
                _ => draft.tls = false,
            }
            draft.reset_trust_if_identity_changed(&mut identity);
            assert_eq!(draft.password, saved.password);
            assert!(!draft.allow_untrusted);
            assert_eq!(identity, draft.identity());
        }
    }

    #[test]
    fn old_profiles_keep_custom_endpoint_and_streaming_defaults() {
        let saved = Server::decode(
            "musikcube-server-v2\nmusic.example\n7905\n7906\nfalse\nfalse\nsecret\nline",
        )
        .unwrap();
        assert!(!saved.connect_local);
        assert!(!saved.control_playback_on_server);
        assert_eq!(saved.password, "secret\nline");
    }

    #[test]
    fn save_replaces_previous_connection_with_plaintext_password() {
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
            connect_local: true,
            control_playback_on_server: true,
        };
        server.save_to(&path).unwrap();
        let saved = std::fs::read_to_string(&path).unwrap();
        assert!(saved.ends_with("fixture-secret"));
        assert!(Server::decode(&saved).unwrap() == server);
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
pub use ::musikcore::{PluginInfo as Plugin, SettingValue as Value};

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
    if id.is_empty() {
        return Ok(Vec::new());
    }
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
