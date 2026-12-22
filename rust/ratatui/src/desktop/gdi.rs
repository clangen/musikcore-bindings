use super::{
    dwrite, grid_boundary,
    renderer::{HEIGHT, WIDTH, color, rgb},
};
use ratatui::{buffer::Buffer, layout::Position, style::Modifier, text::Span};
use std::{io, ptr};
use windows::Win32::Graphics::Direct2D::Common::{D2D_SIZE_U, D2D1_COLOR_F};
use windows_sys::{
    Win32::{
        Foundation::{HWND, RECT},
        Graphics::Gdi::*,
    },
    w,
};

const GLASS_KEY: u32 = 0x0001_0203;
const GLASS_TINT: u32 = 0x900e_0e_0b;

#[derive(Default)]
pub struct Renderer {
    surface: Option<Surface>,
    text: Option<dwrite::Text>,
}

struct WindowDc(HWND, HDC);

impl Drop for WindowDc {
    fn drop(&mut self) {
        unsafe {
            ReleaseDC(self.0, self.1);
        }
    }
}

enum Bitmap {
    Plain(PlainBitmap),
    DirectWrite(dwrite::Surface),
}

impl Bitmap {
    fn dc(&self) -> HDC {
        match self {
            Self::Plain(bitmap) => bitmap.dc,
            Self::DirectWrite(bitmap) => bitmap.dc,
        }
    }
}

struct Surface {
    bitmap: Bitmap,
    pixels: D2D_SIZE_U,
    dpi: f32,
}

struct PlainBitmap {
    dc: HDC,
    bitmap: HBITMAP,
    previous_bitmap: HGDIOBJ,
    font: HFONT,
}

impl PlainBitmap {
    fn new(output: HDC, pixels: D2D_SIZE_U, dpi: f32) -> io::Result<Self> {
        let mut surface = Self {
            dc: unsafe { CreateCompatibleDC(output) },
            bitmap: ptr::null_mut(),
            previous_bitmap: ptr::null_mut(),
            font: ptr::null_mut(),
        };
        if surface.dc.is_null() {
            return Err(io::Error::other("could not create the GDI back buffer DC"));
        }
        surface.bitmap =
            unsafe { CreateCompatibleBitmap(output, pixels.width as i32, pixels.height as i32) };
        if surface.bitmap.is_null() {
            return Err(io::Error::other("could not create the GDI back buffer bitmap"));
        }
        surface.previous_bitmap = unsafe { SelectObject(surface.dc, surface.bitmap) };
        if surface.previous_bitmap.is_null() {
            return Err(io::Error::other("could not select the GDI back buffer bitmap"));
        }
        surface.font = unsafe {
            CreateFontW(
                -(16.0 * dpi / 96.0).round() as i32,
                0,
                0,
                0,
                FW_NORMAL as i32,
                0,
                0,
                0,
                DEFAULT_CHARSET.into(),
                OUT_DEFAULT_PRECIS.into(),
                CLIP_DEFAULT_PRECIS.into(),
                CLEARTYPE_QUALITY.into(),
                FIXED_PITCH.into(),
                w!("Consolas"),
            )
        };
        if surface.font.is_null() {
            return Err(io::Error::other("could not create the GDI text font"));
        }
        unsafe {
            SelectObject(surface.dc, GetStockObject(DC_BRUSH));
            SelectObject(surface.dc, surface.font);
            SetBkMode(surface.dc, TRANSPARENT as i32);
        }
        Ok(surface)
    }
}

impl Surface {
    fn fill(&self, rect: &RECT, value: D2D1_COLOR_F) {
        unsafe {
            let dc = self.bitmap.dc();
            SetDCBrushColor(dc, colorref(value));
            FillRect(dc, rect, GetStockObject(DC_BRUSH));
        }
    }
}

impl Drop for PlainBitmap {
    fn drop(&mut self) {
        unsafe {
            if !self.dc.is_null() {
                if !self.previous_bitmap.is_null() {
                    SelectObject(self.dc, self.previous_bitmap);
                }
                DeleteDC(self.dc);
            }
            if !self.font.is_null() {
                DeleteObject(self.font);
            }
            if !self.bitmap.is_null() {
                DeleteObject(self.bitmap);
            }
        }
    }
}

impl Renderer {
    pub fn directwrite() -> windows::core::Result<Self> {
        Ok(Self {
            text: Some(dwrite::Text::new()?),
            surface: None,
        })
    }

