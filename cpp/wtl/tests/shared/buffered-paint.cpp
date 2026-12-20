#include "drawing/buffered-paint.h"
#include "layout/child-layout.h"
#undef NDEBUG
#include <cassert>

namespace {
    int previews = 0;
    bool paused = false;

    LRESULT CALLBACK ChildProc(HWND window, UINT message, WPARAM w, LPARAM l) {
        if (message == WM_SETREDRAW) {
            paused = !w;
        }

        if (message == WM_SIZE && LOWORD(l) == 40) {
            // A native control can draw here even when positioned with SWP_NOREDRAW.
            assert(paused);
        }

        if (message == WM_PRINT) {
            assert(!paused);
            assert(GetObjectType(reinterpret_cast<HDC>(w)) == OBJ_MEMDC);
            assert(l & PRF_CHILDREN);
            ++previews;
        }

        return DefWindowProcW(window, message, w, l);
    }

    void CheckResizePreview() {
        WNDCLASSW childClass {};
        childClass.lpfnWndProc = ChildProc;
        childClass.hInstance = GetModuleHandleW(nullptr);
        childClass.lpszClassName = L"ResizeTestChild";
        assert(RegisterClassW(&childClass));
        HWND host = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | WS_CLIPCHILDREN,
            -32000, -32000, 160, 80, nullptr, nullptr, childClass.hInstance, nullptr);
        assert(host);
        auto child = [&](int left) {
            return CreateWindowW(childClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE, left, 0, 20, 20, host, nullptr,
                childClass.hInstance, nullptr);
        };

        HWND moving = child(0), hiding = child(50), stationary = child(100);
        assert(moving && hiding && stationary);
        ShowWindow(host, SW_SHOWNOACTIVATE);

        wtl::ChildLayout layout(host);
        layout.Place(moving, 10, 0, 40, 20);
        layout.Place(hiding, 50, 0, 20, 20, false);
        layout.Place(stationary, 100, 0, 20, 20);
        RECT preview {};
        layout.Apply(&preview);

        // The old and new bounds need one copy. Unmoved siblings outside
        // the region must not be repainted or hidden controls re-enabled.
        RECT expected { 0, 0, 70, 20 };
        assert(EqualRect(&preview, &expected));
        assert(previews == 1);
        assert(!paused && IsWindowVisible(moving) && !IsWindowVisible(hiding));
        wtl::ChildLayout::FinishPreview(host, preview);
        assert(IsRectEmpty(&preview));
        DestroyWindow(host);
        UnregisterClassW(childClass.lpszClassName, childClass.hInstance);
    }
}

int main() {
    CheckResizePreview();
    HDC screen = GetDC(nullptr);
    assert(screen);
    HDC target = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 32, 24);
    assert(target && bitmap);
    HGDIOBJ previous = SelectObject(target, bitmap);
    RECT whole { 0, 0, 32, 24 };
    SetDCBrushColor(target, RGB(10, 20, 30));
    FillRect(target, &whole, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    // The painter uses owner-draw coordinates and must respect the caller's clip.
    int saved = SaveDC(target);
    IntersectClipRect(target, 8, 8, 16, 14);
    RECT item { 4, 5, 20, 18 };
    wtl::PaintBuffered(target, item, [&](HDC dc) {
        SetDCBrushColor(dc, RGB(100, 110, 120));
        FillRect(dc, &item, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

        // Advancing to a second line must not shift the final buffer copy.
        item.top = 11;
        SetDCBrushColor(dc, RGB(140, 150, 160));
        FillRect(dc, &item, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    });
    RestoreDC(target, saved);
    assert(GetPixel(target, 9, 9) == RGB(100, 110, 120));
    assert(GetPixel(target, 9, 12) == RGB(140, 150, 160));
    assert(GetPixel(target, 5, 6) == RGB(10, 20, 30));
    assert(GetPixel(target, 21, 19) == RGB(10, 20, 30));

    SelectObject(target, previous);
    DeleteObject(bitmap);
    DeleteDC(target);
    ReleaseDC(nullptr, screen);
}
