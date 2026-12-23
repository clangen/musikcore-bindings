#pragma once
#include <windows.h>

namespace wtl {
    class ListBox {
    public:
        // Attach to an owner-drawn list box. Keep drawing each complete row in
        // the parent's WM_DRAWITEM handler. The decorator supplies its buffer.
        static bool Attach(HWND list);
    };
}
