#pragma once

#include <windows.h>
#include <uxtheme.h>
#include <optional>
#include <vector>

namespace wtl {
    // One instance represents a single layout pass for siblings of the same parent.
    // Queue their final positions with Place(), then call Apply() once. A child can
    // run its own layout from WM_SIZE while the outer batch is being applied.
    class ChildLayout {
    public:
        explicit ChildLayout(HWND parent)
        : parent(parent) {}

        HWND Parent() const { return parent; }

        // Omitting visibility or the insertion point preserves that attribute.
        // An explicit HWND_TOP is meaningful even though its value is zero.
        void Place(HWND child, int x, int y, int width, int height, std::optional<bool> visibility = {},
            std::optional<HWND> after = {});

        // An attached Frame supplies a single preview for the entire drag.
        bool Resizing() const;

        // Preserve the pixels behind layered controls before reparenting them.
        static void Snapshot(HWND parent, RECT screenBounds);
        void Apply();

    private:
        friend class Frame;
        // Prepare the current frame before Windows resizes its backing surface.
        static void BeginPreview(HWND parent, RECT& bounds);

        // Call on release or lost capture so controls can resume native painting.
        static void FinishPreview(HWND parent, RECT& bounds);

        struct Placement {
            HWND child;
            HWND after;
            int x, y;
            int width, height;
            UINT flags;
            bool pauseRedraw;
        };

        void SetRedraw(BOOL enabled);
        void MoveChildren();
        bool PaintPreview();
        bool DrawChildren(HDC dc, HPAINTBUFFER buffer) const;

        HWND parent;
        RECT dirty {};
        std::vector<Placement> placements;
    };
}
