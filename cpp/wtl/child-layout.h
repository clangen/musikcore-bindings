#pragma once

#include <windows.h>
#include <optional>
#include <vector>
#include "buffered-paint.h"

// Move siblings together, then repaint the old and new bounds in one pass.
// A child can lay out its own controls during WM_SIZE. Leave that paint to
// the outer layout so the parent and its descendants are ready together.
class ChildLayout {
public:
    explicit ChildLayout(HWND parent) : parent(parent) {}

    HWND Parent() const { return parent; }

    void Place(HWND child, int x, int y, int width, int height, std::optional<bool> visibility = {},
        std::optional<HWND> after = {}) {
        if (!child || GetParent(child) != parent) {
            return;
        }
        RECT current {};
        GetWindowRect(child, &current);
        MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&current), 2);
        RECT next { x, y, x + width, y + height };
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
        if (shown) {
            UnionRect(&dirty, &dirty, &current);
        }
        if (visible) {
            UnionRect(&dirty, &dirty, &next);
        }
        placements.push_back({ child, after.value_or(nullptr), x, y, width, height, flags, shown && visible });
    }

    void Apply(RECT* previewBounds = nullptr) {
        if (placements.empty()) {
            return;
        }
        // SWP_NOREDRAW alone still lets native controls draw during WM_SIZE.
        // WM_SETREDRAW(TRUE) can show a hidden control, so only pair these
        // messages on children that stay visible throughout the move.
        SetRedraw(FALSE);
        HDWP batch = BeginDeferWindowPos(static_cast<int>(placements.size()));
        for (const auto& item : placements) {
            if (!batch) {
                break;
            }
            batch = DeferWindowPos(batch, item.child, item.after, item.x, item.y, item.width, item.height, item.flags);
        }
        if (!batch || !EndDeferWindowPos(batch)) {
            for (const auto& item : placements) {
                SetWindowPos(item.child, item.after, item.x, item.y, item.width, item.height, item.flags);
            }
        }
        SetRedraw(TRUE);
        RECT client {};
        GetClientRect(parent, &client);
        if (!IntersectRect(&dirty, &dirty, &client)) {
            return;
        }
        if (previewBounds && IsWindowVisible(parent) && PaintPreview()) {
            UnionRect(previewBounds, previewBounds, &dirty);
            RedrawWindow(parent, &dirty, nullptr, RDW_VALIDATE | RDW_NOERASE | RDW_NOFRAME | RDW_ALLCHILDREN);
            return;
        }
        RedrawWindow(parent, &dirty, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }

    static void FinishPreview(HWND parent, RECT& bounds) {
        if (!IsRectEmpty(&bounds)) {
            RedrawWindow(parent, &bounds, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
            SetRectEmpty(&bounds);
        }
    }

private:
    void SetRedraw(BOOL enabled) {
        for (const auto& item : placements) {
            if (item.pause) {
                SendMessageW(item.child, WM_SETREDRAW, enabled, 0);
            }
        }
    }

    bool PaintPreview() {
        // Include the child windows in the destination clip for this one copy.
        HDC output = GetDCEx(parent, nullptr, DCX_CACHE);
        if (!output) {
            return false;
        }
        bool complete = true;
        IntersectClipRect(output, dirty.left, dirty.top, dirty.right, dirty.bottom);
        PaintBuffered(output, dirty, [&](HDC dc) {
            SendMessageW(parent, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
            // Paint back to front so overlapping controls keep their z-order.
            // WM_PRINT includes each pane's children in the same bitmap.
            HWND bottom = GetWindow(GetWindow(parent, GW_CHILD), GW_HWNDLAST);
            for (HWND child = bottom; child; child = GetWindow(child, GW_HWNDPREV)) {
                RECT bounds {}, overlap {};
                GetWindowRect(child, &bounds);
                MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&bounds), 2);
                if (!IsWindowVisible(child) || !IntersectRect(&overlap, &bounds, &dirty)) {
                    continue;
                }
                int saved = SaveDC(dc);
                if (!saved) {
                    complete = false;
                    return;
                }
                IntersectClipRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
                OffsetViewportOrgEx(dc, bounds.left, bounds.top, nullptr);
                SendMessageW(child, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                    PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
                RestoreDC(dc, saved);
            }
        });
        ReleaseDC(parent, output);
        return complete;
    }

    struct Placement {
        HWND child, after;
        int x, y, width, height;
        UINT flags;
        bool pause;
    };
    HWND parent;
    RECT dirty {};
    std::vector<Placement> placements;
};
