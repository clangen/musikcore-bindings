#include "child-layout.h"
#include "drawing/panel.h"

namespace wtl {
    namespace {
        constexpr wchar_t PreviewLayer[] = L"musikcube.PreviewLayer";

        void SuspendLayers(HWND parent) {
            for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                BYTE alpha = 0;
                DWORD flags = 0;
                if (!(GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_LAYERED) || !IsWindowVisible(child) ||
                    !GetLayeredWindowAttributes(child, nullptr, &alpha, &flags) || flags != LWA_ALPHA || alpha != 255)
                {
                    continue;
                }

                // Leave the control visible for WM_PRINT, but present only its
                // pixels in the shared preview until the drag ends.
                if (SetPropW(child, PreviewLayer, parent) && !SetLayeredWindowAttributes(child, 0, 0, LWA_ALPHA)) {
                    RemovePropW(child, PreviewLayer);
                }
            }
        }

        void RestoreLayers(HWND parent) {
            for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                if (RemovePropW(child, PreviewLayer)) {
                    // Repopulate the resized surface before making it visible.
                    RedrawWindow(child, nullptr, nullptr,
                        RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    SetLayeredWindowAttributes(child, 0, 255, LWA_ALPHA);
                }
            }
        }
    }

    void ChildLayout::Place(
        HWND child, int x, int y, int width, int height, std::optional<bool> visibility, std::optional<HWND> after) {
        if (!child || GetParent(child) != parent) {
            return;
        }

        RECT current {};
        GetWindowRect(child, &current);
        MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&current), 2);
        RECT next { x, y, x + width, y + height };

        // Test the child's own style. IsWindowVisible also checks its ancestors,
        // which may temporarily have redraw disabled during a nested layout.
        const bool shown = (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0;
        const bool visible = visibility.value_or(shown);

        if (visible == shown && EqualRect(&current, &next)) {
            return;
        }

        UINT flags = SWP_NOACTIVATE | SWP_NOREDRAW;

        if (!after) {
            flags |= SWP_NOZORDER;
        }

        if (visible != shown) {
            flags |= visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        }

        // Include exposed pixels at the old location as well as the destination.
        if (shown) {
            UnionRect(&dirty, &dirty, &current);
        }

        if (visible) {
            UnionRect(&dirty, &dirty, &next);
        }

        placements.push_back({ child, after.value_or(nullptr), x, y, width, height, flags, shown && visible });
    }

    void ChildLayout::BeginPreview(HWND parent, RECT& bounds) {
        if (!IsRectEmpty(&bounds) || !HasBackdrop(parent) || !IsWindowVisible(parent)) {
            return;
        }
        ChildLayout initial(parent);
        GetClientRect(parent, &initial.dirty);
        if (!IsRectEmpty(&initial.dirty) && initial.PaintPreview()) {
            bounds = initial.dirty;
            SuspendLayers(parent);
        }
    }

    void ChildLayout::Apply(RECT* previewBounds) {
        if (placements.empty()) {
            return;
        }

        const bool preview = previewBounds && IsWindowVisible(parent);
        if (preview && IsRectEmpty(previewBounds)) {
            // A splitter moves the panes without resizing the frame.
            BeginPreview(parent, *previewBounds);
        }

        // Some controls paint directly in WM_SIZE despite SWP_NOREDRAW.
        // Resume them before WM_PRINT so they can draw into the shared bitmap.
        SetRedraw(FALSE);
        MoveChildren();
        SetRedraw(TRUE);

        RECT client {};
        GetClientRect(parent, &client);

        if (!IntersectRect(&dirty, &dirty, &client)) {
            return;
        }

        if (preview && PaintPreview()) {
            // The bitmap already contains every child in this rectangle. A queued
            // erase or child paint would expose an intermediate frame again.
            UnionRect(previewBounds, previewBounds, &dirty);
            RedrawWindow(parent, &dirty, nullptr, RDW_VALIDATE | RDW_NOERASE | RDW_NOFRAME | RDW_ALLCHILDREN);
            return;
        }

        if (preview) {
            FinishPreview(parent, *previewBounds);
        }
        RedrawWindow(parent, &dirty, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }

    void ChildLayout::FinishPreview(HWND parent, RECT& bounds) {
        if (!IsRectEmpty(&bounds)) {
            RestoreLayers(parent);
            RedrawWindow(parent, &bounds, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
            SetRectEmpty(&bounds);
        }
    }

    void ChildLayout::SetRedraw(BOOL enabled) {
        // WM_SETREDRAW(TRUE) can show hidden windows. Only pause a child
        // when it stays visible on both sides of this layout change.
        for (const auto& item : placements) {
            if (item.pauseRedraw && !GetPropW(item.child, PreviewLayer)) {
                SendMessageW(item.child, WM_SETREDRAW, enabled, 0);
            }
        }
    }

    void ChildLayout::MoveChildren() {
        HDWP batch = BeginDeferWindowPos(static_cast<int>(placements.size()));

        for (const auto& item : placements) {
            if (!batch) {
                break;
            }

            batch = DeferWindowPos(batch, item.child, item.after, item.x, item.y, item.width, item.height, item.flags);
        }

        // A failed DeferWindowPos invalidates the whole batch. Replay every
        // requested move, including the ones queued before the failure.
        if (!batch || !EndDeferWindowPos(batch)) {
            for (const auto& item : placements) {
                SetWindowPos(item.child, item.after, item.x, item.y, item.width, item.height, item.flags);
            }
        }
    }

    bool ChildLayout::PaintPreview() {
        // A normal client DC clips out the children of a WS_CLIPCHILDREN host.
        // This copy must cover them, including their borders and the gaps between them.
        HDC output = GetDCEx(parent, nullptr, DCX_CACHE);

        if (!output) {
            return false;
        }

        bool complete = false;
        IntersectClipRect(output, dirty.left, dirty.top, dirty.right, dirty.bottom);

        auto draw = [&](HDC dc, HPAINTBUFFER buffer) {
            SendMessageW(parent, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
            complete = DrawChildren(dc, buffer);
        };

        if (HasBackdrop(parent)) {
            // A single 32-bit surface lets the native controls paint directly
            // into the frame, including their headers, borders and scrollbars.
            HDC dc = nullptr;
            BP_PAINTPARAMS params { sizeof(params), BPPF_NOCLIP };
            if (auto buffer = BeginBufferedPaint(output, &dirty, BPBF_TOPDOWNDIB, &params, &dc)) {
                draw(dc, buffer);
                complete = SUCCEEDED(EndBufferedPaint(buffer, complete)) && complete;
            }
        }
        else {
            PaintBuffered(output, dirty, [&](HDC dc) {
                draw(dc, nullptr);
            });
        }

        ReleaseDC(parent, output);

        return complete;
    }

    bool ChildLayout::DrawChildren(HDC dc, HPAINTBUFFER buffer) const {
        // Walk back to front so overlapping controls retain their z-order.
        HWND bottom = GetWindow(GetWindow(parent, GW_CHILD), GW_HWNDLAST);

        for (HWND child = bottom; child; child = GetWindow(child, GW_HWNDPREV)) {
            if (!IsWindowVisible(child)) {
                continue;
            }

            RECT bounds {}, overlap {};
            GetWindowRect(child, &bounds);
            MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&bounds), 2);

            if (!IntersectRect(&overlap, &bounds, &dirty)) {
                continue;
            }

            int saved = SaveDC(dc);

            if (!saved) {
                return false;
            }

            // WM_PRINT expects the child's origin at (0, 0). Keep the buffer's
            // existing offset and isolate each child's clip and drawing state.
            IntersectClipRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
            OffsetViewportOrgEx(dc, bounds.left, bounds.top, nullptr);

            SendMessageW(child, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
            RestoreDC(dc, saved);

            // Native GDI drawing clears alpha. Only the area occupied by this
            // control should obscure the backdrop.
            if (buffer && (GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_LAYERED) &&
                FAILED(BufferedPaintSetAlpha(buffer, &overlap, 255)))
            {
                return false;
            }
        }

        return true;
    }
}
