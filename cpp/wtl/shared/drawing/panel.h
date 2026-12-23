#pragma once
#include "buffered-paint.h"
#include <uxtheme.h>

namespace wtl {
    // All panes share the backdrop of their top-level window. A pane that
    // floats out of the frame automatically returns to normal GDI painting.
    inline constexpr wchar_t BackdropProperty[] = L"musikcube.Backdrop";
    inline bool HasBackdrop(HWND child) {
        HWND frame = GetAncestor(child, GA_ROOT);
        if (!GetPropW(frame, BackdropProperty)) {
            return false;
        }
        // Native views such as the equalizer can contain custom controls.
        // Their descendants draw into the same opaque layer as their parent.
        for (HWND window = child; window && window != frame; window = GetParent(window)) {
            if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) {
                return false;
            }
        }
        return true;
    }

    void FillPanel(HWND window, HDC dc, const RECT& bounds, COLORREF background);
    void DrawPanelText(HWND window, HDC dc, const wchar_t* text, int length, RECT bounds, UINT format);
    void FinishPanel(HPAINTBUFFER handle, RECT bounds);

    // Ordinary GDI drawing is opaque. FillPanel and DrawPanelText preserve
    // the backdrop in the parts of a control that should show through.
    template<typename Paint> void PaintPanel(HWND window, HDC dc, RECT bounds, Paint paint, bool opaque = false) {
        if (!HasBackdrop(window)) {
            PaintBuffered(dc, bounds, paint);
            return;
        }
        HDC buffer = nullptr;
        BP_PAINTPARAMS params { sizeof(params), BPPF_NOCLIP | BPPF_ERASE };
        auto handle = BeginBufferedPaint(dc, &bounds, BPBF_TOPDOWNDIB, &params, &buffer);
        if (!handle) {
            paint(dc);
            return;
        }
        paint(buffer);
        if (opaque) {
            BufferedPaintSetAlpha(handle, nullptr, 255);
        }
        else {
            FinishPanel(handle, bounds);
        }
        EndBufferedPaint(handle, TRUE);
    }

    template<typename Paint> void PaintOpaque(HWND window, HDC dc, RECT bounds, Paint paint) {
        PaintPanel(window, dc, bounds, paint, true);
    }
}
