#include "panel.h"

namespace wtl {
    namespace {
        RGBQUAD Tint(COLORREF color) {
            constexpr BYTE opacity = 128;
            return { BYTE(GetBValue(color) * opacity / 255), BYTE(GetGValue(color) * opacity / 255),
                BYTE(GetRValue(color) * opacity / 255), opacity };
        }
    }

    void FillPanel(HWND window, HDC dc, const RECT& bounds, COLORREF background) {
        if (!HasBackdrop(window)) {
            SetDCBrushColor(dc, background);
            FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            return;
        }
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = info.bmiHeader.biHeight = 1;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        const auto color = Tint(background);
        StretchDIBits(dc, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, 0, 0, 1, 1,
            &color, &info, DIB_RGB_COLORS, SRCCOPY);
    }

    void DrawPanelText(HWND window, HDC dc, const wchar_t* text, int length, RECT bounds, UINT format) {
        if (HasBackdrop(window)) {
            // Start with premultiplied pixels. Windows blends the glyphs into
            // this tint and preserves the coverage of each antialiased edge.
            HTHEME theme = OpenThemeData(window, L"WINDOW");
            if (theme) {
                DTTOPTS options { sizeof(options) };
                options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
                options.crText = GetTextColor(dc);
                const auto result = DrawThemeTextEx(theme, dc, 0, 0, text, length, format, &bounds, &options);
                CloseThemeData(theme);
                if (SUCCEEDED(result)) {
                    return;
                }
            }
        }
        DrawTextW(dc, text, length, &bounds, format);
    }

    void FinishPanel(HPAINTBUFFER handle, RECT bounds) {
        RGBQUAD* pixels = nullptr;
        int stride = 0;
        if (FAILED(GetBufferedPaintBits(handle, &pixels, &stride))) {
            BufferedPaintSetAlpha(handle, nullptr, 255);
            return;
        }

        GdiFlush();
        for (int y = 0; y < bounds.bottom - bounds.top; ++y) {
            auto row = pixels + y * stride;
            for (int x = 0; x < bounds.right - bounds.left; ++x) {
                auto& pixel = row[x];
                // GDI fills clear alpha. Leave composited text alone.
                if (pixel.rgbReserved == 0) {
                    pixel.rgbReserved = 255;
                }
            }
        }
    }
}
