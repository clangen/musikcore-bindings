use crossterm::event::{KeyCode as K, KeyEvent, KeyModifiers as M};
use musikcore::{Context, Error, ErrorKind, PathKind, Result, SettingValue};

// names and key spellings shared with the C++ TUI's hotkeys.json.
pub const ACTIONS: &[(&str, &str)] = &[
    ("playback_toggle_pause", "^P"),
    ("playback_stop", "^X"),
    ("playback_next", "l"),
    ("playback_previous", "j"),
    ("playback_volume_up", "i"),
    ("playback_volume_down", "k"),
    ("playback_toggle_mute", "m"),
    ("playback_seek_forward", "o"),
    ("playback_seek_back", "u"),
    ("playback_seek_forward_proportional", "p"),
    ("playback_seek_back_proportional", "y"),
    ("playback_toggle_repeat", "."),
    ("playback_toggle_shuffle", ","),
    ("navigate_library_browse", "b"),
    ("navigate_library_filter", "f"),
    ("navigate_library_tracks", "t"),
    ("navigate_library_play_queue", "n"),
    ("navigate_settings", "s"),
    ("navigate_console", "`"),
    ("navigate_hotkeys", "?"),
    ("navigate_jump_to_playing", "x"),
    ("navigate_library_choose_category", "6"),
    ("navigate_library_browse_artists", "1"),
    ("navigate_library_browse_albums", "2"),
    ("navigate_library_browse_genres", "3"),
    ("navigate_library_album_artists", "4"),
    ("navigate_library_playlists", "5"),
    ("navigate_library_browse_directories", "d"),
    ("navigate_lyrics", "^L"),
    ("toggle_visualizer", "v"),
    ("show_equalizer", "^E"),
    ("metadata_rescan", "^R"),
    ("browse_category_filter", "^F"),
];

#[derive(Default)]
pub struct Hotkeys(Vec<String>);

impl Hotkeys {
    pub fn load(context: &Context) -> Result<Self> {
        let dir = context.path(PathKind::Data)?;
        let legacy = dir.join("hotkeys.json");
        let current = dir.join("apps/hotkeys.json");
        if legacy.is_file() && !current.exists() {
            migrate_hotkeys(&legacy, &current).map_err(|error| Error {
                kind: ErrorKind::Io,
                operation: "import hotkeys",
                message: error.to_string(),
                native_code: None,
            })?;
        }
        let store = context.named_settings("hotkeys")?;
        let mut values = Vec::new();
        for &(action, default) in ACTIONS {
            let saved = store.read_custom(action, SettingValue::Text(default.into()))?;
            values.push(match saved {
                SettingValue::Text(s) if !s.is_empty() => s,
                _ => default.into(),
            });
        }
        Ok(Self(values))
    }

    pub fn binding(&self, index: usize) -> &str {
        &self.0[index]
    }

    pub fn translate(&self, event: KeyEvent) -> Option<KeyEvent> {
        let Some(key) = spelling(event) else {
            return Some(event);
        };
        if let Some(i) = self.0.iter().position(|s| *s == key) {
            let default = ACTIONS[i].1;
            return Some(if let Some(letter) = default.strip_prefix('^') {
                KeyEvent::new(K::Char(letter.chars().next()?.to_ascii_lowercase()), M::CONTROL)
            } else {
                KeyEvent::new(K::Char(default.chars().next()?), M::NONE)
            });
        }
        (!ACTIONS.iter().any(|(_, default)| *default == key)).then_some(event)
    }

    pub fn save(
        &mut self,
        context: &Context,
        i: usize,
        key: &str,
    ) -> std::result::Result<(), String> {
        if let Some(other) = self.0.iter().enumerate().find(|(j, s)| *j != i && *s == key) {
            return Err(format!("Already assigned to {}", ACTIONS[other.0].0));
        }
        let mut settings = context.named_settings("hotkeys").map_err(|e| e.to_string())?;
        settings
            .write_custom(&[(ACTIONS[i].0, SettingValue::Text(key.into()))])
            .and_then(|_| settings.save())
            .map_err(|e| e.to_string())?;
        self.0[i] = key.into();
        Ok(())
    }
}

fn migrate_hotkeys(legacy: &std::path::Path, current: &std::path::Path) -> std::io::Result<()> {
    std::fs::create_dir_all(current.parent().unwrap())?;
    match std::fs::rename(legacy, current) {
        Err(_) if current.is_file() => Ok(()),
        result => result,
    }
}

pub fn spelling(event: KeyEvent) -> Option<String> {
    let mut modifiers = event.modifiers;
    let key = match event.code {
        K::Char(c) if !c.is_control() => {
            modifiers.remove(M::SHIFT);
            if modifiers == M::CONTROL && c.is_ascii_alphabetic() {
                return Some(format!("^{}", c.to_ascii_uppercase()));
            }
            c.to_string()
        }
        K::F(n) => format!("KEY_F({n})"),
        _ => return None,
    };
    if modifiers == M::ALT {
        Some(format!("M-{key}"))
    } else if modifiers.is_empty() {
        Some(key)
    } else {
        None
    }
}
