#pragma once
#include <windows.h>
#include <string>
#include <functional>
#include <vector>

namespace wtl {
    // Keep the strip alive for the lifetime of its tab control.
    class TabStrip {
    public:
        struct Item {
            std::wstring text;
            std::wstring icon;
            bool closable = false;
            bool muted = false;
            std::wstring tooltip;
        };

        void Attach(HWND tabs, std::function<void(int)> close, std::function<void(int)> select,
            std::function<void(int, int)> move, std::function<void(int)> configure);
        void SetItems(std::vector<Item> items, int selected);
        void SetMetrics(int zoomPercent, int paneEdge);

        // Continue the tab strip underneath adjacent toolbar buttons.
        RECT PaintBackground(HDC dc, const RECT& bounds) const;

    private:
        static LRESULT CALLBACK Input(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data);
        int Scale(int logical) const;
        RECT CloseBounds(RECT tab) const;
        int Hit(POINT point, int offset) const;
        int DropTarget(POINT point) const;
        void ScrollDuringDrag();
        int CloseAt(POINT point, int offset) const;

        HWND window = nullptr;
        std::vector<Item> items;
        std::function<void(int)> close;
        std::function<void(int)> select;
        std::function<void(int, int)> move;
        std::function<void(int)> configure;
        int pressed = -1;
        int target = -1;
        POINT origin {}, pointer {};
        bool closing = false;
        bool dragging = false;
        int zoomPercent = 100;
        int paneEdge = 0;
    };
}
