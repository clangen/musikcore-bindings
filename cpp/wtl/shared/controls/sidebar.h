#pragma once
#include <windows.h>

namespace wtl {
    // Reserve the selection stripe on every row so the icon, label and inline
    // editor remain aligned as selection changes.
    struct SidebarMetrics {
        explicit SidebarMetrics(int iconSize)
        : stripe(iconSize / 2)
        , iconLeft(stripe + iconSize / 4)
        , textLeft(iconLeft + iconSize + iconSize / 4) {}

        int stripe, iconLeft, textLeft;
    };

    bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
        bool dropTarget, bool hovered, bool showAddButton, int addState, bool editing, bool searchActive,
        bool buffered);
}
