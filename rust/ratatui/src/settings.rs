use crate::setting_keys as keys;
use crate::{
    app::move_cursor,
    hotkeys::{self, ACTIONS, Hotkeys},
    schema::{self, Schema},
    server,
};
use crossterm::event::{KeyCode as K, KeyEvent};
use musikcore::{
    Context, EqualizerState, GainSettings, Indexer, OutputConfiguration, OutputDeviceSelection,
    OutputTransport, PluginInfo, ReplayGain, Result,
};
use musikcore::{ErrorKind, SettingValue as Value};
use musikcore::{SelectedLibrary, SettingScope};
use std::path::PathBuf;

pub enum Action {
    ConfigureConnection,
    SelectLibrary,
}

#[derive(Clone, Copy, Default)]
enum Menu {
    #[default]
    Main,
    Drivers,
    Devices,
    Gain,
    ReplayGain,
    Transport,
    Plugins,
    Server,
    Schema,
    Choices,
    Edit,
    NoSchema,
    Hotkeys,
    CaptureKey,
    Equalizer,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum SettingsFocus {
    #[default]
    LibraryType,
    ConfigureConnection,
    Folders,
    MusicPaths,
    Options,
}

#[derive(Default)]
pub struct Settings {
    menu: Menu,
    pub cursor: usize,
    parent_cursor: usize,
    pub focus: SettingsFocus,
    pub folder_cursor: usize,
    pub path_cursor: usize,
    pub folder_entries: Vec<PathBuf>,
    folder_directory: Option<PathBuf>,
    paths: Vec<String>,
    output: Option<OutputConfiguration>,
    plugins: Vec<PluginInfo>,
    server_available: Option<bool>,
    pub server: Option<server::Form>,
    pub transparent: bool,
    pub hotkeys: Hotkeys,
    show_dotfiles: bool,
    schema: Option<Schema>,
    plugin_row: Option<usize>,
    field_row: usize,
    draft: String,
    caret: usize,
    pub editor_error: String,
    equalizer: Option<EqualizerState>,
    gain: Option<GainSettings>,
    pub remote_library: bool,
    pub daemon: bool,
    sync: bool,
    remove_missing: bool,
    save_session: bool,
}

const DRIVER: usize = 0;
const DEVICE: usize = 1;
const GAIN: usize = 2;
const TRANSPORT: usize = 3;
const EQUALIZER: usize = 4;
const KEY_BINDINGS: usize = 5;
const SERVER: usize = 6;
const TRANSPARENCY_KEY: &str = "InheritBackgroundColor";
const TRANSPARENT: usize = 7;
const DOTFILES: usize = 8;
const SYNC: usize = 9;
const REMOVE: usize = 10;
const SESSION: usize = 11;
const PLUGINS: usize = 12;
const ADVANCED: usize = 13;

pub const SETTINGS_COLUMN_ROWS: usize = TRANSPARENT;
pub const SETTINGS_HEIGHT: u16 = (ADVANCED + 1 - SETTINGS_COLUMN_ROWS) as u16;

impl Settings {
    pub fn load(context: &Context) -> Result<Self> {
        let transparent = context
            .settings(SettingScope::Settings)?
            .read_custom(TRANSPARENCY_KEY, Value::Boolean(false))?
            == Value::Boolean(true);
        Ok(Self {
            transparent,
            hotkeys: Hotkeys::load(context)?,
            gain: context.gain_settings().ok(),
            ..Self::default()
        })
    }

    pub fn replay_gain_enabled(&self) -> bool {
        self.gain.is_some_and(|gain| gain.replay_gain != ReplayGain::Disabled)
    }

    pub fn main_menu(&self) -> bool {
        matches!(self.menu, Menu::Main)
    }

