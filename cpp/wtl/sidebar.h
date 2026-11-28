#pragma once
#include <windows.h>
#include <shellapi.h>
#include <map>

// Stock shell icons are owned by this window and replaced when DPI changes.
class SidebarIcons {
public:
    ~SidebarIcons();
    HICON Get(SHSTOCKICONID id, int size);

private:
    void Clear();
    int pixelSize = 0;
    std::map<SHSTOCKICONID, HICON> icons;
};

bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize, bool dropTarget,
    bool hovered, bool addPlaylist, int addState, bool buffered);
