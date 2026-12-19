#include "dock-controller.h"

void DockController::BeginDockGesture(HWND frame, DockPane pane, int category, POINT point) {
    pendingDock = pane;
    pendingCategory = category;
    dragOrigin = point;
    SetCapture(frame);
}

void DockController::PositionDragLabel(HWND frame, const FrameLayout& layout, POINT pointer) {
    constexpr POINT cursorOffset { 12, 16 };
    constexpr SIZE labelSize { 90, 26 };

    const int left = pointer.x + layout.Pixels(frame, cursorOffset.x);
    const int top = pointer.y + layout.Pixels(frame, cursorOffset.y);

    dragLabel.SetWindowPos(HWND_TOP, left, top, layout.Pixels(frame, labelSize.cx), layout.Pixels(frame, labelSize.cy),
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void DockController::BeginResize(CWindow frame, FrameLayout& layout, POINT pointer, bool browseVisible) {
    if (layout.flexible) {
        POINT logical { layout.Logical(frame, pointer.x), layout.Logical(frame, pointer.y) };

        treeResizeDirection = layout.tree.ResizeDirectionAt(logical);

        if (treeResizeDirection == wtl::ResizeAxis::None) {
            return;
        }

        treeResizing = true;
        treeResizePoint = logical;
    }
    else {
        draggingDivider = layout.DividerAt(frame, pointer, browseVisible);

        if (draggingDivider == Divider::None) {
            return;
        }
    }

    layout.BeginResize();
    frame.SetCapture();
}

bool DockController::ResizeTree(HWND frame, FrameLayout& layout, POINT pointer) {
    POINT logical { layout.Logical(frame, pointer.x), layout.Logical(frame, pointer.y) };
    POINT delta { logical.x - treeResizePoint.x, logical.y - treeResizePoint.y };

    if (!layout.tree.ResizeAt(treeResizePoint, delta)) {
        return false;
    }

    treeResizePoint = logical;

    return true;
}

bool DockController::FinishResize(HWND frame, FrameLayout& layout) {
    if (!treeResizing && draggingDivider == Divider::None) {
        return false;
    }

    layout.EndResize(frame);
    treeResizing = false;
    draggingDivider = Divider::None;

    return true;
}