    pub fn music_paths(&self) -> &[String] {
        &self.paths
    }
    pub fn open_bindings(&mut self) {
        self.menu = Menu::Hotkeys;
        self.parent_cursor = KEY_BINDINGS;
        self.cursor = 0;
        self.editor_error.clear();
    }
    pub fn title(&self) -> &str {
        match self.menu {
            Menu::Main => "Settings",
            Menu::Hotkeys | Menu::CaptureKey => "key bindings",
            Menu::Drivers => "select output driver",
            Menu::Devices => "select output device",
            Menu::Gain => "preamp and replaygain",
            Menu::ReplayGain => "replaygain mode",
            Menu::Transport => "playback mode",
            Menu::Plugins => "configure plugins",
            Menu::Server => "server setup",
            Menu::Schema => &self.schema.as_ref().unwrap().title,
            Menu::Choices | Menu::Edit => &self.field().key,
            Menu::NoSchema => "plugin configuration",
            Menu::Equalizer => "Equalizer",
        }
    }

    pub fn wide_dialog(&self) -> bool {
        matches!(self.menu, Menu::Plugins | Menu::Schema | Menu::Choices)
    }

    pub fn commands(&self) -> &'static [(&'static str, K, &'static str)] {
        const CLOSE: (&str, K, &str) = ("ESC", K::Esc, "close");
        const CANCEL: (&str, K, &str) = ("ESC", K::Esc, "cancel");
        match self.menu {
            Menu::Main => &[],
            Menu::Hotkeys => {
                &[("ENTER", K::Enter, "reassign"), ("DEL", K::Delete, "default"), CLOSE]
            }
            Menu::CaptureKey => &[("ENTER", K::Enter, "save"), CANCEL],
            Menu::Drivers | Menu::Devices | Menu::ReplayGain | Menu::Transport => {
                &[("ENTER", K::Enter, "select"), CLOSE]
            }
            Menu::Gain => &[("ENTER", K::Enter, "replaygain mode"), CLOSE],
            Menu::Plugins => &[
                ("ENTER", K::Enter, "configure"),
                ("SPACE", K::Char(' '), "enable/disable"),
                CLOSE,
            ],
            Menu::Server => &[CANCEL, ("M-s", K::Char('s'), "save")],
            Menu::Schema => &[("ENTER", K::Enter, "edit"), CLOSE],
            Menu::Choices => &[("ENTER", K::Enter, "select"), CANCEL],
            Menu::Edit => &[("ENTER", K::Enter, "save"), CANCEL],
            Menu::NoSchema => &[("ENTER", K::Enter, "ok")],
            Menu::Equalizer => &[("z", K::Char('z'), "zero"), CLOSE],
        }
    }

    pub fn refresh(&mut self, context: &Context, indexer: &Indexer) -> Result<()> {
        match self.menu {
            Menu::Main => {
                self.daemon = crate::daemon::active(context)?;
                self.remote_library = context.library_status()?.kind == SelectedLibrary::Remote;
                if self.server_available.is_none() {
                    self.server_available = Some(
                        context
                            .plugins()
                            .settings(server::PLUGIN_ID)
                            .is_ok_and(|fields| !fields.is_empty()),
                    );
                }
                self.output = context.output().configuration().ok();
                self.gain = context.gain_settings().ok();
                self.sync = context.read_setting(keys::SYNC_ON_STARTUP, true)?;
                self.remove_missing = context.read_setting(keys::REMOVE_MISSING_FILES, true)?;
                self.save_session = context.read_setting(keys::SAVE_SESSION_ON_EXIT, true)?;
                let order = self.focus_order();
                if !order.contains(&self.focus) {
                    self.focus = SettingsFocus::LibraryType;
                }
                if self.remote_library {
                    self.cursor = self.cursor.min(ADVANCED);
                    return Ok(());
                }
                self.paths = indexer.paths()?;
                self.path_cursor = self.path_cursor.min(self.paths.len().saturating_sub(1));
                if self.folder_directory.is_none() {
                    let initial = self
                        .paths
                        .first()
                        .and_then(|path| std::path::Path::new(path).parent())
                        .map(std::path::Path::to_owned)
                        .or_else(|| std::env::current_dir().ok());
                    if let Some(initial) = initial {
                        self.browse(initial);
                    }
                }
            }
            Menu::Drivers | Menu::Devices | Menu::Gain | Menu::ReplayGain | Menu::Transport => {
                self.output = Some(context.output().configuration()?);
                self.gain = context.gain_settings().ok();
            }
            Menu::Plugins => {
                self.plugins = context.plugins().list()?;
                self.plugins.sort_by_cached_key(|p| {
                    (
                        if p.name.is_empty() {
                            &p.filename
                        } else {
                            &p.name
                        }
                        .to_lowercase(),
                        p.filename.clone(),
                    )
                });
            }
            Menu::Hotkeys
            | Menu::CaptureKey
            | Menu::Server
            | Menu::Schema
            | Menu::Choices
            | Menu::Edit
            | Menu::NoSchema => {}
            Menu::Equalizer => self.equalizer = Some(context.equalizer().state()?),
        }
        self.cursor = self.cursor.min(self.entries(0).len().saturating_sub(1));
        Ok(())
    }

