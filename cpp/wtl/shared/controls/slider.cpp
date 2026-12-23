#include "slider.h"
#include "theme/theme.h"
#include "drawing/panel.h"
#include <windowsx.h>
#include <algorithm>

namespace wtl {
    namespace {
        bool Vertical(HWND bar) {
            return (GetWindowLongPtrW(bar, GWL_STYLE) & TBS_VERT) != 0;
        }

        RECT Channel(HWND bar) {
            RECT r {};
            GetClientRect(bar, &r);
            const auto dpi = GetDpiForWindow(bar);
            const int thickness = MulDiv(10, dpi, USER_DEFAULT_SCREEN_DPI);
            const int inset = MulDiv(2, dpi, USER_DEFAULT_SCREEN_DPI);

            if (Vertical(bar)) {
                r.left = (r.right - thickness) / 2;
                r.right = r.left + thickness;
                InflateRect(&r, 0, -inset);
            }
            else {
                r.top = (r.bottom - thickness) / 2;
                r.bottom = r.top + thickness;
                InflateRect(&r, -inset, 0);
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
            const int minimum = int(SendMessageW(bar, TBM_GETRANGEMIN, 0, 0));
            const int maximum = int(SendMessageW(bar, TBM_GETRANGEMAX, 0, 0));
            const int span = std::max(1, length - 1);
            const int position = minimum + MulDiv(std::clamp(offset, 0, span), maximum - minimum, span);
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

    bool Slider::Attach(HWND bar) {
        wchar_t name[32] {};
        return GetClassNameW(bar, name, 32) && !lstrcmpiW(name, TRACKBAR_CLASSW) &&
            SetWindowSubclass(bar, BarInput, 1, 0);
    }

    static void PaintSlider(const NMCUSTOMDRAW& draw, bool centered) {
        HWND bar = draw.hdr.hwndFrom;
        auto brush = (HBRUSH) GetStockObject(DC_BRUSH);
        RECT client {};
        GetClientRect(bar, &client);
        FillPanel(bar, draw.hdc, client, Theme::Current().background);
        RECT channel = Channel(bar);
        SetDCBrushColor(draw.hdc, Theme::Current().border);
        FrameRect(draw.hdc, &channel, brush);
        InflateRect(&channel, -1, -1);
        const int minimum = int(SendMessageW(bar, TBM_GETRANGEMIN, 0, 0));
        const int value = int(SendMessageW(bar, TBM_GETPOS, 0, 0)) - minimum;
        const int range = int(SendMessageW(bar, TBM_GETRANGEMAX, 0, 0)) - minimum;
        const bool vertical = Vertical(bar);
        const int length = vertical ? channel.bottom - channel.top : channel.right - channel.left;

        if (length <= 0 || range <= 0 || IsRectEmpty(&channel)) {
            return;
        }

        const int offset = MulDiv(length - 1, value, range);
        const int marker = (vertical ? channel.top : channel.left) + offset;
        RECT fill = channel;

        if (centered && vertical) {
            const int middle = channel.top + (length - 1) / 2;
            fill.top = std::min(middle, marker);
            fill.bottom = std::max(middle, marker) + 1;
        }
        else if (vertical) {
            fill.top = channel.top + MulDiv(length, value, range);
        }
        else {
            fill.right = channel.left + MulDiv(length, value, range);
        }

        SetDCBrushColor(draw.hdc, Theme::Current().accent);
        FillRect(draw.hdc, &fill, brush);

        const int dpi = GetDpiForWindow(bar);
        const int thumbSize = std::min(length, MulDiv(9, dpi, USER_DEFAULT_SCREEN_DPI));
        const int outset = MulDiv(2, dpi, USER_DEFAULT_SCREEN_DPI);
        const int start = vertical ? channel.top : channel.left;
        const int leading = std::clamp(marker - thumbSize / 2, start, start + length - thumbSize);
        RECT thumb = vertical ? RECT { channel.left - outset, leading, channel.right + outset, leading + thumbSize }
                              : RECT { leading, channel.top - outset, leading + thumbSize, channel.bottom + outset };
        SetDCBrushColor(draw.hdc, Theme::Current().surface);
        FillRect(draw.hdc, &thumb, brush);
        SetDCBrushColor(draw.hdc, Theme::Current().border);
        FrameRect(draw.hdc, &thumb, brush);

        if (GetFocus() == bar && !(SendMessageW(bar, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
            DrawFocusRect(draw.hdc, &client);
        }
    }

    LRESULT Slider::Draw(const NMCUSTOMDRAW& draw, bool centered) {
        if (draw.dwDrawStage != CDDS_PREPAINT) {
            return CDRF_DODEFAULT;
        }

        RECT client {};
        GetClientRect(draw.hdr.hwndFrom, &client);
        int width = client.right - client.left, height = client.bottom - client.top;

        if (width <= 0 || height <= 0) {
            return CDRF_SKIPDEFAULT;
        }

        PaintPanel(draw.hdr.hwndFrom, draw.hdc, client, [&](HDC dc) {
            auto buffered = draw;
            buffered.hdc = dc;
            PaintSlider(buffered, centered);
        });

        return CDRF_SKIPDEFAULT;
    }
}
