#include "icon-button.h"
#include "drawing/panel.h"
#include "theme/theme.h"
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>

namespace wtl {
    namespace {
        LRESULT CALLBACK IconButtonInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
            if (message == WM_ERASEBKGND) {
                return 1;
            }

            if (message == WM_PAINT || message == WM_PRINTCLIENT) {
                PAINTSTRUCT paint {};
                const HDC dc = message == WM_PAINT ? ::BeginPaint(hwnd, &paint) : reinterpret_cast<HDC>(w);
                RECT bounds {};
                ::GetClientRect(hwnd, &bounds);
                UINT state = (::SendMessageW(hwnd, BM_GETSTATE, 0, 0) & BST_PUSHED) ? ODS_SELECTED : 0;

                if (::GetFocus() == hwnd) {
                    state |= ODS_FOCUS;
                }

                if (::SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) {
                    state |= ODS_NOFOCUSRECT;
                }

                // Let the owner supply toggle state and icon size for both screen and preview.
                const auto id = static_cast<UINT>(GetDlgCtrlID(hwnd));
                DRAWITEMSTRUCT item { ODT_BUTTON, id, 0, ODA_DRAWENTIRE, state, hwnd, dc, bounds, 0 };
                SendMessageW(GetParent(hwnd), WM_DRAWITEM, id, reinterpret_cast<LPARAM>(&item));

                if (message == WM_PAINT) {
                    ::EndPaint(hwnd, &paint);
                }

                return 0;
            }

            if (message == WM_MOUSEMOVE) {
                TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tracking);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            else if (message == WM_MOUSELEAVE || message == WM_ENABLE || message == WM_SETFOCUS ||
                message == WM_KILLFOCUS)
            {
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }

            return DefSubclassProc(hwnd, message, w, l);
        }

    }

    bool IconButton::Attach(HWND button) {
        wchar_t name[32] {};
        return GetClassNameW(button, name, 32) && !lstrcmpiW(name, WC_BUTTONW) &&
            SetWindowSubclass(button, IconButtonInput, 1, 0);
    }

    static void PaintIconButton(HWND button, HDC dc, const RECT& bounds, UINT state, int size, bool toggled) {
        POINT cursor {};
        GetCursorPos(&cursor);
        ::ScreenToClient(button, &cursor);
        const bool enabled = IsWindowEnabled(button) != FALSE;
        bool hover = enabled && PtInRect(&bounds, cursor);
        bool pressed = (state & ODS_SELECTED) || toggled;
        const auto& palette = Theme::Current();
        COLORREF fill = pressed ? palette.controlPressed : hover ? palette.controlHover : palette.control;
        SetDCBrushColor(dc, fill);
        FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, palette.border);
        FrameRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));

        if (pressed) {
            RECT inner = bounds;
            InflateRect(&inner, -1, -1);
            SetDCBrushColor(dc, palette.controlHover);
            FrameRect(dc, &inner, (HBRUSH) GetStockObject(DC_BRUSH));
        }

        HICON icon = (HICON) SendMessageW(button, BM_GETIMAGE, IMAGE_ICON, 0);
        const int x = (bounds.left + bounds.right - size) / 2 + (pressed ? 1 : 0);
        const int y = (bounds.top + bounds.bottom - size) / 2 + (pressed ? 1 : 0);
        DrawIconEx(dc, x, y, icon, size, size, 0, nullptr, DI_NORMAL);
        if (!enabled) {
            // The native disabled effect loses the alpha channel on themed icons.
            constexpr BYTE disabledOverlayAlpha = 155;
            Gdiplus::Graphics graphics(dc);
            Gdiplus::SolidBrush shade(
                Gdiplus::Color(disabledOverlayAlpha, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            graphics.FillRectangle(&shade, x, y, size, size);
        }

        if ((state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT)) {
            SetDCBrushColor(dc, palette.accent);
            FrameRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }

    void IconButton::Draw(const DRAWITEMSTRUCT& item, int iconSize, bool toggled) {
        PaintOpaque(item.hwndItem, item.hDC, item.rcItem, [&](HDC dc) {
            PaintIconButton(item.hwndItem, dc, item.rcItem, item.itemState, iconSize, toggled);
        });
    }
}
