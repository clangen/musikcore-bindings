use crossterm::event::{KeyCode as K, KeyEvent};
use musikcore::{
    Context, LibraryConnection, PlaybackDestination, Result, SelectedLibrary, SettingScope,
    SettingValue as Value, ffi, setting_keys as keys,
};

const HOST: usize = 0;
const METADATA_PORT: usize = 1;
const AUDIO_PORT: usize = 2;
pub const PASSWORD: usize = 3;
const TLS: usize = 4;
const UNTRUSTED: usize = 5;
const TRANSCODE: usize = 6;
const FORMAT: usize = 7;
const BITRATE: usize = 8;
const PLAYBACK: usize = 9;
const CONTROL_ON_SERVER: &str = "ControlPlaybackOnServer";
const UNTRUSTED_KEY: &str =
    ffi_key(ffi::MC_SETTING_KEY_REMOTE_LIBRARY_HTTP_TLS_ALLOW_UNTRUSTED_CERTIFICATE);
const FORMATS: &[&str] = &["mp3", "opus", "ogg", "flac", "aac"];
const BITRATES: &[&str] = &["64", "96", "128", "192", "256", "320"];

const fn ffi_key(value: &[u8]) -> &str {
    let (text, _) = value.split_at(value.len() - 1);
    match std::str::from_utf8(text) {
        Ok(text) => text,
        Err(_) => panic!("invalid settings key"),
    }
}

pub struct Form {
    pub text: [String; 4],
    pub focused: usize,
    pub caret: usize,
    pub tls: bool,
    pub allow_untrusted: bool,
    pub transcode: bool,
    pub format: String,
    pub bitrate: i32,
    pub remote_playback: bool,
    pub choice: Option<(Choice, usize)>,
    pub tls_warning: bool,
}

#[derive(Clone, Copy)]
pub enum Choice {
    Format,
    Bitrate,
    Playback,
}

impl Choice {
    pub fn title(self) -> &'static str {
        match self {
            Self::Format => "select transcoder format",
            Self::Bitrate => "select transcoder bitrate (kbps)",
            Self::Playback => "playback mode",
        }
    }

    pub fn entries(self) -> &'static [&'static str] {
        match self {
            Self::Format => FORMATS,
            Self::Bitrate => BITRATES,
            Self::Playback => &["streaming", "remote"],
        }
    }
}

impl Form {
    pub fn load(context: &Context, remote_playback: bool) -> Result<Self> {
        let settings = context.settings(SettingScope::Settings);
        let hostname = context.read_setting(keys::REMOTE_LIBRARY_HOSTNAME, "127.0.0.1".into())?;
        let caret = hostname.len();
        Ok(Self {
            text: [
                hostname,
                context
                    .read_setting(
                        keys::REMOTE_LIBRARY_WSS_PORT,
                        ffi::MC_REMOTE_DEFAULT_WEBSOCKET_PORT as i32,
                    )?
                    .to_string(),
                context
                    .read_setting(
                        keys::REMOTE_LIBRARY_HTTP_PORT,
                        ffi::MC_REMOTE_DEFAULT_HTTP_PORT as i32,
                    )?
                    .to_string(),
                context.read_setting(keys::REMOTE_LIBRARY_PASSWORD, String::new())?,
            ],
            focused: HOST,
            caret,
            tls: context.read_setting(keys::REMOTE_LIBRARY_WSS_TLS, false)?
                || context.read_setting(keys::REMOTE_LIBRARY_HTTP_TLS, false)?,
            allow_untrusted: settings.read_custom(UNTRUSTED_KEY, Value::Boolean(false))?
                == Value::Boolean(true),
            transcode: context.read_setting(keys::REMOTE_LIBRARY_TRANSCODER_ENABLED, false)?,
            format: context.read_setting(keys::REMOTE_LIBRARY_TRANSCODER_FORMAT, "ogg".into())?,
            bitrate: context.read_setting(keys::REMOTE_LIBRARY_TRANSCODER_BITRATE, 192)?,
            remote_playback,
            choice: None,
            tls_warning: false,
        })
    }

