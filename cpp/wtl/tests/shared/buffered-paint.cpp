#include "drawing/panel.h"
#include "animation/bitmap-slide.h"
#include "animation/animation.h"
#include "drawing/frame.h"
#include "layout/child-layout.h"
#include "controls/sidebar.h"
#include "theme/theme.h"
#include <objidl.h>
#include <gdiplus.h>
#undef NDEBUG
#include <cassert>

namespace {
    int previews = 0;
    bool paused = false;

    void CheckBitmapSlide(HDC target) {
        // Use a nonzero origin and a different color for every source column.
        // A slide to the left must capture negative coordinates as well.
        const RECT view { 4, 5, 20, 18 };
        const auto color = [](int x) {
            return RGB(x + 32, 80, 120);
        };
        wtl::BitmapSlide slide;
        int captures = 0;
        RECT captured {};
        auto paint = [&](HDC dc, const RECT& canvas) {
            ++captures;
            captured = canvas;
            for (int x = canvas.left; x < canvas.right; ++x) {
                RECT column { x, canvas.top, x + 1, canvas.bottom };
                SetDCBrushColor(dc, color(x));
                FillRect(dc, &column, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
        };

        const auto frame = [&](int offset) {
            assert(slide.Offset() == offset);
            assert(slide.Paint(target, view, paint));
            for (int x = view.left; x < view.right; ++x) {
                assert(GetPixel(target, x, view.top) == color(x - offset));
                assert(GetPixel(target, x, view.bottom - 1) == color(x - offset));
            }
        };

        assert(slide.Start(8));
        frame(8);
        assert(captured.left == -4 && captured.right == view.right);

        // Travel less in the first quarter than in the second, then
        // decelerate symmetrically on the way back.
        assert(slide.Advance(wtl::Animation::Progress(25, 100, wtl::Easing::Smooth)));
        frame(7);
        assert(slide.Advance(wtl::Animation::Progress(50, 100, wtl::Easing::Smooth)));
        frame(4);
        assert(captures == 1);

        // Reverse at the midpoint, starting from the four-pixel offset.
        assert(slide.Start(-8));
        frame(-4);
        assert(captured.left == view.left && captured.right == 24);
        assert(captures == 2);
        slide.Invalidate();
        frame(-4);
        assert(slide.Advance(wtl::Animation::Progress(75, 100, wtl::Easing::Smooth)));
        frame(-1);
        assert(captures == 3);
        assert(!slide.Advance(wtl::Animation::Progress(100, 100, wtl::Easing::Smooth)));
        assert(slide.Offset() == 0);
        assert(!slide.Paint(target, view, paint));

        // A subsequent gesture must not reuse the previous slide's pixels.
        assert(slide.Start(-4));
        frame(-4);
        assert(captures == 4);
        assert(!slide.Start(4));
        assert(slide.Offset() == 0);
        assert(GetPixel(target, view.right, view.top) == RGB(10, 20, 30));
    }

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
        wtl::Frame frame;
        assert(frame.Attach(host));
        ShowWindow(host, SW_SHOWNOACTIVATE);
        wtl::Frame::BeginResize(host);

        wtl::ChildLayout layout(host);
        layout.Place(moving, 10, 0, 40, 20);
        layout.Place(hiding, 50, 0, 20, 20, false);
        layout.Place(stationary, 100, 0, 20, 20);
        assert(layout.Resizing());
        layout.Apply();

        // The old and new bounds need one copy. Unmoved siblings outside
        // the region must not be repainted or hidden controls re-enabled.
        RECT expected { 0, 0, 70, 20 };
        ValidateRect(host, nullptr);
        assert(previews == 1);
        assert(!paused && IsWindowVisible(moving) && !IsWindowVisible(hiding));
        wtl::Frame::EndResize(host);
        assert(!layout.Resizing());
        RECT dirty {};
        assert(GetUpdateRect(host, &dirty, FALSE) && EqualRect(&dirty, &expected));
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

    CheckBitmapSlide(target);

    // A drag target has a solid themed border even when the row has keyboard focus.
    DRAWITEMSTRUCT row {};
    row.hwndItem =
        CreateWindowW(L"LISTBOX", L"", WS_POPUP, 0, 0, 32, 24, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(row.hwndItem);
    row.hDC = target;
    row.rcItem = whole;
    row.itemState = ODS_FOCUS;
    assert(wtl::DrawSidebarItem(row, false, nullptr, nullptr, 16, true, true, false, 0, false, false));
    for (int x = whole.left; x < whole.right; ++x) {
        assert(GetPixel(target, x, whole.top) == wtl::Theme::Current().dropBorder);
    }

    // An offset heading has a centered 10px plus and a round hover target.
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token {};
    assert(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    wtl::Theme::Initialize(wtl::Theme::Mode::Dark);
    row.itemState = 0;
    row.rcItem = { 0, 2, 32, 24 };
    const auto& palette = wtl::Theme::Current();
    for (int state : { 0, 1, 2 }) {
        assert(wtl::DrawSidebarItem(row, true, nullptr, nullptr, 16, false, false, true, state, false, false));
        assert(GetPixel(target, 7, 4) == palette.panel);
        assert(GetPixel(target, 11, 12) == palette.foreground);
        const auto fill = state == 2 ? palette.sidebarAddPressed : state ? palette.sidebarAddHover : palette.panel;
        assert(GetPixel(target, 10, 12) == fill);
        assert(GetPixel(target, 16, 7) == fill);
    }

    // The acrylic heading stays translucent around the opaque add button.
    // Its antialiased rim should blend smoothly into the panel.
    assert(SUCCEEDED(BufferedPaintInit()));
    assert(SetPropW(row.hwndItem, wtl::BackdropProperty, row.hwndItem));
    BP_PAINTPARAMS params { sizeof(params), BPPF_NOCLIP | BPPF_ERASE };
    auto buffer = BeginBufferedPaint(target, &whole, BPBF_TOPDOWNDIB, &params, &row.hDC);
    assert(buffer && row.hDC);
    assert(wtl::DrawSidebarItem(row, true, nullptr, nullptr, 16, false, false, true, 1, false, false));
    wtl::FinishPanel(buffer, whole);
    RGBQUAD* pixels = nullptr;
    int stride = 0;
    assert(SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride)));
    const auto background = pixels[row.rcItem.top * stride].rgbReserved;
    assert(background > 0 && background < 255);
    assert(pixels[12 * stride + 11].rgbReserved == 255);
    assert(GetPixel(row.hDC, 11, 12) == palette.foreground);
    assert(GetPixel(row.hDC, 11, 7) == palette.sidebarAddHover);
    bool blendedEdge = false;
    for (int y = row.rcItem.top; y < row.rcItem.bottom; ++y) {
        for (int x = 0; x < row.rcItem.right; ++x) {
            const auto& pixel = pixels[y * stride + x];
            assert(pixel.rgbReserved >= background);
            if (pixel.rgbReserved > background && pixel.rgbReserved < 255) {
                blendedEdge = true;
            }
        }
    }
    assert(blendedEdge);
    EndBufferedPaint(buffer, FALSE);

    // The edit control paints only the text area. The icon gutter and right
    // margin must match it even when the mouse hovers over the acrylic row.
    for (bool hovered : { false, true }) {
        buffer = BeginBufferedPaint(target, &whole, BPBF_TOPDOWNDIB, &params, &row.hDC);
        assert(buffer && row.hDC);
        assert(wtl::DrawSidebarItem(row, false, nullptr, nullptr, 16, false, hovered, false, 0, false, true));
        wtl::FinishPanel(buffer, whole);
        assert(SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride)));
        for (int x : { 2, 29 }) {
            const auto& pixel = pixels[12 * stride + x];
            assert(pixel.rgbReserved == 255);
            assert(RGB(pixel.rgbRed, pixel.rgbGreen, pixel.rgbBlue) == palette.background);
        }
        assert(GetPixel(row.hDC, 4, row.rcItem.top) == wtl::Theme::SearchHighlight());
        EndBufferedPaint(buffer, FALSE);
    }
    BufferedPaintUnInit();
    Gdiplus::GdiplusShutdown(token);
    DestroyWindow(row.hwndItem);

    SelectObject(target, previous);
    DeleteObject(bitmap);
    DeleteDC(target);
    ReleaseDC(nullptr, screen);
}