    pub fn draw(
        &mut self,
        hwnd: HWND,
        pixels: D2D_SIZE_U,
        dpi: f32,
        buffer: &Buffer,
        caret: Option<Position>,
        glass: bool,
    ) -> Result<(), Box<dyn std::error::Error>> {
        let output = unsafe { GetDC(hwnd) };
        if output.is_null() {
            return Err(io::Error::other("could not get the window GDI DC").into());
        }
        let output = WindowDc(hwnd, output);
        let scale = dpi / 96.0;
        if self
            .surface
            .as_ref()
            .is_none_or(|surface| surface.pixels != pixels || surface.dpi != dpi)
        {
            let bitmap = if let Some(text) = &self.text {
                Bitmap::DirectWrite(text.surface(output.1, pixels.width, pixels.height, scale)?)
            } else {
                Bitmap::Plain(PlainBitmap::new(output.1, pixels, dpi)?)
            };
            self.surface = Some(Surface {
                bitmap,
                pixels,
                dpi,
            });
        }
        let surface = self.surface.as_ref().expect("GDI back buffer was created");
        let dc = surface.bitmap.dc();
        let default_bg = rgb(24, 24, 20);
        let default_fg = rgb(220, 220, 220);
        surface.fill(
            &RECT {
                left: 0,
                top: 0,
                right: pixels.width as i32,
                bottom: pixels.height as i32,
            },
            if glass {
                rgb((GLASS_KEY >> 16) as u8, (GLASS_KEY >> 8) as u8, GLASS_KEY as u8)
            } else {
                default_bg
            },
        );

        let background = |cell: &ratatui::buffer::Cell| {
            if cell.modifier.contains(Modifier::REVERSED) {
                color(cell.fg, default_fg)
            } else {
                color(cell.bg, default_bg)
            }
        };
        let mut text = Vec::new();
        let mut draw_text = |on_default: bool| -> windows::core::Result<()> {
            if let Bitmap::DirectWrite(bitmap) = &surface.bitmap {
                bitmap.set_transparent_background(glass && on_default)?;
            }
            for y in 0..buffer.area.height {
                for x in 0..buffer.area.width {
                    let cell = &buffer[(x, y)];
                    if cell.symbol().trim().is_empty() || cell.modifier.contains(Modifier::HIDDEN) {
                        continue;
                    }
                    if (background(cell) == default_bg) != on_default {
                        continue;
                    }
                    let reversed = cell.modifier.contains(Modifier::REVERSED);
                    let fg = if reversed {
                        color(cell.bg, default_bg)
                    } else {
                        color(cell.fg, default_fg)
                    };
                    let cell_rect = bounds(x, y, 1.0, scale);
                    if draw_box_border(surface, &cell_rect, cell.symbol(), fg, scale) {
                        continue;
                    }
                    if let (Some(text), Bitmap::DirectWrite(bitmap)) =
                        (&mut self.text, &surface.bitmap)
                    {
                        text.draw(
                            bitmap,
                            x,
                            y,
                            cell.symbol(),
                            cell.modifier.contains(Modifier::BOLD),
                            colorref(fg),
                        )?;
                        continue;
                    }
                    let rect = bounds(x, y, Span::raw(cell.symbol()).width().max(1) as f32, scale);
                    text.clear();
                    text.extend(cell.symbol().encode_utf16());
                    unsafe {
                        SetTextColor(dc, colorref(fg));
                        ExtTextOutW(
                            dc,
                            rect.left,
                            rect.top,
                            ETO_CLIPPED,
                            &rect,
                            text.as_ptr(),
                            text.len() as u32,
                            ptr::null(),
                        );
                    }
                }
            }
            Ok(())
        };

        // DirectWrite glyphs can extend a pixel past their cells. Paint solid
        // backgrounds over that fringe before drawing the highlighted text.
        draw_text(true)?;
        for y in 0..buffer.area.height {
            for x in 0..buffer.area.width {
                let bg = background(&buffer[(x, y)]);
                if bg != default_bg {
                    surface.fill(&bounds(x, y, 1.0, scale), bg);
                }
            }
        }
        draw_text(false)?;
        if let Some(caret) = caret {
            let mut rect = bounds(caret.x, caret.y, 1.0, scale);
            rect.top = rect.bottom - (2.0 * scale).round() as i32;
            surface.fill(&rect, default_fg);
        }
        if glass {
            prepare_glass(dc, pixels)?;
        }
        if unsafe {
            BitBlt(output.1, 0, 0, pixels.width as i32, pixels.height as i32, dc, 0, 0, SRCCOPY)
        } == 0
        {
            return Err(io::Error::other("could not present the GDI back buffer").into());
        }
        Ok(())
    }
}

