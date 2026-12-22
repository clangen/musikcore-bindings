use ratatui::{
    buffer::Buffer,
    layout::Position,
    style::{Color, Modifier},
    text::Span,
};
use windows::{
    Win32::{
        Foundation::{D2DERR_RECREATE_TARGET, HWND},
        Graphics::{
            Direct2D::{
                Common::{D2D_RECT_F, D2D_SIZE_U, D2D1_COLOR_F},
                *,
            },
            DirectWrite::*,
        },
    },
    core::{Result, w},
};

pub const WIDTH: f32 = 8.8;
pub const HEIGHT: f32 = 20.0;

pub struct Renderer {
    factory: ID2D1Factory,
    target_type: D2D1_RENDER_TARGET_TYPE,
    regular: IDWriteTextFormat,
    bold: IDWriteTextFormat,
    params: IDWriteRenderingParams,
    surface: Option<(ID2D1HwndRenderTarget, ID2D1SolidColorBrush)>,
}

impl Renderer {
    pub fn new(software: bool) -> Result<Self> {
        unsafe {
            let factory = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, None)?;
            let fonts: IDWriteFactory = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED)?;
            let font = |weight| -> Result<IDWriteTextFormat> {
                let format = fonts.CreateTextFormat(
                    w!("Consolas"),
                    None,
                    weight,
                    DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL,
                    16.0,
                    w!("en-US"),
                )?;
                format.SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)?;
                format.SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)?;
                Ok(format)
            };
            Ok(Self {
                factory,
                target_type: if software {
                    D2D1_RENDER_TARGET_TYPE_SOFTWARE
                } else {
                    D2D1_RENDER_TARGET_TYPE_DEFAULT
                },
                regular: font(DWRITE_FONT_WEIGHT_NORMAL)?,
                bold: font(DWRITE_FONT_WEIGHT_BOLD)?,
                params: super::dwrite::rendering_params(&fonts)?,
                surface: None,
            })
        }
    }

    pub fn draw(
        &mut self,
        hwnd: HWND,
        pixels: D2D_SIZE_U,
        dpi: f32,
        buffer: &Buffer,
        caret: Option<Position>,
    ) -> Result<()> {
        for _ in 0..2 {
            let result = self.paint(hwnd, pixels, dpi, buffer, caret);
            if result.as_ref().is_err_and(|error| error.code() == D2DERR_RECREATE_TARGET) {
                self.surface = None;
            } else {
                return result;
            }
        }
        Err(D2DERR_RECREATE_TARGET.into())
    }

    fn paint(
        &mut self,
        hwnd: HWND,
        pixels: D2D_SIZE_U,
        dpi: f32,
        buffer: &Buffer,
        caret: Option<Position>,
    ) -> Result<()> {
        unsafe {
            let default_bg = rgb(24, 24, 20);
            if self.surface.is_none() {
                let target = self.factory.CreateHwndRenderTarget(
                    &D2D1_RENDER_TARGET_PROPERTIES {
                        r#type: self.target_type,
                        ..Default::default()
                    },
                    &D2D1_HWND_RENDER_TARGET_PROPERTIES {
                        hwnd,
                        pixelSize: pixels,
                        ..Default::default()
                    },
                )?;
                target.SetTextRenderingParams(&self.params);
                let brush = target.CreateSolidColorBrush(&default_bg, None)?;
                self.surface = Some((target, brush));
            }
            let (target, brush) = self.surface.as_ref().unwrap();
            if target.GetPixelSize() != pixels {
                target.Resize(&pixels)?;
            }
            target.SetDpi(dpi, dpi);
            target.SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            target.BeginDraw();
            target.Clear(Some(&default_bg));

            // paint backgrounds first so the trailing cell of a wide glyph cannot erase it.
            for y in 0..buffer.area.height {
                for x in 0..buffer.area.width {
                    let cell = &buffer[(x, y)];
                    let reversed = cell.modifier.contains(Modifier::REVERSED);
                    let bg = if reversed {
                        color(cell.fg, rgb(220, 220, 220))
                    } else {
                        color(cell.bg, default_bg)
                    };
                    if bg != default_bg {
                        brush.SetColor(&bg);
                        target.FillRectangle(&bounds(x, y, 1.0), brush);
                    }
                }
            }
            let mut text = Vec::new();
            for y in 0..buffer.area.height {
                for x in 0..buffer.area.width {
                    let cell = &buffer[(x, y)];
                    if cell.symbol().trim().is_empty() || cell.modifier.contains(Modifier::HIDDEN) {
                        continue;
                    }
                    let reversed = cell.modifier.contains(Modifier::REVERSED);
                    let fg = if reversed {
                        color(cell.bg, default_bg)
                    } else {
                        color(cell.fg, rgb(220, 220, 220))
                    };
                    let format = if cell.modifier.contains(Modifier::BOLD) {
                        &self.bold
                    } else {
                        &self.regular
                    };
                    let columns = Span::raw(cell.symbol()).width().max(1);
                    text.clear();
                    text.extend(cell.symbol().encode_utf16());
                    brush.SetColor(&fg);
                    target.DrawText(
                        &text,
                        format,
                        &bounds(x, y, columns as f32),
                        brush,
                        D2D1_DRAW_TEXT_OPTIONS_CLIP,
                        DWRITE_MEASURING_MODE_NATURAL,
                    );
                }
            }
            if let Some(caret) = caret {
                let mut rect = bounds(caret.x, caret.y, 1.0);
                rect.top = rect.bottom - 2.0;
                brush.SetColor(&rgb(220, 220, 220));
                target.FillRectangle(&rect, brush);
            }
            target.EndDraw(None, None)
        }
    }
}

