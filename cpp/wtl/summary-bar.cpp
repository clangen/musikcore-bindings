#include "summary-bar.h"
#include "spectrum.h"
#include <commctrl.h>

namespace {
    void DrawCaption(HDC buffer, RECT bounds, HFONT font, const wchar_t* caption, bool playing, int shadowOffset) {
        constexpr UINT format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
        constexpr COLORREF ink = RGB(24, 24, 24);
        SetBkMode(buffer, TRANSPARENT);
        SetTextColor(buffer, ink);

        const int width = bounds.right;
        const int height = bounds.bottom;
        HDC shadow = playing ? CreateCompatibleDC(buffer) : nullptr;
        HBITMAP layer = shadow ? CreateCompatibleBitmap(buffer, width, height) : nullptr;
        if (layer) {
            auto oldBitmap = SelectObject(shadow, layer);
            auto oldFont = SelectObject(shadow, font);
            BitBlt(shadow, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
            SetBkMode(shadow, TRANSPARENT);
            DrawShadowText(shadow, caption, -1, &bounds, format, ink, RGB(185, 183, 177), 0, shadowOffset);

            // Both layers contain the same lettering, so the blend fades only the shadow.
            DrawTextW(buffer, caption, -1, &bounds, format);
            GdiAlphaBlend(buffer, 0, 0, width, height, shadow, 0, 0, width, height, { AC_SRC_OVER, 0, 128, 0 });
            SelectObject(shadow, oldFont);
            SelectObject(shadow, oldBitmap);
            DeleteObject(layer);
        }
        else {
            DrawTextW(buffer, caption, -1, &bounds, format);
        }
        if (shadow) {
            DeleteDC(shadow);
        }
    }
}

void DrawSummaryBar(HDC target, RECT bounds, HFONT font, const wchar_t* caption, const Spectrum* spectrum, bool playing,
    int shadowOffset) {
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    HDC buffer = CreateCompatibleDC(target);
    if (!buffer) {
        return;
    }
    HBITMAP bitmap = CreateCompatibleBitmap(target, width, height);
    if (bitmap) {
        auto oldBitmap = SelectObject(buffer, bitmap);
        auto oldFont = SelectObject(buffer, font);
        RECT frame { 0, 0, width, height };
        SetDCBrushColor(buffer, RGB(214, 211, 203));
        FillRect(buffer, &frame, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (spectrum) {
            spectrum->Draw(buffer, frame);
        }
        DrawCaption(buffer, frame, font, caption, playing, shadowOffset);
        BitBlt(target, bounds.left, bounds.top, width, height, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, oldFont);
        SelectObject(buffer, oldBitmap);
        DeleteObject(bitmap);
    }
    DeleteDC(buffer);
}
