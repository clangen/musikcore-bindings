#include "tab-strip.h"
#include "drawing/buffered-paint.h"
#include "drawing/icon-cache.h"
#include "theme/theme.h"
#include <commctrl.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>

namespace wtl {
    void TabStrip::Attach(HWND tabs, std::vector<std::wstring> names) {
        icons = std::move(names);
        SetWindowSubclass(tabs, Input, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    void TabStrip::SetMetrics(int zoom, int edge) {
        zoomPercent = zoom;
        paneEdge = edge;
    }

    LRESULT CALLBACK TabStrip::Input(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<TabStrip*>(data);
        auto scale = [&](int logical) {
            return MulDiv(logical, GetDpiForWindow(hwnd) * self.zoomPercent, USER_DEFAULT_SCREEN_DPI * 100);
        };

        if (message == TCM_GETITEMRECT) {
            return DefSubclassProc(hwnd, message, w, l);
        }

        RECT firstTab {};
        int offset = TabCtrl_GetItemRect(hwnd, 0, &firstTab) ? self.paneEdge + 1 - firstTab.bottom : 0;

        if (message == WM_ERASEBKGND) {
            return 1;
        }

        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK ||
            message == WM_MOUSEMOVE)
        {
            l = MAKELPARAM(GET_X_LPARAM(l), GET_Y_LPARAM(l) - offset);
        }

        if (message == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }

        if (message == WM_MOUSELEAVE || message == WM_SIZE || message == WM_THEMECHANGED || message == WM_SETFONT ||
            message == WM_ENABLE || message == WM_SETFOCUS || message == WM_KILLFOCUS || message == TCM_SETCURSEL)
        {
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            ::InvalidateRect(hwnd, nullptr, FALSE);

            return result;
        }

        if (message == WM_PAINT || message == WM_PRINTCLIENT) {
            PAINTSTRUCT ps {};
            HDC output = message == WM_PAINT ? ::BeginPaint(hwnd, &ps) : reinterpret_cast<HDC>(w);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                const auto& palette = Theme::Current();
                const COLORREF strip = palette.tabStrip;
                const COLORREF page = palette.tabSurface;
                const COLORREF edge = palette.tabEdge;
                const COLORREF hover = palette.tabHover;
                HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                SelectObject(dc, brush);
                SetDCBrushColor(dc, strip);
                FillRect(dc, &bounds, brush);
                RECT surface = bounds;
                surface.top = self.paneEdge;
                RECT seam = surface;
                seam.top--;
                seam.bottom = surface.top;
                SetDCBrushColor(dc, edge);
                FillRect(dc, &seam, brush);
                SetDCBrushColor(dc, page);
                FillRect(dc, &surface, brush);
                SelectObject(dc, GetStockObject(DC_PEN));
                SetDCPenColor(dc, palette.tabOutline);
                POINT cursor {};
                GetCursorPos(&cursor);
                ::ScreenToClient(hwnd, &cursor);
                SetBkMode(dc, TRANSPARENT);
                SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0)));
                int selected = TabCtrl_GetCurSel(hwnd);
                int count = TabCtrl_GetItemCount(hwnd);

