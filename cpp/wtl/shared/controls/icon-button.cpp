#include "icon-button.h"
#include "theme/theme.h"
#include <commctrl.h>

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

    void ConfigureIconButton(HWND button) {
        SetWindowSubclass(button, IconButtonInput, 1, 0);
    }

    void DrawIconButton(HWND button, HDC dc, const RECT& bounds, UINT state, int size, bool toggled) {
        POINT cursor {};
        GetCursorPos(&cursor);
        ::ScreenToClient(button, &cursor);
        bool hover = PtInRect(&bounds, cursor);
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
        DrawIconEx(dc, (bounds.left + bounds.right - size) / 2 + (pressed ? 1 : 0),
            (bounds.top + bounds.bottom - size) / 2 + (pressed ? 1 : 0), icon, size, size, 0, nullptr, DI_NORMAL);
        if ((state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT)) {
            SetDCBrushColor(dc, palette.accent);
            FrameRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }
}