    pub fn open_equalizer(&mut self, context: &Context, indexer: &Indexer) -> Result<()> {
        self.menu = Menu::Equalizer;
        self.cursor = 0;
        self.refresh(context, indexer)
    }

    pub fn capturing_key(&self) -> bool {
        matches!(self.menu, Menu::CaptureKey)
    }
    pub fn showing_equalizer(&self) -> bool {
        matches!(self.menu, Menu::Equalizer)
    }

    pub fn controls(&self) -> Vec<String> {
        let output = self.output.as_ref();
        vec![
            format!(
                "> output driver: {}",
                output.map_or("unavailable", |output| &output.selected_driver)
            ),
            format!(
                "> output device: {}",
                output
                    .and_then(|output| output.selected_device.as_ref())
                    .map_or("default", |device| device.name.as_str())
            ),
            "> preamp and replaygain".into(),
            format!(
                "> playback mode: {}",
                output.map_or("unavailable", |output| transport_name(output.transport))
            ),
            "> equalizer".into(),
            "> key bindings".into(),
            if self.server_visible() {
                "> server setup".into()
            } else {
                String::new()
            },
            format!("{} transparent background", selected(self.transparent)),
            format!("{} show dot files", selected(self.show_dotfiles)),
            format!("{} sync metadata on startup", selected(self.sync)),
            format!("{} remove missing files from library", selected(self.remove_missing)),
            format!("{} save session on exit", selected(self.save_session)),
            "> configure plugins".into(),
            "> advanced settings".into(),
        ]
    }

    pub fn entries(&self, width: u16) -> Vec<String> {
        match self.menu {
            Menu::Main => self.controls(),
            Menu::Hotkeys => ACTIONS
                .iter()
                .enumerate()
                .map(|(i, (name, _))| {
                    format!("{:<7} {}", self.hotkeys.binding(i), name.replace('_', " "))
                })
                .collect(),
            Menu::CaptureKey => Vec::new(),
            Menu::Drivers => {
                self.output.as_ref().map_or(Vec::new(), |output| output.drivers.clone())
            }
            Menu::Devices => self.output.as_ref().map_or(Vec::new(), |output| {
                std::iter::once("default".into())
                    .chain(output.devices.iter().map(|device| device.name.clone()))
                    .collect()
            }),
            Menu::Gain => self.gain.map_or(Vec::new(), |gain| {
                vec![
                    format!("preamp gain (dB): {:+.1}", gain.preamp_db),
                    format!("> replaygain: {}", gain_name(gain.replay_gain)),
                ]
            }),
            Menu::ReplayGain => ["disabled", "track", "album"].map(str::to_owned).into(),
            Menu::Transport => ["gapless", "crossfade"].map(str::to_owned).into(),
            Menu::Plugins => self
                .plugins
                .iter()
                .map(|plugin| {
                    let label = if plugin.id.is_empty() {
                        plugin.filename.clone()
                    } else {
                        format!("{} ({}) [v{}]", plugin.name, plugin.filename, plugin.version)
                    };
                    format!("{} {label}", selected(plugin.enabled))
                })
                .collect(),
            Menu::Schema => self
                .schema
                .as_ref()
                .unwrap()
                .fields
                .iter()
                .map(|field| {
                    use ratatui::text::Span;
                    let value = schema::display(field, schema::secret(field));
                    let used = Span::raw(&field.key).width() + Span::raw(&value).width();
                    let gap = usize::from(width).saturating_sub(used).max(1);
                    format!("{}{:gap$}{value}", field.key, "")
                })
                .collect(),
            Menu::Choices => self.choices(),
            Menu::Edit | Menu::Server => Vec::new(),
            Menu::NoSchema => vec!["This plugin exposes no configuration settings.".into()],
            Menu::Equalizer => self.equalizer.as_ref().map_or(Vec::new(), |eq| {
                std::iter::once(format!("{} equalizer enabled", selected(eq.enabled)))
                    .chain(eq.bands.iter().map(|band| {
                        let thumb = (((band.gain_db + 20.0) / 40.0 * 21.0) as usize).min(20);
                        format!(
                            "{:>7} hz    {}■{} {:>3.0} dB",
                            band.frequency_hz,
                            "─".repeat(thumb),
                            "─".repeat(20 - thumb),
                            band.gain_db
                        )
                    }))
                    .collect()
            }),
        }
    }

