#include "dock-controller.h"
#include "shared/drawing/frame.h"

void DockController::BeginResize(CWindow frame, FrameLayout& layout, POINT pointer, bool browseVisible) {
    draggingDivider = layout.DividerAt(frame, pointer, browseVisible);
    if (draggingDivider == Divider::None) {
        return;
    }
    wtl::Frame::BeginResize(frame);
    frame.SetCapture();
}

bool DockController::FinishResize(HWND frame) {
    if (draggingDivider == Divider::None) {
        return false;
    }

    wtl::Frame::EndResize(frame);
    draggingDivider = Divider::None;

    return true;
}
