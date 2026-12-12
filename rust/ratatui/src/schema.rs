use crate::setting_keys as keys;
use crossterm::event::{KeyCode as K, KeyEvent, KeyModifiers as M};
use musikcore::{
    Context, PluginSetting, Result, SettingScope, SettingValue as Value,
};

pub struct Schema {
    pub title: String,
    pub fields: Vec<PluginSetting>,
    plugin: Option<String>,
}

impl Schema {
    pub fn plugin(id: String, name: &str, fields: Vec<PluginSetting>) -> Self {
        Self {
            title: format!("configure {name}"),
            fields,
            plugin: Some(id),
        }
    }

    pub fn advanced(context: &Context) -> Result<Self> {
        let store = context.settings(SettingScope::Settings)?;
        let integer = Value::Integer;
        let boolean = Value::Boolean;
        let definitions = [
            (keys::REMOTE_LIBRARY_LATENCY_TIMEOUT_MS.as_str(), integer(5000)),
            (keys::REMOTE_LIBRARY_IGNORE_VERSION_MISMATCH.as_str(), integer(0)),
            (keys::PLAYBACK_TRACK_QUERY_TIMEOUT_MS.as_str(), integer(5000)),
            (keys::ASYNC_TRACK_LIST_QUERIES.as_str(), boolean(true)),
            (keys::INDEXER_LOG_ENABLED.as_str(), boolean(false)),
            (
                keys::INDEXER_THREAD_COUNT.as_str(),
                integer(if cfg!(target_arch = "arm") {
                    2
                } else {
                    4
                }),
            ),
            (keys::INDEXER_TRANSACTION_INTERVAL.as_str(), integer(300)),
            (keys::AUDDIO_API_TOKEN.as_str(), Value::Text(String::new())),
            (keys::RESUME_PLAYBACK_ON_STARTUP.as_str(), boolean(false)),
        ];
        let fields = definitions
            .into_iter()
            .chain(cfg!(unix).then(|| (crate::daemon::EXECUTABLE_KEY, Value::Text(String::new()))))
            .map(|(key, default)| {
                Ok(PluginSetting {
                    key: key.into(),
                    value: store.read_custom(key, default)?,
                    minimum: f64::from(i32::MIN),
                    maximum: f64::from(i32::MAX),
                    precision: 0,
                    choices: Vec::new(),
                    allow_empty: key == crate::daemon::EXECUTABLE_KEY,
                })
            })
            .collect::<Result<_>>()?;
        Ok(Self {
            title: "advanced settings".into(),
            fields,
            plugin: None,
        })
    }

    pub fn write(&mut self, context: &Context, row: usize, value: Value) -> Result<()> {
        let field = &mut self.fields[row];
        if let Some(id) = &self.plugin {
            context.plugins().write_setting(id, &field.key, value.clone())?;
        } else {
            let mut store = context.settings(SettingScope::Settings)?;
            store.write_custom(&[(&field.key, value.clone())])?;
            store.save()?;
        }
        field.value = value;
        Ok(())
    }
}

pub fn display(field: &PluginSetting, mask: bool) -> String {
    match &field.value {
        Value::Boolean(value) => value.to_string(),
        Value::Integer(value) => value.to_string(),
        Value::Number(value) => format!("{:.*}", field.precision.clamp(0, 15) as usize, value),
        Value::Text(value) if mask => "*".repeat(value.chars().count()),
        Value::Text(value) => value.clone(),
    }
}

pub fn secret(field: &PluginSetting) -> bool {
    let key = field.key.to_ascii_lowercase();
    key.contains("password") || key.ends_with("token")
}

pub fn parse(field: &PluginSetting, input: &str) -> Option<Value> {
    let in_range = |value: f64| {
        value.is_finite()
            && (field.minimum >= field.maximum || (field.minimum..=field.maximum).contains(&value))
    };
    match &field.value {
        Value::Integer(_) => input
            .trim()
            .parse::<i32>()
            .ok()
            .filter(|&value| in_range(f64::from(value)))
            .map(Value::Integer),
        Value::Number(_) => {
            input.trim().parse::<f64>().ok().filter(|&value| in_range(value)).map(Value::Number)
        }
        Value::Text(_) if field.choices.is_empty() && (field.allow_empty || !input.is_empty()) => {
            Some(Value::Text(input.into()))
        }
        _ => None,
    }
}

pub fn edit_text(text: &mut String, caret: &mut usize, event: KeyEvent) {
    let previous = text[..*caret].char_indices().next_back().map_or(0, |(index, _)| index);
    let next = *caret + text[*caret..].chars().next().map_or(0, char::len_utf8);
    match event.code {
        K::Home => *caret = 0,
        K::End => *caret = text.len(),
        K::Left => *caret = previous,
        K::Right => *caret = next,
        K::Backspace => {
            text.drain(previous..*caret);
            *caret = previous;
        }
        K::Delete => {
            text.drain(*caret..next);
        }
        K::Char('u') if event.modifiers.contains(M::CONTROL) => {
            text.clear();
            *caret = 0;
        }
        K::Char(character) if !event.modifiers.intersects(M::CONTROL | M::ALT) => {
            text.insert(*caret, character);
            *caret += character.len_utf8();
        }
        _ => {}
    }
}
