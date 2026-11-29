#include "summary-bar.h"
#include "theme.h"
#include "spectrum.h"
#include "buffered-paint.h"
void DrawSummaryBar(HDC target, RECT bounds, HFONT font, const wchar_t* caption, const Spectrum* spectrum) {
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    PaintBuffered(target, bounds, [&](HDC dc) {
        SelectObject(dc, font);
        RECT frame = bounds;
        SetDCBrushColor(dc, Theme::Current().background);
        FillRect(dc, &frame, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (spectrum) {
            spectrum->Draw(dc, frame);
        }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, Theme::Current().foreground);
        DrawTextW(dc, caption, -1, &frame, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    });
}
