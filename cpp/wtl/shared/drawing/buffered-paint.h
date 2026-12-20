#pragma once

#include <windows.h>

namespace wtl {
    // Paint in the caller's coordinates, then copy through the target DC's existing clip.
    // Snapshot the bounds in case the painter adjusts its layout rectangle.
    // If a buffer cannot be created or copied, the same painter is run directly.
    template<typename Painter> void PaintBuffered(HDC target, const RECT bounds, Painter&& paint) {
        const int width = bounds.right - bounds.left;
        const int height = bounds.bottom - bounds.top;

        if (!target || width <= 0 || height <= 0) {
            return;
        }

        HDC memory = CreateCompatibleDC(target);
        HBITMAP bitmap = memory ? CreateCompatibleBitmap(target, width, height) : nullptr;
        HGDIOBJ previous = bitmap ? SelectObject(memory, bitmap) : nullptr;
        bool buffered = previous && previous != HGDI_ERROR;

        if (buffered) {
            SetViewportOrgEx(memory, -bounds.left, -bounds.top, nullptr);
            int saved = SaveDC(memory);
            paint(memory);

            if (saved) {
                RestoreDC(memory, saved);
            }

            buffered = BitBlt(target, bounds.left, bounds.top, width, height, memory, bounds.left, bounds.top, SRCCOPY);
            SelectObject(memory, previous);
        }

        if (bitmap) {
            DeleteObject(bitmap);
        }

        if (memory) {
            DeleteDC(memory);
        }

        if (!buffered) {
            int saved = SaveDC(target);
            paint(target);

            if (saved) {
                RestoreDC(target, saved);
            }
        }
    }
}
