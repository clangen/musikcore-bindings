#pragma once
#include <windows.h>

namespace wtl {
    void ConfigureIconButton(HWND button);
    void DrawIconButton(HWND button, HDC dc, const RECT& bounds, UINT state, int size, bool toggled);
}
