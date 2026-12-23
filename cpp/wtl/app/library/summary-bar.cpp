#include "summary-bar.h"
#include "shared/theme/theme.h"
#include "app/playback/spectrum.h"
#include "shared/drawing/panel.h"

void DrawSummaryBar(
    HWND window, HDC target, RECT bounds, HFONT font, const wchar_t* caption, const Spectrum* spectrum) {
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;

    if (width <= 0 || height <= 0) {
        return;
    }

    wtl::PaintPanel(window, target, bounds, [&](HDC dc) {
        SelectObject(dc, font);
        RECT frame = bounds;
        wtl::FillPanel(window, dc, frame, wtl::Theme::Current().background);

        if (spectrum) {
            spectrum->Draw(window, dc, frame);
        }

        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, wtl::Theme::Current().foreground);
        wtl::DrawPanelText(window, dc, caption, -1, frame, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    });
}

namespace {
    constexpr UINT HeadingFormat = DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
    constexpr UINT DetailFormat = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX;

    int TextHeight(HDC dc, HFONT font, int width, const std::wstring& text, UINT flags) {
        RECT bounds { 0, 0, width, 0 };
        const auto old = SelectObject(dc, font);
        DrawTextW(dc, text.c_str(), -1, &bounds, flags | DT_CALCRECT);
        SelectObject(dc, old);
        return bounds.bottom;
    }
}

void ConnectionMessage::SetFonts(HFONT regular, int headingSize, int detailSize, int spacing) {
    ClearFonts();
    connectingFont = regular;
    gap = spacing;

    LOGFONTW face {};
    wcscpy_s(face.lfFaceName, L"Segoe UI");
    face.lfHeight = -headingSize;
    face.lfWeight = FW_SEMIBOLD;
    headingFont = CreateFontIndirectW(&face);

    face.lfWeight = FW_NORMAL;
    face.lfHeight = -detailSize;
    detailFont = CreateFontIndirectW(&face);
}

void ConnectionMessage::ClearFonts() {
    DeleteObject(headingFont);
    DeleteObject(detailFont);
    connectingFont = headingFont = detailFont = nullptr;
}

int ConnectionMessage::Height(HWND window, int width) const {
    HDC dc = GetDC(window);
    int height = TextHeight(dc, TitleFont(), width, title, HeadingFormat);
    if (!detail.empty()) {
        height += gap + TextHeight(dc, detailFont, width, detail, DetailFormat);
    }
    ReleaseDC(window, dc);
    return height;
}

void ConnectionMessage::Draw(HWND window, HDC target, RECT bounds) const {
    wtl::PaintPanel(window, target, bounds, [&](HDC dc) {
        const auto& palette = wtl::Theme::Current();
        wtl::FillPanel(window, dc, bounds, palette.background);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, palette.foreground);
        SelectObject(dc, TitleFont());
        RECT line = bounds;
        wtl::DrawPanelText(window, dc, title.c_str(), -1, line, HeadingFormat);
        if (!detail.empty()) {
            line.top += TextHeight(dc, TitleFont(), bounds.right - bounds.left, title, HeadingFormat) + gap;
            SetTextColor(dc, palette.mutedForeground);
            SelectObject(dc, detailFont);
            wtl::DrawPanelText(window, dc, detail.c_str(), -1, line, DetailFormat | DT_END_ELLIPSIS);
        }
    });
}