    pub fn restore_playback(context: &Context) -> Result<()> {
        let remote = context.library_status()?.kind == SelectedLibrary::Remote
            && context
                .settings(SettingScope::Settings)
                .read_custom(CONTROL_ON_SERVER, Value::Boolean(false))?
                == Value::Boolean(true);
        context.configure_playback_destination(if remote {
            PlaybackDestination::Remote(None)
        } else {
            PlaybackDestination::Local
        })
    }
    // true means the form saved and can be closed.
    pub fn key(&mut self, event: KeyEvent, context: &Context) -> Result<bool> {
        if self.tls_warning {
            match event.code {
                K::Enter | K::Esc => self.tls_warning = false,
                K::Char('d') => {
                    context.write_setting(keys::REMOTE_LIBRARY_TLS_WARNING_SUPPRESSED, true)?;
                    context.settings(SettingScope::Settings).save()?;
                    self.tls_warning = false;
                }
                _ => {}
            }
            return Ok(false);
        }
        if let Some((choice, index)) = &mut self.choice {
            match event.code {
                K::Esc => self.choice = None,
                K::Enter => {
                    let (choice, index) = (*choice, *index);
                    self.choice = None;
                    match choice {
                        Choice::Format => self.format = FORMATS[index].into(),
                        Choice::Bitrate => {
                            self.bitrate = BITRATES[index].parse().expect("valid bitrate")
                        }
                        Choice::Playback => {
                            let remote = index == 1;
                            if self.remote_playback != remote {
                                self.save(context)?;
                                context.configure_playback_destination(if remote {
                                    PlaybackDestination::Remote(None)
                                } else {
                                    PlaybackDestination::Local
                                })?;
                                let mut settings = context.settings(SettingScope::Settings);
                                settings
                                    .write_custom(&[(CONTROL_ON_SERVER, Value::Boolean(remote))])?;
                                settings.save()?;
                                self.remote_playback = remote;
                            }
                        }
                    }
                }
                key => crate::app::move_cursor(index, key, choice.entries().len(), 5),
            }
            return Ok(false);
        }
        match event.code {
            K::Esc => {
                self.save(context)?;
                return Ok(true);
            }
            K::BackTab | K::Up => self.focus((self.focused + PLAYBACK) % (PLAYBACK + 1)),
            K::Tab | K::Down => self.focus((self.focused + 1) % (PLAYBACK + 1)),
            K::Enter if self.focused <= PASSWORD => self.focus(self.focused + 1),
            K::Enter | K::Char(' ') if self.focused > PASSWORD => match self.focused {
                TLS => {
                    self.tls = !self.tls;
                    if self.tls {
                        self.tls_warning = !context
                            .read_setting(keys::REMOTE_LIBRARY_TLS_WARNING_SUPPRESSED, false)?;
                    }
                }
                UNTRUSTED => self.allow_untrusted = !self.allow_untrusted,
                TRANSCODE => self.transcode = !self.transcode,
                FORMAT => {
                    self.choice = Some((
                        Choice::Format,
                        FORMATS.iter().position(|format| *format == self.format).unwrap_or(0),
                    ))
                }
                BITRATE => {
                    self.choice = Some((
                        Choice::Bitrate,
                        BITRATES
                            .iter()
                            .position(|rate| rate.parse() == Ok(self.bitrate))
                            .unwrap_or(0),
                    ))
                }
                PLAYBACK => {
                    self.choice = Some((Choice::Playback, usize::from(self.remote_playback)))
                }
                _ => {}
            },
            _ if self.focused <= PASSWORD => self.edit(event),
            _ => {}
        }
        Ok(false)
    }

    pub fn focus(&mut self, field: usize) {
        self.focused = field;
        self.caret = self.text.get(field).map_or(0, String::len);
    }

    fn edit(&mut self, event: KeyEvent) {
        crate::schema::edit_text(&mut self.text[self.focused], &mut self.caret, event);
    }

    fn save(&self, context: &Context) -> Result<()> {
        let host = self.text[HOST].trim();
        let host = if host.is_empty() {
            "127.0.0.1"
        } else {
            host
        };
        let metadata_port =
            port(&self.text[METADATA_PORT], ffi::MC_REMOTE_DEFAULT_WEBSOCKET_PORT as i32);
        let audio_port = port(&self.text[AUDIO_PORT], ffi::MC_REMOTE_DEFAULT_HTTP_PORT as i32);
        let password = &self.text[PASSWORD];
        let from_local_daemon = context.read_setting(keys::REMOTE_LIBRARY_CONNECT_LOCAL, false)?;
        let changed = from_local_daemon
            || host != context.read_setting(keys::REMOTE_LIBRARY_HOSTNAME, "127.0.0.1".into())?
            || metadata_port
                != context.read_setting(
                    keys::REMOTE_LIBRARY_WSS_PORT,
                    ffi::MC_REMOTE_DEFAULT_WEBSOCKET_PORT as i32,
                )?
            || *password != context.read_setting(keys::REMOTE_LIBRARY_PASSWORD, String::new())?
            || self.tls != context.read_setting(keys::REMOTE_LIBRARY_WSS_TLS, false)?;

        let mut settings = context.settings(SettingScope::Settings);
        settings.write_custom(&[
            (keys::REMOTE_LIBRARY_CONNECT_LOCAL.as_str(), Value::Boolean(false)),
            (keys::REMOTE_LIBRARY_VIEWED.as_str(), Value::Boolean(true)),
            (keys::REMOTE_LIBRARY_HOSTNAME.as_str(), Value::Text(host.into())),
            (keys::REMOTE_LIBRARY_WSS_PORT.as_str(), Value::Integer(metadata_port)),
            (keys::REMOTE_LIBRARY_HTTP_PORT.as_str(), Value::Integer(audio_port)),
            (keys::REMOTE_LIBRARY_PASSWORD.as_str(), Value::Text(password.clone())),
            (keys::REMOTE_LIBRARY_WSS_TLS.as_str(), Value::Boolean(self.tls)),
            (keys::REMOTE_LIBRARY_HTTP_TLS.as_str(), Value::Boolean(self.tls)),
            (UNTRUSTED_KEY, Value::Boolean(self.allow_untrusted)),
            (keys::REMOTE_LIBRARY_TRANSCODER_ENABLED.as_str(), Value::Boolean(self.transcode)),
            (keys::REMOTE_LIBRARY_TRANSCODER_FORMAT.as_str(), Value::Text(self.format.clone())),
            (keys::REMOTE_LIBRARY_TRANSCODER_BITRATE.as_str(), Value::Integer(self.bitrate)),
        ])?;
        settings.save()?;

        let status = context.library_status()?;
        if status.kind == SelectedLibrary::Remote
            && (changed
                || matches!(
                    status.connection,
                    LibraryConnection::Disconnected | LibraryConnection::AuthenticationFailed
                ))
        {
            context.reconnect_remote()?;
        }
        Ok(())
    }
}

fn port(value: &str, default: i32) -> i32 {
    value.trim().parse::<u16>().ok().filter(|port| *port != 0).map_or(default, i32::from)
}
