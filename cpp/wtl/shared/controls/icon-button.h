#pragma once
#include <windows.h>

namespace wtl {
    class IconButton {
    public:
        // Set the icon with BM_SETIMAGE and forward WM_DRAWITEM to Draw.
        static bool Attach(HWND button);
        static void Draw(const DRAWITEMSTRUCT& item, int iconSize, bool toggled = false);
    };
}
