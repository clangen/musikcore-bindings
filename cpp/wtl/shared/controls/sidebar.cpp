#include "sidebar.h"
#include "theme/theme.h"
#include "drawing/icon-cache.h"
#include "drawing/panel.h"
#include <algorithm>
#include <string>

namespace wtl {
    static bool PaintSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
        bool dropTarget, bool hovered, bool showAddButton, int addState, bool editing, bool searchActive) {
        if (item.itemID == UINT(-1)) {
            return true;
        }

        const SidebarMetrics metrics(iconSize);
        const bool selected = !heading && (item.itemState & ODS_SELECTED);
        const int saved = SaveDC(item.hDC);
        RECT rect = item.rcItem;
        HBRUSH brush = (HBRUSH) GetStockObject(DC_BRUSH);
        const bool plain = !heading && !selected && !dropTarget && !hovered;
        if (plain) {
            FillPanel(item.hwndItem, item.hDC, rect, Theme::Current().background);
        }
        else {
            SetDCBrushColor(item.hDC, heading ? Theme::Current().panel : Theme::Current().surface);
            FillRect(item.hDC, &rect, brush);
        }

        if (selected || dropTarget) {
            const auto& palette = Theme::Current();
            SetDCBrushColor(item.hDC, palette.sidebarSelectionBorder);
            FrameRect(item.hDC, &rect, brush);
            RECT stripe = rect;
            stripe.right = stripe.left + metrics.stripe;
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

        if (searchActive) {
            SetDCBrushColor(item.hDC, Theme::SearchHighlight());
            FrameRect(item.hDC, &rect, brush);
        }

        if (heading) {
            rect.left += iconSize / 2;
        }
        else {
            if (icon) {
                DrawIconEx(item.hDC, rect.left + metrics.iconLeft, (rect.top + rect.bottom - iconSize) / 2, icon,
                    iconSize, iconSize, 0, nullptr, DI_NORMAL);
            }

            rect.left += metrics.textLeft;
        }

        if (showAddButton) {
            RECT button = item.rcItem;
            button.left = std::max(button.left, button.right - iconSize * 2);

            if (addState) {
                const int side = std::min(static_cast<int>(button.bottom - button.top) - 4, iconSize + 4);
                const int left = (button.left + button.right - side) / 2;
                const int top = (button.top + button.bottom - side) / 2;
                RECT highlight { left, top, left + side, top + side };
                const auto& palette = Theme::Current();
                SetDCBrushColor(item.hDC, addState == 2 ? palette.sidebarAddPressed : palette.sidebarAddHover);
                FillRect(item.hDC, &highlight, brush);
                SetDCBrushColor(item.hDC, Theme::Current().border);
                FrameRect(item.hDC, &highlight, brush);
            }

            DrawIconEx(item.hDC, (button.left + button.right - iconSize) / 2,
                (button.top + button.bottom - iconSize) / 2, LoadThemedIcon(L"list-add", iconSize), iconSize, iconSize,
                0, nullptr, DI_NORMAL);
            rect.right = button.left;
        }

        const auto length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);

        if (length >= 0 && !editing) {
            std::wstring text(size_t(length) + 1, L'\0');
            SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, (LPARAM) text.data());
            SelectObject(item.hDC,
                heading || selected || searchActive ? bold : (HFONT) SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, Theme::Current().foreground);
            constexpr UINT format = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
            if (plain) {
                DrawPanelText(item.hwndItem, item.hDC, text.c_str(), -1, rect, format);
            }
            else {
                DrawTextW(item.hDC, text.c_str(), -1, &rect, format);
            }
        }

        if (!dropTarget && (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
            DrawFocusRect(item.hDC, &item.rcItem);
        }

        RestoreDC(item.hDC, saved);

        return true;
    }

    bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
        bool dropTarget, bool hovered, bool showAddButton, int addState, bool editing, bool searchActive,
        bool buffered) {
        int width = item.rcItem.right - item.rcItem.left;
        int height = item.rcItem.bottom - item.rcItem.top;

        if (width <= 0 || height <= 0 || item.itemID == UINT(-1)) {
            return true;
        }

        if (!buffered) {
            return PaintSidebarItem(item, heading, bold, icon, iconSize, dropTarget, hovered, showAddButton, addState,
                editing, searchActive);
        }

        PaintBuffered(item.hDC, item.rcItem, [&](HDC dc) {
            auto buffered = item;
            buffered.hDC = dc;
            PaintSidebarItem(buffered, heading, bold, icon, iconSize, dropTarget, hovered, showAddButton, addState,
                editing, searchActive);
        });

        return true;
    }
}
