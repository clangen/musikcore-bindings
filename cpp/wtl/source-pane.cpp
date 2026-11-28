#include "source-pane.h"
#include <algorithm>
#include <array>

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

void SourcePane::SetControls(
    HWND libraryWindow, HWND sidebarWindow, HWND settingsWindow, HWND equalizerWindow, HWND visualizersWindow) {
    library = libraryWindow;
    sidebar = sidebarWindow;
    settings = settingsWindow;
    equalizer = equalizerWindow;
    visualizers = visualizersWindow;
    Layout();
}

void SourcePane::SetZoom(int percent) {
    if (zoom != percent) {
        zoom = percent;
        Layout();
    }
}

void SourcePane::Layout() {
    if (!window || !library || !sidebar || !settings || !equalizer || !visualizers) {
        return;
    }
    RECT bounds {};
    GetClientRect(window, &bounds);
    auto scale = [&](int value) {
        return MulDiv(value, GetDpiForWindow(window) * zoom, 9600);
    };
    int width = std::max(0L, bounds.right);
    int height = std::max(0L, bounds.bottom);
    int top = scale(27), buttonTop = std::max(0, height - scale(25));
    struct Placement {
        HWND child;
        int x, y, width, height;
    };
    std::array<Placement, 5> placements {};
    size_t count = 0;
    auto add = [&](HWND child, int x, int y, int w, int h) {
        RECT current {};
        GetWindowRect(child, &current);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&current), 2);
        w = std::max(0, w);
        h = std::max(0, h);
        if (current.left != x || current.top != y || current.right - current.left != w ||
            current.bottom - current.top != h)
        {
            placements[count++] = { child, x, y, w, h };
        }
    };
    add(library, 0, 0, width, scale(22));
    add(sidebar, 0, top, width, std::max(0, buttonTop - top - scale(4)));
    HWND buttons[] { settings, equalizer, visualizers };
    for (int i = 0; i < 3; ++i) {
        int left = width * i / 3, right = width * (i + 1) / 3;
        add(buttons[i], left, buttonTop, right - left - scale(2), scale(23));
    }
    HDWP batch = BeginDeferWindowPos(static_cast<int>(count));
    for (size_t i = 0; i < count && batch; ++i) {
        const auto& p = placements[i];
        batch = DeferWindowPos(batch, p.child, nullptr, p.x, p.y, p.width, p.height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!batch || !EndDeferWindowPos(batch)) {
        for (size_t i = 0; i < count; ++i) {
            const auto& p = placements[i];
            SetWindowPos(p.child, nullptr, p.x, p.y, p.width, p.height, SWP_NOZORDER | SWP_NOACTIVATE);
        }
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
        SetDCBrushColor(reinterpret_cast<HDC>(w), RGB(214, 211, 203));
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