    fn browse(&mut self, directory: PathBuf) {
        if let Ok(entries) = std::fs::read_dir(&directory) {
            self.folder_entries = entries
                .filter_map(std::result::Result::ok)
                .filter(|entry| {
                    (self.show_dotfiles || !entry.file_name().to_string_lossy().starts_with('.'))
                        && entry.file_type().is_ok_and(|kind| kind.is_dir())
                })
                .map(|entry| entry.path())
                .collect();
            self.folder_entries.sort();
            self.folder_directory = Some(directory);
            self.folder_cursor = 0;
        }
    }

    fn focus_order(&self) -> &'static [SettingsFocus] {
        use SettingsFocus::*;
        if self.daemon {
            &[LibraryType, Options]
        } else if self.remote_library {
            &[LibraryType, ConfigureConnection, Options]
        } else {
            &[LibraryType, Folders, MusicPaths, Options]
        }
    }

    fn server_visible(&self) -> bool {
        !self.daemon && self.server_available == Some(true)
    }

    fn last_left(&self) -> usize {
        if self.server_visible() {
            SERVER
        } else {
            KEY_BINDINGS
        }
    }

    fn main_key(&mut self, event: KeyEvent, indexer: &mut Indexer) -> Result<bool> {
        let list_focused = matches!(self.focus, SettingsFocus::Folders | SettingsFocus::MusicPaths);
        if matches!(event.code, K::Tab | K::BackTab)
            || (!list_focused && matches!(event.code, K::Up | K::Down))
        {
            let reverse = matches!(event.code, K::BackTab | K::Up);
            let order = self.focus_order();
            let current = order.iter().position(|item| *item == self.focus).unwrap_or(0);
            let last = ADVANCED;
            if self.focus == SettingsFocus::Options && reverse && self.cursor > DRIVER {
                self.cursor -= 1;
                if self.cursor == SERVER && !self.server_visible() {
                    self.cursor = KEY_BINDINGS;
                }
            } else if self.focus == SettingsFocus::Options && !reverse && self.cursor < last {
                self.cursor += 1;
                if self.cursor == SERVER && !self.server_visible() {
                    self.cursor = TRANSPARENT;
                }
            } else {
                self.focus = order[(current
                    + if reverse {
                        order.len() - 1
                    } else {
                        1
                    })
                    % order.len()];
                if self.focus == SettingsFocus::Options {
                    self.cursor = if reverse {
                        last
                    } else {
                        DRIVER
                    };
                }
            }
            return Ok(true);
        }
        match self.focus {
            SettingsFocus::LibraryType | SettingsFocus::ConfigureConnection => {
                return Ok(event.code != K::Enter);
            }
            SettingsFocus::Folders => match event.code {
                K::Enter | K::Right => {
                    let directory = if self.folder_cursor == 0 {
                        self.folder_directory
                            .as_deref()
                            .and_then(std::path::Path::parent)
                            .map(std::path::Path::to_owned)
                    } else {
                        self.folder_entries.get(self.folder_cursor - 1).cloned()
                    };
                    if let Some(directory) = directory {
                        self.browse(directory);
                    }
                }
                K::Char(' ') => {
                    let directory = if self.folder_cursor == 0 {
                        self.folder_directory.as_ref()
                    } else {
                        self.folder_entries.get(self.folder_cursor - 1)
                    };
                    if let Some(directory) = directory {
                        indexer.add_path(&directory.to_string_lossy())?;
                        self.paths = indexer.paths()?;
                    }
                }
                K::Left | K::Backspace => {
                    if let Some(parent) =
                        self.folder_directory.as_deref().and_then(std::path::Path::parent)
                    {
                        self.browse(parent.to_owned());
                    }
                }
                key => move_cursor(&mut self.folder_cursor, key, self.folder_entries.len() + 1, 8),
            },
            SettingsFocus::MusicPaths => match event.code {
                K::Delete | K::Backspace => {
                    if let Some(path) = self.paths.get(self.path_cursor) {
                        indexer.remove_path(path)?;
                        self.paths = indexer.paths()?;
                        self.path_cursor = self.path_cursor.min(self.paths.len().saturating_sub(1));
                    }
                }
                key => move_cursor(&mut self.path_cursor, key, self.paths.len(), 8),
            },
            SettingsFocus::Options => return Ok(false),
        }
        Ok(true)
    }

    pub fn key(
        &mut self,
        event: KeyEvent,
        context: &Context,
        indexer: &mut Indexer,
    ) -> Result<Option<Action>> {
        if matches!(self.menu, Menu::CaptureKey) {
            match event.code {
                K::Esc => self.menu = Menu::Hotkeys,
                K::Enter => match self.hotkeys.save(context, self.cursor, &self.draft) {
                    Ok(()) => self.menu = Menu::Hotkeys,
                    Err(message) => self.editor_error = message,
                },
                _ => {
                    if let Some(key) = hotkeys::spelling(event) {
                        if !matches!(key.as_str(), "q" | "^D" | "^C") {
                            self.draft = key;
                            self.editor_error.clear();
                        } else {
                            self.editor_error = "Reserved quit shortcut".into();
                        }
                    }
                }
            }
            return Ok(None);
        }
        if matches!(self.menu, Menu::Hotkeys) && event.code == K::Delete {
            self.editor_error = self
                .hotkeys
                .save(context, self.cursor, ACTIONS[self.cursor].1)
                .err()
                .unwrap_or_default();
            return Ok(None);
        }
        if matches!(self.menu, Menu::Main) && self.main_key(event, indexer)? {
            return Ok(None);
        }
        if matches!(self.menu, Menu::Main)
            && self.focus == SettingsFocus::LibraryType
            && event.code == K::Enter
        {
            return Ok(Some(Action::SelectLibrary));
        }
        if matches!(self.menu, Menu::Main)
            && self.focus == SettingsFocus::ConfigureConnection
            && event.code == K::Enter
        {
            return Ok(Some(Action::ConfigureConnection));
        }
        self.editor_error.clear();
        if let Some(form) = &mut self.server {
            match form.key(event, context) {
                Ok(true) => {
                    self.server = None;
                    self.close_menu();
                    self.refresh(context, indexer)?;
                }
                Ok(false) => {}
                Err(error) => self.editor_error = error,
            }
            return Ok(None);
        }
        if matches!(self.menu, Menu::Edit) {
            match event.code {
                K::Esc => self.close_menu(),
                K::Enter => {
                    if let Some(value) = schema::parse(self.field(), &self.draft) {
                        self.write_field(context, value);
                    } else {
                        self.editor_error = "Enter a value allowed by the setting schema.".into();
                    }
                }
                _ => schema::edit_text(&mut self.draft, &mut self.caret, event),
            }
            return Ok(None);
        }
        let row = self.cursor;
        let key = if self.main_menu()
            && self.focus == SettingsFocus::Options
            && event.code == K::Char(' ')
        {
            K::Enter
        } else {
            event.code
        };
        match key {
            K::Tab | K::BackTab if self.showing_equalizer() => {
                self.cursor = usize::from(self.cursor == 0);
            }
            K::Char('z') if self.showing_equalizer() => {
                context.equalizer().set_gains(&[0.0; musikcore::EQUALIZER_BAND_COUNT])?;
            }
            K::Char(' ') if self.showing_equalizer() && row == 0 => {
                if let Some(eq) = &self.equalizer {
                    context.equalizer().set_enabled(!eq.enabled)?;
                }
            }
            K::Esc => self.close_menu(),
            K::Enter => match self.menu {
                Menu::Main => {
                    let menu = match row {
                        DRIVER => Menu::Drivers,
                        DEVICE => Menu::Devices,
                        GAIN => Menu::Gain,
                        TRANSPORT => Menu::Transport,
                        EQUALIZER => Menu::Equalizer,
                        KEY_BINDINGS => Menu::Hotkeys,
                        PLUGINS => Menu::Plugins,
                        SERVER if self.server_visible() => {
                            self.server = Some(server::Form::load(context)?);
                            Menu::Server
                        }
                        TRANSPARENT => {
                            let mut settings = context.settings(SettingScope::Settings)?;
                            settings.write_custom(&[(
                                TRANSPARENCY_KEY,
                                Value::Boolean(!self.transparent),
                            )])?;
                            settings.save()?;
                            self.transparent = !self.transparent;
                            return Ok(None);
                        }
                        DOTFILES => {
                            self.show_dotfiles = !self.show_dotfiles;
                            if let Some(directory) = self.folder_directory.clone() {
                                self.browse(directory);
                            }
                            return Ok(None);
                        }
                        ADVANCED => {
                            self.schema = Some(Schema::advanced(context)?);
                            Menu::Schema
                        }
                        SYNC | REMOVE | SESSION => {
                            let (key, value) = match row {
                                SYNC => (keys::SYNC_ON_STARTUP, self.sync),
                                REMOVE => (keys::REMOVE_MISSING_FILES, self.remove_missing),
                                _ => (keys::SAVE_SESSION_ON_EXIT, self.save_session),
                            };
                            context.write_setting(key, !value)?;
                            context.settings(SettingScope::Settings)?.save()?;
                            self.refresh(context, indexer)?;
                            return Ok(None);
                        }
                        _ => return Ok(None),
                    };
                    self.parent_cursor = row;
                    self.menu = menu;
                    self.cursor = self.initial_choice();
                }
                Menu::Drivers => {
                    if let Some(driver) =
                        self.output.as_ref().and_then(|output| output.drivers.get(row))
                    {
                        context.output().select_driver(driver)?;
                        self.close_menu();
                    }
                }
                Menu::Devices => {
                    if let Some(output) = &self.output {
                        let selection = if row == 0 {
                            Some(OutputDeviceSelection::SystemDefault)
                        } else {
                            output
                                .devices
                                .get(row - 1)
                                .map(|device| OutputDeviceSelection::Device(&device.id))
                        };
                        if let Some(device) = selection {
                            context.output().select_device(&output.selected_driver, device)?;
                            self.close_menu();
                        }
                    }
                }
                Menu::Transport => {
                    context.output().set_transport(if row == 0 {
                        OutputTransport::Gapless
                    } else {
                        OutputTransport::Crossfade
                    })?;
                    self.close_menu();
                }
                Menu::ReplayGain => {
                    context.set_replay_gain(
                        [ReplayGain::Disabled, ReplayGain::Track, ReplayGain::Album][row],
                    )?;
                    self.close_menu();
                }
                Menu::Gain => {
                    if row == 1 {
                        self.menu = Menu::ReplayGain;
                        self.cursor = self.initial_choice();
                    }
                }
                Menu::Plugins => {
                    if let Some(plugin) = self.plugins.get(row) {
                        let fields = if plugin.id.is_empty() {
                            Vec::new()
                        } else {
                            match context.plugins().settings(&plugin.id) {
                                Ok(fields) => fields,
                                Err(error) if error.kind == ErrorKind::Unsupported => Vec::new(),
                                Err(error) => return Err(error),
                            }
                        };
                        self.plugin_row = Some(row);
                        self.cursor = 0;
                        self.menu = if fields.is_empty() {
                            Menu::NoSchema
                        } else {
                            self.schema =
                                Some(Schema::plugin(plugin.id.clone(), &plugin.name, fields));
                            Menu::Schema
                        };
                    }
                }
                Menu::Schema => {
                    if row < self.schema.as_ref().unwrap().fields.len() {
                        self.field_row = row;
                        let choices = self.choices();
                        let current = schema::display(self.field(), false);
                        if choices.is_empty() {
                            self.menu = Menu::Edit;
                            self.caret = current.len();
                            self.draft = current;
                        } else {
                            self.menu = Menu::Choices;
                            self.cursor =
                                choices.iter().position(|value| value == &current).unwrap_or(0);
                        }
                    }
                }
                Menu::Choices => {
                    if let Some(choice) = self.choices().into_iter().nth(row) {
                        let value = if matches!(self.field().value, Value::Boolean(_)) {
                            Value::Boolean(row == 1)
                        } else {
                            Value::Text(choice)
                        };
                        self.write_field(context, value);
                    }
                }
                Menu::Hotkeys => {
                    self.draft = self.hotkeys.binding(row).into();
                    self.editor_error.clear();
                    self.menu = Menu::CaptureKey;
                    return Ok(None);
                }
                Menu::CaptureKey => unreachable!(),
                Menu::NoSchema => self.close_menu(),
                Menu::Edit | Menu::Server => unreachable!(),
                Menu::Equalizer => {
                    if row == 0
                        && let Some(eq) = &self.equalizer
                    {
                        context.equalizer().set_enabled(!eq.enabled)?;
                    }
                }
            },
            K::Char(' ') if matches!(self.menu, Menu::Plugins) => {
                if let Some(plugin) = self.plugins.get(row) {
                    context.plugins().set_enabled(&plugin.filename, !plugin.enabled)?;
                }
            }
            K::Left | K::Right => {
                let delta = if event.code == K::Left {
                    -1.0
                } else {
                    1.0
                };
                match self.menu {
                    Menu::Main => {
                        match key {
                            K::Left if row >= SETTINGS_COLUMN_ROWS => {
                                self.cursor = (row - SETTINGS_COLUMN_ROWS).min(self.last_left());
                            }
                            K::Right if row < SETTINGS_COLUMN_ROWS => {
                                let last = ADVANCED;
                                self.cursor = (row + SETTINGS_COLUMN_ROWS).min(last);
                            }
                            _ => {}
                        }
                        return Ok(None);
                    }
                    Menu::Equalizer if row > 0 => {
                        if let Some(eq) = &self.equalizer
                            && row <= eq.bands.len()
                        {
                            let mut gains = eq.bands.map(|band| band.gain_db);
                            gains[row - 1] = (gains[row - 1] + delta).clamp(-20.0, 20.0);
                            context.equalizer().set_gains(&gains)?;
                        }
                    }
                    Menu::Gain if row == 0 => {
                        if let Some(gain) = &self.gain {
                            context.set_preamp((gain.preamp_db + delta).clamp(-20.0, 20.0))?;
                        }
                    }
                    _ => {}
                }
            }
            key => {
                let len = self.entries(0).len();
                let before = self.cursor;
                move_cursor(&mut self.cursor, key, len, 10);
                if self.main_menu() && self.cursor == SERVER && !self.server_visible() {
                    self.cursor = if before < SERVER {
                        TRANSPARENT
                    } else {
                        KEY_BINDINGS
                    };
                }
                return Ok(None);
            }
        }
        self.refresh(context, indexer)?;
        Ok(None)
    }

    fn initial_choice(&self) -> usize {
        match self.menu {
            Menu::Drivers => self
                .output
                .as_ref()
                .and_then(|output| {
                    output.drivers.iter().position(|driver| driver == &output.selected_driver)
                })
                .unwrap_or(0),
            Menu::Devices => self
                .output
                .as_ref()
                .and_then(|output| {
                    let selected = output.selected_device.as_ref()?;
                    output
                        .devices
                        .iter()
                        .position(|device| device.id == selected.id)
                        .map(|index| index + 1)
                })
                .unwrap_or(0),
            Menu::ReplayGain => self.gain.map_or(0, |gain| match gain.replay_gain {
                ReplayGain::Track => 1,
                ReplayGain::Album => 2,
                _ => 0,
            }),
            Menu::Transport => usize::from(
                self.output
                    .as_ref()
                    .is_some_and(|output| output.transport == OutputTransport::Crossfade),
            ),
            _ => 0,
        }
    }

    fn field(&self) -> &musikcore::PluginSetting {
        &self.schema.as_ref().unwrap().fields[self.field_row]
    }

    fn choices(&self) -> Vec<String> {
        if matches!(self.field().value, Value::Boolean(_)) {
            vec!["false".into(), "true".into()]
        } else {
            self.field().choices.clone()
        }
    }

    pub fn editor(&self) -> Option<(String, String, usize)> {
        if matches!(self.menu, Menu::CaptureKey) {
            return Some((
                format!("press a key for {}", ACTIONS[self.cursor].0.replace('_', " ")),
                self.draft.clone(),
                self.draft.chars().count(),
            ));
        }
        if !matches!(self.menu, Menu::Edit) {
            return None;
        }
        let field = self.field();
        let mut title = field.key.clone();
        if matches!(field.value, Value::Integer(_) | Value::Number(_))
            && field.minimum < field.maximum
            && field.minimum > -f64::MAX
            && field.maximum < f64::MAX
        {
            title.push_str(&format!(" ({} – {})", field.minimum, field.maximum));
        }
        if schema::secret(field) {
            Some((
                title,
                "*".repeat(self.draft.chars().count()),
                self.draft[..self.caret].chars().count(),
            ))
        } else {
            Some((title, self.draft.clone(), self.caret))
        }
    }

    fn write_field(&mut self, context: &Context, value: Value) {
        match self.schema.as_mut().unwrap().write(context, self.field_row, value) {
            Ok(()) => self.close_menu(),
            Err(error) => self.editor_error = error.to_string(),
        }
    }

    fn close_menu(&mut self) {
        if matches!(self.menu, Menu::Choices | Menu::Edit) {
            self.draft.clear();
            self.menu = Menu::Schema;
            self.cursor = self.field_row;
        } else if matches!(self.menu, Menu::Schema | Menu::NoSchema) {
            self.schema = None;
            if let Some(row) = self.plugin_row.take() {
                self.menu = Menu::Plugins;
                self.cursor = row;
            } else {
                self.menu = Menu::Main;
                self.cursor = self.parent_cursor;
            }
        } else if matches!(self.menu, Menu::ReplayGain) {
            self.menu = Menu::Gain;
            self.cursor = 1;
        } else if !self.main_menu() {
            self.menu = Menu::Main;
            self.cursor = self.parent_cursor;
        }
    }
}

fn transport_name(mode: OutputTransport) -> &'static str {
    match mode {
        OutputTransport::Gapless => "gapless",
        OutputTransport::Crossfade => "crossfade",
        _ => "unknown",
    }
}

fn gain_name(mode: ReplayGain) -> &'static str {
    match mode {
        ReplayGain::Disabled => "disabled",
        ReplayGain::Track => "track",
        ReplayGain::Album => "album",
        _ => "unknown",
    }
}

fn selected(value: bool) -> &'static str {
    if value {
        "[x]"
    } else {
        "[ ]"
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn schema_values_align_to_the_right_in_terminal_cells() {
        let settings = Settings {
            menu: Menu::Schema,
            schema: Some(Schema::plugin(
                "test".into(),
                "test",
                vec![musikcore::PluginSetting {
                    key: "界_token".into(),
                    value: Value::Text("abc".into()),
                    minimum: 0.0,
                    maximum: 0.0,
                    precision: 0,
                    choices: Vec::new(),
                    allow_empty: true,
                }],
            )),
            ..Settings::default()
        };
        assert_eq!(settings.entries(16), ["界_token     ***"]);
        assert_eq!(settings.entries(10), ["界_token ***"]);
    }
}