fn bounds(x: u16, y: u16, columns: f32) -> D2D_RECT_F {
    let left = f32::from(x) * WIDTH;
    let top = f32::from(y) * HEIGHT;
    D2D_RECT_F {
        left,
        top,
        right: left + WIDTH * columns,
        bottom: top + HEIGHT,
    }
}

pub fn rgb(r: u8, g: u8, b: u8) -> D2D1_COLOR_F {
    D2D1_COLOR_F {
        r: f32::from(r) / 255.0,
        g: f32::from(g) / 255.0,
        b: f32::from(b) / 255.0,
        a: 1.0,
    }
}

pub fn color(color: Color, default: D2D1_COLOR_F) -> D2D1_COLOR_F {
    const ANSI: [(u8, u8, u8); 16] = [
        (0, 0, 0),
        (128, 0, 0),
        (0, 128, 0),
        (128, 128, 0),
        (0, 0, 128),
        (128, 0, 128),
        (0, 128, 128),
        (192, 192, 192),
        (128, 128, 128),
        (255, 0, 0),
        (0, 255, 0),
        (255, 255, 0),
        (0, 0, 255),
        (255, 0, 255),
        (0, 255, 255),
        (255, 255, 255),
    ];
    let index = match color {
        Color::Reset => return default,
        Color::Rgb(r, g, b) => return rgb(r, g, b),
        Color::Indexed(index @ 16..=231) => {
            let index = index - 16;
            let level = |value: u8| {
                if value == 0 {
                    0
                } else {
                    55 + 40 * value
                }
            };
            return rgb(level(index / 36), level(index / 6 % 6), level(index % 6));
        }
        Color::Indexed(index @ 232..=255) => {
            let gray = 8 + 10 * (index - 232);
            return rgb(gray, gray, gray);
        }
        Color::Indexed(index) => usize::from(index),
        Color::Black => 0,
        Color::Red => 1,
        Color::Green => 2,
        Color::Yellow => 3,
        Color::Blue => 4,
        Color::Magenta => 5,
        Color::Cyan => 6,
        Color::Gray => 7,
        Color::DarkGray => 8,
        Color::LightRed => 9,
        Color::LightGreen => 10,
        Color::LightYellow => 11,
        Color::LightBlue => 12,
        Color::LightMagenta => 13,
        Color::LightCyan => 14,
        Color::White => 15,
    };
    let (r, g, b) = ANSI[index];
    rgb(r, g, b)
}
