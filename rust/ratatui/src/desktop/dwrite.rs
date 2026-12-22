use super::renderer::{HEIGHT, WIDTH};
use ratatui::text::Span;
use std::{collections::HashMap, ffi::c_void};
use windows::{
    Win32::{
        Foundation::COLORREF,
        Graphics::{DirectWrite::*, Gdi},
    },
    core::{BOOL, IUnknown, Interface, Ref, Result, implement, w},
};
use windows_sys::Win32::Graphics::Gdi::HDC;

pub(super) fn rendering_params(factory: &IDWriteFactory) -> Result<IDWriteRenderingParams> {
    unsafe {
        let defaults = factory.CreateRenderingParams()?;
        // Keep dark text legible when a selection reverses the foreground and background.
        factory.CreateCustomRenderingParams(
            1.0,
            defaults.GetEnhancedContrast(),
            defaults.GetClearTypeLevel(),
            defaults.GetPixelGeometry(),
            defaults.GetRenderingMode(),
        )
    }
}

#[test]
fn selection_gamma_preserves_display_settings() -> Result<()> {
    unsafe {
        let factory: IDWriteFactory = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED)?;
        let defaults = factory.CreateRenderingParams()?;
        let params = rendering_params(&factory)?;
        assert_eq!(params.GetGamma(), 1.0);
        assert_eq!(params.GetClearTypeLevel(), defaults.GetClearTypeLevel());
        assert_eq!(params.GetPixelGeometry(), defaults.GetPixelGeometry());
        assert_eq!(params.GetEnhancedContrast(), defaults.GetEnhancedContrast());
        assert_eq!(params.GetRenderingMode(), defaults.GetRenderingMode());
    }
    Ok(())
}

pub struct Text {
    factory: IDWriteFactory,
    interop: IDWriteGdiInterop,
    params: IDWriteRenderingParams,
    formats: [IDWriteTextFormat; 2],
    layouts: [HashMap<String, IDWriteTextLayout>; 2],
}

impl Text {
    pub fn new() -> Result<Self> {
        unsafe {
            let factory: IDWriteFactory = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED)?;
            let font = |weight| -> Result<_> {
                let format = factory.CreateTextFormat(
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
            let formats = [font(DWRITE_FONT_WEIGHT_NORMAL)?, font(DWRITE_FONT_WEIGHT_BOLD)?];
            Ok(Self {
                interop: factory.GetGdiInterop()?,
                params: rendering_params(&factory)?,
                factory,
                formats,
                layouts: Default::default(),
            })
        }
    }

    pub fn surface(&self, reference: HDC, width: u32, height: u32, scale: f32) -> Result<Surface> {
        unsafe {
            let target =
                self.interop.CreateBitmapRenderTarget(Some(Gdi::HDC(reference)), width, height)?;
            target.SetPixelsPerDip(scale)?;
            let dc = target.GetMemoryDC().0;
            let antialias = target.cast::<IDWriteBitmapRenderTarget1>().ok();
            let renderer = Glyphs {
                target,
                params: self.params.clone(),
            }
            .into();
            Ok(Surface {
                dc,
                renderer,
                antialias,
            })
        }
    }

    pub fn draw(
        &mut self,
        surface: &Surface,
        x: u16,
        y: u16,
        text: &str,
        bold: bool,
        color: u32,
    ) -> Result<()> {
        let index = usize::from(bold);
        let cache = &mut self.layouts[index];
        let layout = if let Some(layout) = cache.get(text) {
            layout
        } else {
            const MAX_CACHED_LAYOUTS: usize = 512;
            if cache.len() >= MAX_CACHED_LAYOUTS {
                cache.clear();
            }
            let utf16: Vec<_> = text.encode_utf16().collect();
            let width = Span::raw(text).width().max(1) as f32 * WIDTH;
            let layout = unsafe {
                self.factory.CreateTextLayout(&utf16, &self.formats[index], width, HEIGHT)?
            };
            cache.entry(text.to_owned()).or_insert(layout)
        };
        // DirectWrite calls the glyph renderer synchronously during Draw().
        unsafe {
            layout.Draw(
                Some((&raw const color).cast()),
                &surface.renderer,
                f32::from(x) * WIDTH,
                f32::from(y) * HEIGHT,
            )
        }
    }
}

pub struct Surface {
    pub dc: HDC,
    renderer: IDWriteTextRenderer,
    antialias: Option<IDWriteBitmapRenderTarget1>,
}

impl Surface {
    pub fn set_transparent_background(&self, transparent: bool) -> Result<()> {
        let Some(target) = &self.antialias else {
            return Ok(());
        };
        let mode = if transparent {
            DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE
        } else {
            DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE
        };
        unsafe {
            if target.GetTextAntialiasMode() != mode {
                target.SetTextAntialiasMode(mode)?;
            }
        }
        Ok(())
    }
}

#[implement(IDWriteTextRenderer)]
struct Glyphs {
    target: IDWriteBitmapRenderTarget,
    params: IDWriteRenderingParams,
}

impl IDWritePixelSnapping_Impl for Glyphs_Impl {
    fn IsPixelSnappingDisabled(&self, _: *const c_void) -> Result<BOOL> {
        Ok(BOOL(0))
    }

    fn GetCurrentTransform(&self, _: *const c_void, transform: *mut DWRITE_MATRIX) -> Result<()> {
        unsafe { self.target.GetCurrentTransform(transform) }
    }

    fn GetPixelsPerDip(&self, _: *const c_void) -> Result<f32> {
        Ok(unsafe { self.target.GetPixelsPerDip() })
    }
}

impl IDWriteTextRenderer_Impl for Glyphs_Impl {
    fn DrawGlyphRun(
        &self,
        context: *const c_void,
        x: f32,
        y: f32,
        mode: DWRITE_MEASURING_MODE,
        run: *const DWRITE_GLYPH_RUN,
        _: *const DWRITE_GLYPH_RUN_DESCRIPTION,
        _: Ref<IUnknown>,
    ) -> Result<()> {
        let color = COLORREF(unsafe { *context.cast::<u32>() });
        unsafe { self.target.DrawGlyphRun(x, y, mode, run, &self.params, color, None) }
    }

    fn DrawUnderline(
        &self,
        _: *const c_void,
        _: f32,
        _: f32,
        _: *const DWRITE_UNDERLINE,
        _: Ref<IUnknown>,
    ) -> Result<()> {
        Ok(())
    }

    fn DrawStrikethrough(
        &self,
        _: *const c_void,
        _: f32,
        _: f32,
        _: *const DWRITE_STRIKETHROUGH,
        _: Ref<IUnknown>,
    ) -> Result<()> {
        Ok(())
    }

    fn DrawInlineObject(
        &self,
        _: *const c_void,
        _: f32,
        _: f32,
        _: Ref<IDWriteInlineObject>,
        _: BOOL,
        _: BOOL,
        _: Ref<IUnknown>,
    ) -> Result<()> {
        Ok(())
    }
}
