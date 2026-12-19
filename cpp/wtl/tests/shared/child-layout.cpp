#include "layout/child-layout.h"
#undef NDEBUG
#include <cassert>

namespace {
    RECT ChildBounds(HWND parent, HWND child) {
        RECT bounds {};
        GetWindowRect(child, &bounds);
        MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&bounds), 2);
        return bounds;
    }

    bool HasVisibleStyle(HWND child) {
        return (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
    }
}

int main() {
    // Keep the host hidden so the test can run without a visible desktop.
    // WM_SETREDRAW can independently change the children's WS_VISIBLE bits.
    HWND host = CreateWindowW(L"STATIC", nullptr, WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, nullptr, nullptr);
    assert(host);

    HWND first =
        CreateWindowW(L"STATIC", nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, host, nullptr, nullptr, nullptr);
    HWND second = CreateWindowW(L"STATIC", nullptr, WS_CHILD, 0, 0, 10, 10, host, nullptr, nullptr, nullptr);
    HWND nested = CreateWindowW(L"STATIC", nullptr, WS_CHILD, 1, 1, 8, 8, first, nullptr, nullptr, nullptr);
    assert(first && second && nested);

    const RECT before = ChildBounds(host, first);
    const RECT inner = ChildBounds(first, nested);
    wtl::ChildLayout layout(host);
    layout.Place(first, 20, 30, 100, 80);
    layout.Place(second, 120, 30, 100, 80, true);
    layout.Place(nested, 0, 0, 50, 50);

    // Queueing must leave the current frame intact until Apply.
    RECT current = ChildBounds(host, first);
    assert(EqualRect(&before, &current));
    assert(!HasVisibleStyle(second));

    layout.Apply();
    const RECT expected { 20, 30, 120, 110 };
    current = ChildBounds(host, first);
    assert(EqualRect(&expected, &current));
    assert(HasVisibleStyle(first) && HasVisibleStyle(second));

    // A sibling pass must leave children of another parent alone.
    current = ChildBounds(first, nested);
    assert(EqualRect(&inner, &current));

    wtl::ChildLayout hide(host);
    hide.Place(first, 20, 30, 100, 80, false);
    hide.Place(second, 30, 30, 150, 80);
    hide.Apply();
    assert(!HasVisibleStyle(first) && HasVisibleStyle(second));

    RECT preview = expected;
    wtl::ChildLayout::FinishPreview(host, preview);
    assert(IsRectEmpty(&preview));
    DestroyWindow(host);
}
