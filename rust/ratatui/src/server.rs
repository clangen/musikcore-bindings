use crate::schema;
use crossterm::event::{KeyCode as K, KeyEvent, KeyModifiers as M};
use musikcore::{Context, Error, ErrorKind, PluginSetting, Result, SettingValue as Value};

pub const PLUGIN_ID: &str = "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9";

#[derive(Clone, Copy)]
pub enum Kind {
    Checkbox,
    Port,
    Count(u16),
    Password,
}

pub struct Control {
    key: &'static str,
    pub label: &'static str,
    pub row: u16,
    pub indent: u16,
    pub kind: Kind,
}

const CONTROLS: [Control; 9] = [
    Control {
        key: "websocket_server_enabled",
        label: "metadata server enabled",
        row: 2,
        indent: 1,
        kind: Kind::Checkbox,
    },
    Control {
        key: "websocket_server_port",
        label: "port:",
        row: 3,
        indent: 5,
        kind: Kind::Port,
    },
    Control {
        key: "http_server_enabled",
        label: "audio streaming enabled",
        row: 5,
        indent: 1,
        kind: Kind::Checkbox,
    },
    Control {
        key: "http_server_port",
        label: "port:",
        row: 6,
        indent: 5,
        kind: Kind::Port,
    },
    Control {
        key: "use_ipv6",
        label: "use ipv6",
        row: 8,
        indent: 1,
        kind: Kind::Checkbox,
    },
    Control {
        key: "transcoder_synchronous",
        label: "synchronous transcoding",
        row: 10,
        indent: 1,
        kind: Kind::Checkbox,
    },
    Control {
        key: "transcoder_cache_count",
        label: "transcoder file cache count:",
        row: 11,
        indent: 1,
        kind: Kind::Count(5),
    },
    Control {
        key: "transcoder_max_active_count",
        label: "maximum active transcoders:",
        row: 12,
        indent: 1,
        kind: Kind::Count(3),
    },
    Control {
        key: "password",
        label: "password:",
        row: 14,
        indent: 1,
        kind: Kind::Password,
    },
];

pub struct Field {
    pub control: &'static Control,
    setting: PluginSetting,
    pub text: String,
}

impl Field {
    pub fn checked(&self) -> bool {
        matches!(self.setting.value, Value::Boolean(true))
    }
}

pub struct Form {
    pub fields: Vec<Field>,
    pub focused: usize,
    pub caret: usize,
}

impl Form {
    pub fn load(context: &Context) -> Result<Self> {
        let mut settings = context.plugins().settings(PLUGIN_ID)?;
        let fields = CONTROLS
            .iter()
            .map(|control| {
                let index = settings
                    .iter()
                    .position(|setting| {
                        setting.key == control.key
                            && matches!(
                                (control.kind, &setting.value),
                                (Kind::Checkbox, Value::Boolean(_))
                                    | (Kind::Port | Kind::Count(_), Value::Integer(_))
                                    | (Kind::Password, Value::Text(_))
                            )
                    })
                    .ok_or_else(|| Error {
                        kind: ErrorKind::InvalidResponse,
                        operation: "read server setup",
                        message: format!("missing or invalid server field {}", control.key),
                        native_code: None,
                    })?;
                let setting = settings.swap_remove(index);
                Ok(Field {
                    control,
                    text: schema::display(&setting, false),
                    setting,
                })
            })
            .collect::<Result<_>>()?;
        Ok(Self {
            fields,
            focused: 0,
            caret: 0,
        })
    }

    pub fn focus(&mut self, index: usize) {
        if index != self.focused {
            self.focused = index;
            self.caret = self.fields[index].text.len();
        }
    }

    pub fn key(&mut self, event: KeyEvent, context: &Context) -> std::result::Result<bool, String> {
        let count = self.fields.len();
        match event.code {
            K::Esc => return Ok(true),
            K::Char('s') if event.modifiers.contains(M::ALT) => {
                self.save(context)?;
                return Ok(true);
            }
            K::Tab | K::Down => self.focus((self.focused + 1) % count),
            K::BackTab | K::Up => self.focus((self.focused + count - 1) % count),
            _ => {
                let field = &mut self.fields[self.focused];
                if let Value::Boolean(checked) = &mut field.setting.value {
                    if matches!(event.code, K::Enter | K::Char(' ')) {
                        *checked = !*checked;
                    }
                } else {
                    schema::edit_text(&mut field.text, &mut self.caret, event);
                }
            }
        }
        Ok(false)
    }

    fn save(&mut self, context: &Context) -> std::result::Result<(), String> {
        let mut entries = Vec::with_capacity(self.fields.len());
        for (index, field) in self.fields.iter().enumerate() {
            let value = match field.control.kind {
                Kind::Checkbox => Some(Value::Boolean(field.checked())),
                Kind::Password => Some(Value::Text(field.text.clone())),
                _ => schema::parse(&field.setting, &field.text),
            };
            let Some(value) = value else {
                let message = match field.control.kind {
                    Kind::Port if field.control.key == "websocket_server_port" => {
                        "enter a valid metadata port".into()
                    }
                    Kind::Port => "enter a valid audio port".into(),
                    _ => format!("enter a valid {}", field.control.label.trim_end_matches(':')),
                };
                self.focus(index);
                return Err(message);
            };
            entries.push((field.control.key, value));
        }
        let mut plugins = context.plugins();
        plugins.write_settings(PLUGIN_ID, &entries).map_err(|error| error.to_string())?;
        plugins.apply_settings(PLUGIN_ID).map_err(|error| error.to_string())
    }
}