// The font's box glyphs leave a blank row at some cell joins.
fn draw_box_border(
    surface: &Surface,
    rect: &RECT,
    symbol: &str,
    color: D2D1_COLOR_F,
    scale: f32,
) -> bool {
    const UP: u8 = 1;
    const DOWN: u8 = 2;
    const LEFT: u8 = 4;
    const RIGHT: u8 = 8;
    let edges = match symbol {
        "│" => UP | DOWN,
        "─" => LEFT | RIGHT,
        "┌" => DOWN | RIGHT,
        "┐" => DOWN | LEFT,
        "└" => UP | RIGHT,
        "┘" => UP | LEFT,
        "├" => UP | DOWN | RIGHT,
        "┤" => UP | DOWN | LEFT,
        "┬" => DOWN | LEFT | RIGHT,
        "┴" => UP | LEFT | RIGHT,
        "┼" => UP | DOWN | LEFT | RIGHT,
        _ => return false,
    };

    let thickness = (scale.round() as i32).max(1);
    let center_x = rect.left + (rect.right - rect.left - thickness) / 2;
    let center_y = rect.top + (rect.bottom - rect.top - thickness) / 2;
    let center_right = center_x + thickness;
    let center_bottom = center_y + thickness;
    if edges & (UP | DOWN) != 0 {
        surface.fill(
            &RECT {
                left: center_x,
                right: center_right,
                top: if edges & UP != 0 {
                    rect.top
                } else {
                    center_y
                },
                bottom: if edges & DOWN != 0 {
                    rect.bottom
                } else {
                    center_bottom
                },
            },
            color,
        );
    }
    if edges & (LEFT | RIGHT) != 0 {
        surface.fill(
            &RECT {
                left: if edges & LEFT != 0 {
                    rect.left
                } else {
                    center_x
                },
                right: if edges & RIGHT != 0 {
                    rect.right
                } else {
                    center_right
                },
                top: center_y,
                bottom: center_bottom,
            },
            color,
        );
    }
    true
}

fn prepare_glass(dc: HDC, pixels: D2D_SIZE_U) -> io::Result<()> {
    let mut bitmap = DIBSECTION::default();
    unsafe {
        GdiFlush();
        let handle = GetCurrentObject(dc, OBJ_BITMAP as u32);
        if GetObjectW(handle, size_of::<DIBSECTION>() as i32, (&raw mut bitmap).cast())
            != size_of::<DIBSECTION>() as i32
            || bitmap.dsBm.bmBitsPixel != 32
            || bitmap.dsBm.bmBits.is_null()
            || bitmap.dsBm.bmWidth as u32 != pixels.width
            || bitmap.dsBm.bmHeight.unsigned_abs() != pixels.height
            || bitmap.dsBm.bmWidthBytes as u32 != pixels.width * 4
        {
            return Err(io::Error::other("DirectWrite did not supply a 32-bit glass bitmap"));
        }
        let len = pixels.width as usize * pixels.height as usize;
        let pixels = std::slice::from_raw_parts_mut(bitmap.dsBm.bmBits.cast::<u32>(), len);
        for pixel in pixels {
            let rgb = *pixel & 0x00ff_ffff;
            // GDI's writes leave alpha unset. Keep text and controls opaque and
            // give the unpainted backdrop a premultiplied dark tint.
            *pixel = if rgb == GLASS_KEY {
                GLASS_TINT
            } else {
                rgb | 0xff00_0000
            };
        }
    }
    Ok(())
}

fn bounds(x: u16, y: u16, columns: f32, scale: f32) -> RECT {
    let x = f32::from(x);
    let y = f32::from(y);
    RECT {
        left: grid_boundary(x, WIDTH * scale),
        top: grid_boundary(y, HEIGHT * scale),
        right: grid_boundary(x + columns, WIDTH * scale),
        bottom: grid_boundary(y + 1.0, HEIGHT * scale),
    }
}

fn colorref(color: D2D1_COLOR_F) -> u32 {
    let byte = |value: f32| (value * 255.0).round() as u32;
    byte(color.r) | (byte(color.g) << 8) | (byte(color.b) << 16)
}