                for (int order = 0; order < count; ++order) {
                    int i = selected >= 0 && order >= selected ? (order == count - 1 ? selected : order + 1) : order;
                    RECT rect {};

                    if (!TabCtrl_GetItemRect(hwnd, i, &rect)) {
                        continue;
                    }

                    OffsetRect(&rect, 0, offset);
                    const bool active = i == selected;
                    const bool hot = cursor.y < seam.top && PtInRect(&rect, cursor) != FALSE;

                    if (active || hot) {
                        SetDCBrushColor(dc, active ? page : hover);
                        RECT body = rect;
                        InflateRect(&body, -scale(1), 0);
                        const int radius = scale(10);
                        const int foot = scale(4);
                        const int base = active ? surface.top : seam.top;

                        // Draw the filled outline with antialiasing, including the outward lower corners.
                        {
                            Gdiplus::Graphics graphics(dc);
                            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                            if (!active) {
                                // Keep the antialiased hover edge above the track.
                                graphics.SetClip(Gdiplus::Rect(
                                    bounds.left, bounds.top, bounds.right - bounds.left, seam.top - bounds.top));
                            }

                            Gdiplus::GraphicsPath path;
                            path.StartFigure();
                            path.AddBezier(body.left - foot, base, body.left, base, body.left, base - foot, body.left,
                                base - foot);
                            path.AddLine(body.left, base - foot, body.left, body.top + radius);
                            path.AddBezier(body.left, body.top + radius, body.left, body.top + radius / 2,
                                body.left + radius / 2, body.top, body.left + radius, body.top);
                            path.AddLine(body.left + radius, body.top, body.right - radius, body.top);
                            path.AddBezier(body.right - radius, body.top, body.right - radius / 2, body.top, body.right,
                                body.top + radius / 2, body.right, body.top + radius);
                            path.AddLine(body.right, body.top + radius, body.right, base - foot);
                            path.AddBezier(body.right, base - foot, body.right, base - foot, body.right, base,
                                body.right + foot, base);
                            path.CloseFigure();
                            auto color = [](COLORREF value) {
                                return Gdiplus::Color(255, GetRValue(value), GetGValue(value), GetBValue(value));
                            };

                            Gdiplus::SolidBrush fill(color(active ? page : hover));
                            graphics.FillPath(&fill, &path);

                            if (active) {
                                Gdiplus::Pen outline(color(palette.tabOutline), 1.0f);
                                graphics.DrawPath(&outline, &path);
                            }
                        }

                        if (active) {
                            // Open the bottom border into the identically colored content strip.
                            RECT join { body.left - foot, base, body.right + foot + 1, base + 1 };
                            SetDCBrushColor(dc, page);
                            FillRect(dc, &join, brush);
                            RECT highlight { body.left + radius, body.top, body.right - radius, body.top + 1 };
                            SetDCBrushColor(dc, palette.tabHighlight);
                            FillRect(dc, &highlight, brush);
                        }
                        else {
                            SetDCBrushColor(dc, edge);
                            FillRect(dc, &seam, brush);
                        }
                    }

                    SetTextColor(dc, ::IsWindowEnabled(hwnd) ? palette.foreground : GetSysColor(COLOR_GRAYTEXT));
                    wchar_t label[80] {};
                    TCITEMW item {};
                    item.mask = TCIF_TEXT;
                    item.pszText = label;
                    item.cchTextMax = _countof(label);
                    TabCtrl_GetItem(hwnd, i, &item);
                    UINT textFlags = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
                    RECT textRect = rect;
                    const int size = scale(16);
                    HICON icon = static_cast<size_t>(i) < self.icons.size()
                        ? LoadThemedIcon(self.icons[i].c_str(), size, active)
                        : nullptr;
                    if (icon) {
                        SIZE textSize {};
                        GetTextExtentPoint32W(dc, label, lstrlenW(label), &textSize);
                        const int gap = scale(4);
                        const int x = (rect.left + rect.right - size - gap - textSize.cx) / 2;
                        DrawIconEx(dc, x, (rect.top + rect.bottom - size) / 2, icon, size, size, 0, nullptr, DI_NORMAL);
                        textRect.left = x + size + gap;
                        textFlags = (textFlags & ~DT_CENTER) | DT_LEFT;
                    }

                    DrawTextW(dc, label, -1, &textRect, textFlags);

                    if (i == selected && GetFocus() == hwnd &&
                        !(SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
                    {
                        RECT focus = rect;
                        InflateRect(&focus, -3, -3);
                        DrawFocusRect(dc, &focus);
                    }
                }
            });

            if (message == WM_PAINT) {
                ::EndPaint(hwnd, &ps);
            }

            return 0;
        }

        return DefSubclassProc(hwnd, message, w, l);
    }
}
