#pragma once
#include <windows.h>

bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize, bool dropTarget,
    bool hovered, bool addPlaylist, int addState, bool editing, bool searchActive, bool buffered);
