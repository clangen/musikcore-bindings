#pragma once
#include <windows.h>
#include <commctrl.h>

namespace wtl {
    // Owner-drawn static controls cover their entire client area in one pass.
    inline LRESULT CALLBACK BufferedStaticInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
        if (message == WM_ERASEBKGND) {
            return 1;
        }

        return DefSubclassProc(hwnd, message, w, l);
    }
}
