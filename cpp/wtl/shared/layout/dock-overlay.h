#pragma once
#include "wtl-controls.h"

namespace wtl {
    inline void ConfigureDockOverlay(CWindow overlay) {
        overlay.ModifyStyleEx(0, WS_EX_LAYERED);

        if (!SetLayeredWindowAttributes(overlay, 0, 255, LWA_ALPHA)) {
            overlay.ModifyStyleEx(WS_EX_LAYERED, 0);
        }
    }

    inline void PlaceDockOverlay(CWindow overlay, int x, int y, int width, int height) {
        if (overlay.IsWindowVisible()) {
            RECT bounds {};
            overlay.GetWindowRect(&bounds);
            ::MapWindowPoints(nullptr, overlay.GetParent(), reinterpret_cast<POINT*>(&bounds), 2);
            const RECT next { x, y, x + width, y + height };

            if (EqualRect(&bounds, &next)) {
                return;
            }
        }

        overlay.SetWindowPos(HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}
