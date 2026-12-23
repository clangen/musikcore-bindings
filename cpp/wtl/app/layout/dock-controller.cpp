#include "dock-controller.h"
#include "shared/drawing/frame.h"

void DockController::BeginDockGesture(HWND frame, int pane, POINT point) {
    pendingPane = pane;
    dragOrigin = point;
    SetCapture(frame);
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

    wtl::Frame::BeginResize(frame);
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

bool DockController::FinishResize(HWND frame) {
    if (!treeResizing && draggingDivider == Divider::None) {
        return false;
    }

    wtl::Frame::EndResize(frame);
    treeResizing = false;
    draggingDivider = Divider::None;

    return true;
}
