#include "../buffered-paint.h"
#undef NDEBUG
#include <cassert>

int main() {
    HDC screen = GetDC(nullptr);
    assert(screen);
    HDC target = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 32, 24);
    assert(target && bitmap);
    HGDIOBJ previous = SelectObject(target, bitmap);
    RECT whole { 0, 0, 32, 24 };
    SetDCBrushColor(target, RGB(10, 20, 30));
    FillRect(target, &whole, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    // The painter uses owner-draw coordinates and must respect the caller's clip.
    int saved = SaveDC(target);
    IntersectClipRect(target, 8, 8, 16, 14);
    RECT item { 4, 5, 20, 18 };
    PaintBuffered(target, item, [&](HDC dc) {
        SetDCBrushColor(dc, RGB(100, 110, 120));
        FillRect(dc, &item, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    });
    RestoreDC(target, saved);
    assert(GetPixel(target, 9, 9) == RGB(100, 110, 120));
    assert(GetPixel(target, 5, 6) == RGB(10, 20, 30));
    assert(GetPixel(target, 21, 19) == RGB(10, 20, 30));

    SelectObject(target, previous);
    DeleteObject(bitmap);
    DeleteDC(target);
    ReleaseDC(nullptr, screen);
}
