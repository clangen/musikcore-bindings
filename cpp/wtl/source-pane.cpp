#include "source-pane.h"
#include "theme.h"
#include <algorithm>

HWND SourcePane::Create(HWND ownerWindow) {
    owner = ownerWindow;
    WNDCLASSW wc {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MusikcubeSourcePane";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    return CreateWindowExW(0, wc.lpszClassName, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
        0, 0, 0, owner, nullptr, wc.hInstance, this);
}

void SourcePane::SetControls(HWND sidebarWindow) {
    sidebar = sidebarWindow;
    Layout();
}

void SourcePane::SetZoom(int percent) {
    if (zoom != percent) {
        zoom = percent;
        Layout();
    }
}

void SourcePane::Layout() {
    if (!window || !sidebar) {
        return;
    }
    RECT bounds {};
    GetClientRect(window, &bounds);
    int width = std::max(0L, bounds.right);
    int height = std::max(0L, bounds.bottom);
    RECT current {};
    GetWindowRect(sidebar, &current);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&current), 2);
    if (!EqualRect(&current, &bounds)) {
        SetWindowPos(sidebar, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

LRESULT CALLBACK SourcePane::WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<SourcePane*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<SourcePane*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->window = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) {
        return DefWindowProcW(hwnd, message, w, l);
    }
    if (message == WM_SIZE) {
        self->Layout();
        return 0;
    }
    if (message == WM_DPICHANGED_AFTERPARENT) {
        self->Layout();
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    if (message == WM_ERASEBKGND || message == WM_PRINTCLIENT) {
        RECT bounds {};
        GetClientRect(hwnd, &bounds);
        SetDCBrushColor(reinterpret_cast<HDC>(w), Theme::Current().background);
        FillRect(reinterpret_cast<HDC>(w), &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return TRUE;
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
            return SendMessageW(self->owner, message, w, l);
    }
    if (message == WM_NCDESTROY) {
        self->window = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    }
    return DefWindowProcW(hwnd, message, w, l);
}
