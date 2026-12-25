#include "sidebar.h"
#include "theme/theme.h"
#include "icon-button.h"
#include "drawing/panel.h"
#include "drawing/control-style.h"
#include <algorithm>
#include <string>

namespace wtl {
    bool DrawSidebarItem(const DRAWITEMSTRUCT& item, bool heading, HFONT bold, HICON icon, int iconSize,
        bool dropTarget, bool hovered, bool showAddButton, int addState, bool editing, bool editingSearch) {
        if (item.itemID == UINT(-1) || IsRectEmpty(&item.rcItem)) {
            return true;
        }

        const SidebarMetrics metrics(iconSize);
        const bool selected = !heading && (item.itemState & ODS_SELECTED);
        const bool focused = (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT);
        const int saved = SaveDC(item.hDC);
        RECT rect = item.rcItem;
        HBRUSH brush = (HBRUSH) GetStockObject(DC_BRUSH);
        ControlStyle::SidebarLayout layout {};
        if (dropTarget || editingSearch) {
            // The drag target and the margins around the native editor stay opaque.
            const auto& colors = Theme::Current();
            SetDCBrushColor(item.hDC, dropTarget ? colors.dropTarget : colors.background);
            FillRect(item.hDC, &rect, brush);
            SetDCBrushColor(item.hDC, dropTarget ? colors.dropBorder : Theme::SearchHighlight());
            FrameRect(item.hDC, &rect, brush);
        }
        else {
            layout = ControlStyle::For(item.hwndItem)
                         .DrawRow(item.hwndItem, item.hDC, rect, { iconSize, heading, selected, hovered, focused });
        }

        if (heading) {
            rect.left += layout.headingLeft;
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

            // Keep the whole end of the heading clickable, even outside the circle.
            const int side = std::min<int>(button.bottom - button.top, MulDiv(iconSize, IconButton::RoundSize, 16));
            const int left = (button.left + button.right - side) / 2 - layout.buttonInset;
            const int top = (button.top + button.bottom - side) / 2;
            const RECT glyph { left, top, left + side, top + side };
            if (addState) {
                const auto& palette = Theme::Current();
                IconButton::DrawCircle(item.hDC, glyph,
                    addState == 2 ? palette.sidebarAddPressed : palette.sidebarAddHover, layout.buttonBackground);
            }
            IconButton::DrawPlus(item.hDC, glyph);
            rect.right = button.left - layout.buttonInset;
        }

        const auto length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);

        if (length >= 0 && !editing && !editingSearch) {
            std::wstring text(size_t(length) + 1, L'\0');
            SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, (LPARAM) text.data());
            SelectObject(item.hDC, heading || selected ? bold : (HFONT) SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, Theme::Current().foreground);
            constexpr UINT format = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
            if (!dropTarget) {
                DrawPanelText(item.hwndItem, item.hDC, text.c_str(), -1, rect, format);
            }
            else {
                DrawTextW(item.hDC, text.c_str(), -1, &rect, format);
            }
        }

        RestoreDC(item.hDC, saved);

        return true;
    }
}
