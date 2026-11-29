#include "sidebar.h"
#include "theme.h"
#include "app-icons.h"
#include "buffered-paint.h"
#include <algorithm>
#include <string>

static bool PaintSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
    bool dropTarget, bool hovered, bool addPlaylist, int addState, bool editing) {
    if (item.itemID == UINT(-1)) {
        return true;
    }
    const bool selected = !heading && (item.itemState & ODS_SELECTED);
    const int saved = SaveDC(item.hDC);
    RECT rect = item.rcItem;
    HBRUSH brush = (HBRUSH) GetStockObject(DC_BRUSH);
    SetDCBrushColor(item.hDC,
        heading                      ? Theme::Current().panel
            : selected || dropTarget ? Theme::Current().surface
                                     : Theme::Current().background);
    FillRect(item.hDC, &rect, brush);
    if (selected || dropTarget) {
        SetDCBrushColor(item.hDC, Theme::Current().border);
        FrameRect(item.hDC, &rect, brush);
        RECT stripe = rect;
        stripe.right = stripe.left + std::max(2, iconSize / 4);
        SetDCBrushColor(item.hDC, Theme::Current().accent);
        FillRect(item.hDC, &stripe, brush);
    }
    if (hovered && !heading && !selected && !dropTarget) {
        SetDCBrushColor(item.hDC, Theme::Current().hover);
        FillRect(item.hDC, &rect, brush);
        SetDCBrushColor(item.hDC, Theme::Current().border);
        FrameRect(item.hDC, &rect, brush);
    }
    if (dropTarget) {
        SetDCBrushColor(item.hDC, Theme::Current().dropTarget);
        FillRect(item.hDC, &rect, brush);
        SetDCBrushColor(item.hDC, Theme::Current().dropBorder);
        FrameRect(item.hDC, &rect, brush);
    }
    rect.left += iconSize / 2;
    if (!heading) {
        if (icon) {
            DrawIconEx(item.hDC, rect.left, (rect.top + rect.bottom - iconSize) / 2, icon, iconSize, iconSize, 0,
                nullptr, DI_NORMAL);
        }
        rect.left += iconSize + iconSize / 4;
    }
    if (addPlaylist) {
        RECT button = item.rcItem;
        button.left = std::max(button.left, button.right - iconSize * 2);
        if (addState) {
            const int side = std::min(static_cast<int>(button.bottom - button.top) - 4, iconSize + 4);
            const int left = (button.left + button.right - side) / 2;
            const int top = (button.top + button.bottom - side) / 2;
            RECT highlight { left, top, left + side, top + side };
            SetDCBrushColor(item.hDC, addState == 2 ? Theme::Current().controlPressed : Theme::Current().controlHover);
            FillRect(item.hDC, &highlight, brush);
            SetDCBrushColor(item.hDC, Theme::Current().border);
            FrameRect(item.hDC, &highlight, brush);
        }
        DrawIconEx(item.hDC, (button.left + button.right - iconSize) / 2,
            (button.top + button.bottom - iconSize) / 2, AppIcon(L"list-add", iconSize),
            iconSize, iconSize, 0, nullptr, DI_NORMAL);
        rect.right = button.left;
    }
    if (heading) {
        // A small grip makes the whole section heading discoverable as a docking handle.
        const int dot = std::max(1, iconSize / 8);
        const int gap = dot * 2;
        const int right = rect.right - std::max(4, iconSize / 2);
        const int top = (rect.top + rect.bottom - gap * 2 - dot) / 2;
        SetDCBrushColor(item.hDC, Theme::Current().border);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 2; ++x) {
                RECT point { right - gap * (1 - x) - dot, top + gap * y,
                    right - gap * (1 - x), top + gap * y + dot };
                FillRect(item.hDC, &point, brush);
            }
        }
        rect.right = right - gap * 2;
    }
    const auto length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
    if (length >= 0 && !editing) {
        std::wstring text(size_t(length) + 1, L'\0');
        SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, (LPARAM) text.data());
        SelectObject(item.hDC, heading || selected ? bold : (HFONT) SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, Theme::Current().foreground);
        DrawTextW(item.hDC, text.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (dropTarget || ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT))) {
        DrawFocusRect(item.hDC, &item.rcItem);
    }
    RestoreDC(item.hDC, saved);
    return true;
}

bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize, bool dropTarget,
    bool hovered, bool addPlaylist, int addState, bool editing, bool buffered) {
    int width = item.rcItem.right - item.rcItem.left;
    int height = item.rcItem.bottom - item.rcItem.top;
    if (width <= 0 || height <= 0 || item.itemID == UINT(-1)) {
        return true;
    }
    if (!buffered) {
        return PaintSidebarItem(item, heading, bold, icon, iconSize, dropTarget, hovered, addPlaylist, addState, editing);
    }
    PaintBuffered(item.hDC, item.rcItem, [&](HDC dc) {
        auto buffered = item;
        buffered.hDC = dc;
        PaintSidebarItem(buffered, heading, bold, icon, iconSize, dropTarget, hovered, addPlaylist, addState, editing);
    });
    return true;
}
