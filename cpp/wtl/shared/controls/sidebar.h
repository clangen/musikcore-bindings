#pragma once
#include <windows.h>

namespace wtl {
    bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
        bool dropTarget, bool hovered, bool showAddButton, int addState, bool editing, bool searchActive,
        bool buffered);
}
