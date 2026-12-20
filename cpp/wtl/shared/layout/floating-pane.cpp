#include "floating-pane.h"
#include "window-placement.h"
#include "drawing/buffered-paint.h"
#include "theme/theme.h"
#include <commctrl.h>
#include <algorithm>

namespace wtl {
    void FloatingPane::RefreshLayout() {
        RECT bounds {};
        GetClientRect(window, &bounds);
        if (clientHeight && bounds.bottom != clientHeight(bounds.right)) {
            // Reapply the height constraint when zoom changes without a resize.
            RECT outer {};
            GetWindowRect(window, &outer);
            SetWindowPos(window, nullptr, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
                SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
            GetClientRect(window, &bounds);
        }

        Arrange(bounds.right, bounds.bottom);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void FloatingPane::Arrange(int width, int height) {
        ChildLayout layout(window);
        const int headerHeight = scale(HeaderHeight);

        if (heading) {
            layout.Place(heading, 0, 0, width, headerHeight);
        }

        if (arrangeContent && !children.empty()) {
            arrangeContent(layout, headerHeight);
        }
        else if (heading && children.size() == 1) {
            layout.Place(children.front().first, 0, headerHeight, width, std::max(0, height - headerHeight));
        }
        else if (fixedHeading && children.size() == 2) {
            const int top = std::min(height, scale(17));
            layout.Place(children[0].first, 0, 0, width, top);
            layout.Place(children[1].first, 0, top, width, height - top);
        }
        else {
            // Scale edges from the original bounds. Repeated scaling from the
            // previous frame would accumulate rounding errors as the user drags.
            for (const auto& [child, rect] : children) {
                int left = MulDiv(rect.left, width, initial.cx);
                int top = MulDiv(rect.top, height, initial.cy);
                int right = MulDiv(rect.right, width, initial.cx);
                int bottom = MulDiv(rect.bottom, height, initial.cy);

                layout.Place(child, left, top, right - left, bottom - top);
            }
        }

        layout.Apply(resizing ? &previewBounds : nullptr);
    }

    LRESULT CALLBACK FloatingPane::WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
        auto* pane = reinterpret_cast<FloatingPane*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));

        if (message == WM_NCCREATE) {
            pane = static_cast<FloatingPane*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            pane->window = hwnd;
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pane));
        }

        if (!pane) {
            return ::DefWindowProcW(hwnd, message, w, l);
        }

        if (message == WM_ERASEBKGND || message == WM_PRINTCLIENT) {
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            SetDCBrushColor((HDC) w, Theme::Current().background);
            FillRect((HDC) w, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));

            return TRUE;
        }

        if (message == WM_NCHITTEST && pane->clientHeight) {
            const auto hit = DefWindowProcW(hwnd, message, w, l);
            switch (hit) {
                case HTTOP:
                case HTBOTTOM:
                    return HTBORDER;
                case HTTOPLEFT:
                case HTBOTTOMLEFT:
                    return HTLEFT;
                case HTTOPRIGHT:
                case HTBOTTOMRIGHT:
                    return HTRIGHT;
                default:
                    return hit;
            }
        }

        if (message == WM_WINDOWPOSCHANGING && pane->clientHeight) {
            auto& position = *reinterpret_cast<WINDOWPOS*>(l);
            if (!(position.flags & SWP_NOSIZE)) {
                RECT border {};
                AdjustWindowRectExForDpi(&border, GetWindowLongW(hwnd, GWL_STYLE), FALSE,
                    GetWindowLongW(hwnd, GWL_EXSTYLE), GetDpiForWindow(hwnd));
                const int width = std::max(0L, position.cx - (border.right - border.left));
                position.cy = pane->clientHeight(width) + border.bottom - border.top;
            }
        }

        if (message == WM_DPICHANGED) {
            if (pane->dpiChanged) {
                pane->dpiChanged();
            }
            ApplyDpiBounds(hwnd, l);
            pane->RefreshLayout();
            return 0;
        }

        if (message == WM_ENTERSIZEMOVE) {
            pane->resizing = true;
        }

        if (message == WM_EXITSIZEMOVE) {
            pane->resizing = false;
            ChildLayout::FinishPreview(hwnd, pane->previewBounds);
        }

        if (message == WM_SIZE && pane->initial.cx && pane->initial.cy) {
            pane->Arrange(LOWORD(l), HIWORD(l));
            return 0;
        }

        if (message == WM_MOVING) {
            pane->moving = true;
            POINT point {};
            GetCursorPos(&point);
            ::ScreenToClient(pane->owner, &point);
            SendMessageW(pane->owner, pane->movingMessage, pane->index, MAKELPARAM(point.x, point.y));
        }

        if (message == WM_EXITSIZEMOVE && pane->moving) {
            pane->moving = false;
            ::PostMessageW(pane->owner, pane->movedMessage, pane->index, 0);
        }

        if (message == WM_CLOSE) {
            // Closing may immediately destroy both the window and its pane state.
            return SendMessageW(pane->owner, pane->closeMessage, pane->index, 0);
        }

        switch (message) {
            case WM_COMMAND:
            case WM_NOTIFY:
            case WM_DRAWITEM:
            case WM_MEASUREITEM:
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORLISTBOX:
            case WM_CTLCOLOREDIT:
            case WM_HSCROLL:
            case WM_VSCROLL:
            case WM_CONTEXTMENU:
                return SendMessageW(pane->owner, message, w, l);
        }

        return ::DefWindowProcW(hwnd, message, w, l);
    }

    LRESULT CALLBACK FloatingPane::HeadingInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto* pane = reinterpret_cast<FloatingPane*>(data);

        if (message == WM_ERASEBKGND) {
            return 1;
        }

        if (message == WM_SIZE) {
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            ::InvalidateRect(hwnd, nullptr, FALSE);

            return result;
        }

        if (message == WM_PAINT || message == WM_PRINTCLIENT) {
            PAINTSTRUCT paint {};
            HDC output = message == WM_PAINT ? ::BeginPaint(hwnd, &paint) : reinterpret_cast<HDC>(w);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                SetDCBrushColor(dc, Theme::Current().heading);
                FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, Theme::Current().headingText);
                SelectObject(dc, pane->font());
                wchar_t title[80] {};
                ::GetWindowTextW(hwnd, title, 80);
                RECT text = bounds;
                text.left += pane->scale(6);
                DrawTextW(dc, title, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            });

            if (message == WM_PAINT) {
                ::EndPaint(hwnd, &paint);
            }

            return 0;
        }

        if (message == WM_LBUTTONDOWN) {
            ReleaseCapture();
            POINT point {};
            GetCursorPos(&point);
            ::SendMessageW(pane->window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(point.x, point.y));
            return 0;
        }

        return DefSubclassProc(hwnd, message, w, l);
    }
}
