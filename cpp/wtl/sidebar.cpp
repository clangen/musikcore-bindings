#include "sidebar.h"
#include <algorithm>
#include <string>

SidebarIcons::~SidebarIcons() { Clear(); }

void SidebarIcons::Clear() {
    for (const auto& entry : icons) DestroyIcon(entry.second);
    icons.clear();
}

HICON SidebarIcons::Get(SHSTOCKICONID id, int size) {
    if (pixelSize != size) {
        Clear();
        pixelSize = size;
    }
    auto [entry, inserted] = icons.try_emplace(id, nullptr);
    if (inserted) {
        SHSTOCKICONINFO info{sizeof(info)};
        const UINT flags = SHGSI_ICON | (size <= 16 ? SHGSI_SMALLICON : SHGSI_LARGEICON);
        if (SUCCEEDED(SHGetStockIconInfo(id, flags, &info))) entry->second = info.hIcon;
    }
    return entry->second;
}

bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold,
    HICON icon, int iconSize, bool dropTarget, bool hovered) {
    if (item.itemID == UINT(-1)) return true;
    const bool selected = !heading && (item.itemState & ODS_SELECTED);
    const int saved = SaveDC(item.hDC);
    RECT rect = item.rcItem;
    HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
    SetDCBrushColor(item.hDC, heading ? RGB(194,190,181) :
        selected || dropTarget ? RGB(255,255,255) : RGB(214,211,203));
    FillRect(item.hDC, &rect, brush);
    if (selected || dropTarget) {
        FrameRect(item.hDC, &rect, GetSysColorBrush(COLOR_3DSHADOW));
        RECT stripe = rect;
        stripe.right = stripe.left + std::max(2, iconSize / 4);
        SetDCBrushColor(item.hDC, RGB(20,40,84));
        FillRect(item.hDC, &stripe, brush);
    }
    if (hovered && !heading && !selected && !dropTarget) {
        SetDCBrushColor(item.hDC, RGB(238,236,230));
        FillRect(item.hDC, &rect, brush);
        SetDCBrushColor(item.hDC, RGB(162,158,149));
        FrameRect(item.hDC, &rect, brush);
    }
    if (dropTarget) {
        SetDCBrushColor(item.hDC, RGB(204,218,237));
        FillRect(item.hDC, &rect, brush);
        SetDCBrushColor(item.hDC, RGB(37,72,122));
        FrameRect(item.hDC, &rect, brush);
    }
    rect.left += iconSize / 2;
    if (!heading) {
        if (icon) DrawIconEx(item.hDC, rect.left, (rect.top + rect.bottom - iconSize) / 2,
            icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
        rect.left += iconSize + iconSize / 4;
    }
    const auto length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
    if (length >= 0) {
        std::wstring text(size_t(length) + 1, L'\0');
        SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, (LPARAM)text.data());
        SelectObject(item.hDC, heading || selected ? bold :
            (HFONT)SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, RGB(25,25,25));
        DrawTextW(item.hDC, text.c_str(), -1, &rect,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (dropTarget || ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)))
        DrawFocusRect(item.hDC, &item.rcItem);
    RestoreDC(item.hDC, saved);
    return true;
}