#[cfg(test)]
mod tests {
    use super::*;
    use ratatui::{layout::Rect, style::Color};
    use windows_sys::Win32::UI::WindowsAndMessaging::{CreateWindowExW, DestroyWindow};

    fn test_window(pixels: D2D_SIZE_U) -> HWND {
        let hwnd = unsafe {
            CreateWindowExW(
                0,
                w!("STATIC"),
                ptr::null(),
                0,
                0,
                0,
                pixels.width as i32,
                pixels.height as i32,
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null(),
            )
        };
        assert!(!hwnd.is_null());
        hwnd
    }

    #[test]
    fn selection_keeps_opaque_text_when_glass_changes() {
        let mut buffer = Buffer::empty(Rect::new(0, 0, 3, 1));
        for x in 0..3 {
            buffer[(x, 0)].set_char('A');
        }
        let selected = &mut buffer[(1, 0)];
        selected.set_fg(Color::Rgb(166, 226, 46));
        selected.set_bg(Color::Rgb(24, 24, 20));
        selected.modifier = Modifier::REVERSED;
        let pixels = D2D_SIZE_U {
            width: 27,
            height: 20,
        };
        let hwnd = test_window(pixels);
        let mut renderer = Renderer::directwrite().unwrap();
        let mut draw = |glass| {
            renderer.draw(hwnd, pixels, 96.0, &buffer, None, glass).unwrap();
            let dc = renderer.surface.as_ref().unwrap().bitmap.dc();
            let bounds = bounds(1, 0, 1.0, 1.0);
            let mut row = Vec::new();
            for y in bounds.top..bounds.bottom {
                for x in bounds.left..bounds.right {
                    row.push(unsafe { GetPixel(dc, x, y) });
                }
            }
            row
        };
        let opaque = draw(false);
        let acrylic = draw(true);
        let restored = draw(false);
        unsafe { DestroyWindow(hwnd) };

        let green = colorref(rgb(166, 226, 46));
        assert!(opaque.contains(&green));
        assert!(opaque.iter().any(|&pixel| pixel != green));
        assert_eq!(acrylic, opaque);
        assert_eq!(restored, opaque);
    }

    #[test]
    fn box_borders_join_on_the_pixel_grid() {
        let mut buffer = Buffer::empty(Rect::new(0, 0, 3, 3));
        for (y, row) in ["┌─┐", "│ │", "└─┘"].iter().enumerate() {
            for (x, symbol) in row.chars().enumerate() {
                buffer[(x as u16, y as u16)].set_char(symbol);
            }
        }
        for dpi in [96.0, 120.0, 144.0] {
            let scale = dpi / 96.0;
            let last_cell = bounds(2, 2, 1.0, scale);
            let pixels = D2D_SIZE_U {
                width: last_cell.right as u32,
                height: last_cell.bottom as u32,
            };
            let hwnd = test_window(pixels);
            let mut renderers = [Renderer::default(), Renderer::directwrite().unwrap()];
            let result = renderers
                .iter_mut()
                .try_for_each(|renderer| renderer.draw(hwnd, pixels, dpi, &buffer, None, false));
            unsafe { DestroyWindow(hwnd) };
            result.unwrap();

            let background = colorref(rgb(24, 24, 20));
            let first = bounds(0, 0, 1.0, scale);
            let center = |first, last| first + (last - first) / 2;
            for (renderer, name) in renderers.iter().zip(["plain GDI", "GDI with DirectWrite"]) {
                let dc = renderer.surface.as_ref().unwrap().bitmap.dc();
                let rows: Vec<_> = (center(first.top, first.bottom)
                    ..center(last_cell.top, last_cell.bottom))
                    .filter(|&y| {
                        (first.left..first.right)
                            .all(|x| unsafe { GetPixel(dc, x, y) } == background)
                    })
                    .collect();
                let columns: Vec<_> = (center(first.left, first.right)
                    ..center(last_cell.left, last_cell.right))
                    .filter(|&x| {
                        (first.top..first.bottom)
                            .all(|y| unsafe { GetPixel(dc, x, y) } == background)
                    })
                    .collect();
                assert!(
                    rows.is_empty() && columns.is_empty(),
                    "{name} at {dpi} DPI: gaps at rows {rows:?}, columns {columns:?}"
                );
            }
        }
    }
}
