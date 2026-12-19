#pragma once
#include <windows.h>
#include <commctrl.h>

namespace wtl {
    void ConfigureSlider(HWND bar);
    LRESULT DrawSlider(const NMCUSTOMDRAW& draw, bool centered = false);
}
