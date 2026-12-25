#pragma once
#include <windows.h>

namespace wtl {
    // Resolve the style at paint time. A pane can move to a different frame
    // or become opaque without recreating its controls.
    class ControlStyle {
    public:
        static const ControlStyle& For(HWND window);
        static const ControlStyle& Solid();

        struct Button {
            HICON icon;
            int size;
            bool enabled, hovered, pressed, focused;
        };
        virtual void DrawButton(HWND window, HDC dc, RECT bounds, const Button& button) const = 0;

        struct SidebarRow {
            int iconSize;
            bool heading, selected, hovered, focused;
        };
        struct SidebarLayout {
            int headingLeft, buttonInset;
            COLORREF buttonBackground;
        };
        virtual SidebarLayout DrawRow(HWND window, HDC dc, RECT bounds, const SidebarRow& row) const = 0;

        struct Slider {
            RECT channel, fill;
            int marker;
            bool vertical, focused;
        };
        virtual void DrawSlider(HWND window, HDC dc, const Slider& slider) const = 0;

        const int trackHeight, trackInset, trackBorder;

    protected:
        ControlStyle(int height, int inset, int border)
        : trackHeight(height)
        , trackInset(inset)
        , trackBorder(border) {}
        ~ControlStyle() = default;
    };
}
