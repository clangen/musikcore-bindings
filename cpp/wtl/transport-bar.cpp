#include "transport-bar.h"
#include <windowsx.h>
#include <algorithm>

namespace {
    bool Vertical(HWND bar) {
        return (GetWindowLongPtrW(bar, GWL_STYLE) & TBS_VERT) != 0;
    }

    RECT Channel(HWND bar) {
        RECT r {};
        GetClientRect(bar, &r);
        const int thickness = MulDiv(10, GetDpiForWindow(bar), 96);
        if (Vertical(bar)) {
            r.left = (r.right - thickness) / 2;
            r.right = r.left + thickness;
            InflateRect(&r, 0, -2);
        }
        else {
            r.top = (r.bottom - thickness) / 2;
            r.bottom = r.top + thickness;
            InflateRect(&r, -2, 0);
        }
        return r;
    }

    LRESULT CALLBACK BarInput(HWND bar, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        if (message == TBM_SETPOS && w) {
            const auto before = SendMessageW(bar, TBM_GETPOS, 0, 0);
            const auto result = DefSubclassProc(bar, message, FALSE, l);
            // The native control invalidates only the thumb. Our fill spans the channel.
            if (SendMessageW(bar, TBM_GETPOS, 0, 0) != before) {
                InvalidateRect(bar, nullptr, FALSE);
            }
            return result;
        }
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
            SetFocus(bar);
            SetCapture(bar);
        }
        else if ((message != WM_LBUTTONUP && message != WM_MOUSEMOVE) || GetCapture() != bar) {
            return DefSubclassProc(bar, message, w, l);
        }
        auto rect = Channel(bar);
        bool vertical = Vertical(bar);
        int length = vertical ? rect.bottom - rect.top : rect.right - rect.left;
        int offset = vertical ? GET_Y_LPARAM(l) - rect.top : GET_X_LPARAM(l) - rect.left;
        int maximum = int(SendMessageW(bar, TBM_GETRANGEMAX, 0, 0));
        int position = MulDiv(std::clamp(offset, 0, std::max(1, length - 1)), maximum, std::max(1, length - 1));
        SendMessageW(bar, TBM_SETPOS, TRUE, position);
        bool finished = message == WM_LBUTTONUP;
        if (finished) {
            ReleaseCapture();
        }
        SendMessageW(GetParent(bar), vertical ? WM_VSCROLL : WM_HSCROLL,
            MAKEWPARAM(finished ? TB_ENDTRACK : TB_THUMBTRACK, position), (LPARAM) bar);
        return 0;
    }
}

void ConfigureTransportBar(HWND bar) {
    SetWindowSubclass(bar, BarInput, 1, 0);
}

static LRESULT PaintTransportBar(const NMCUSTOMDRAW& draw, bool centered) {
    if (draw.dwDrawStage != CDDS_PREPAINT) {
        return CDRF_DODEFAULT;
    }
    HWND bar = draw.hdr.hwndFrom;
    auto brush = (HBRUSH) GetStockObject(DC_BRUSH);
    SetDCBrushColor(draw.hdc, RGB(214, 211, 203));
    RECT client {};
    GetClientRect(bar, &client);
    FillRect(draw.hdc, &client, brush);
    RECT channel = Channel(bar);
    FrameRect(draw.hdc, &channel, GetSysColorBrush(COLOR_3DSHADOW));
    InflateRect(&channel, -1, -1);
    int value = int(SendMessageW(bar, TBM_GETPOS, 0, 0));
    int maximum = int(SendMessageW(bar, TBM_GETRANGEMAX, 0, 0));
    if (centered) {
        int middle = (channel.top + channel.bottom - 1) / 2;
        int marker = channel.top + MulDiv(channel.bottom - channel.top - 1, value, maximum);
        RECT fill { channel.left, std::min(middle, marker), channel.right, std::max(middle, marker) + 1 };
        SetDCBrushColor(draw.hdc, RGB(19, 41, 89));
        FillRect(draw.hdc, &fill, brush);
        RECT thumb { channel.left - 2, marker, channel.right + 2, marker + 1 };
        FillRect(draw.hdc, &thumb, brush);
        if (GetFocus() == bar && !(SendMessageW(bar, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
            DrawFocusRect(draw.hdc, &client);
        }
        return CDRF_SKIPDEFAULT;
    }
    if (Vertical(bar)) {
        channel.top += MulDiv(channel.bottom - channel.top, value, maximum);
    }
    else {
        channel.right = channel.left + MulDiv(channel.right - channel.left, value, maximum);
    }
    SetDCBrushColor(draw.hdc, RGB(19, 41, 89));
    FillRect(draw.hdc, &channel, brush);
    if (GetFocus() == bar && !(SendMessageW(bar, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
        DrawFocusRect(draw.hdc, &client);
    }
    return CDRF_SKIPDEFAULT;
}

LRESULT DrawTransportBar(const NMCUSTOMDRAW& draw, bool centered) {
    if (draw.dwDrawStage != CDDS_PREPAINT) {
        return CDRF_DODEFAULT;
    }
    RECT client {};
    GetClientRect(draw.hdr.hwndFrom, &client);
    int width = client.right - client.left, height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return CDRF_SKIPDEFAULT;
    }
    HDC buffer = CreateCompatibleDC(draw.hdc);
    HBITMAP bitmap = buffer ? CreateCompatibleBitmap(draw.hdc, width, height) : nullptr;
    if (!bitmap) {
        if (buffer) {
            DeleteDC(buffer);
        }
        return PaintTransportBar(draw, centered);
    }
    auto previous = SelectObject(buffer, bitmap);
    auto buffered = draw;
    buffered.hdc = buffer;
    PaintTransportBar(buffered, centered);
    BitBlt(draw.hdc, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, previous);
    DeleteObject(bitmap);
    DeleteDC(buffer);
    return CDRF_SKIPDEFAULT;
}
