#include "sidebar.h"
#include "theme/theme.h"
#include "icon-button.h"
#include "drawing/panel.h"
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
        const int saved = SaveDC(item.hDC);
        RECT rect = item.rcItem;
        HBRUSH brush = (HBRUSH) GetStockObject(DC_BRUSH);
        const bool plain = !heading && !selected && !dropTarget && !hovered && !editingSearch;
        if (editingSearch) {
            // The native edit is opaque. Continue its background behind the
            // icon and both margins so acrylic never splits the field in two.
            SetDCBrushColor(item.hDC, Theme::Current().background);
            FillRect(item.hDC, &rect, brush);
            SetDCBrushColor(item.hDC, Theme::SearchHighlight());
            FrameRect(item.hDC, &rect, brush);
        }
        else if (plain) {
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

        if (hovered && !heading && !selected && !dropTarget && !editingSearch) {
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

            // Keep the whole end of the heading clickable, even outside the circle.
            const int side = std::min<int>(button.bottom - button.top, MulDiv(iconSize, IconButton::RoundSize, 16));
            const int left = (button.left + button.right - side) / 2;
            const int top = (button.top + button.bottom - side) / 2;
            const RECT glyph { left, top, left + side, top + side };
            if (addState) {
                const auto& palette = Theme::Current();
                IconButton::DrawCircle(item.hDC, glyph,
                    addState == 2 ? palette.sidebarAddPressed : palette.sidebarAddHover, palette.panel);
            }
            IconButton::DrawPlus(item.hDC, glyph);
            rect.right = button.left;
        }

        const auto length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);

        if (length >= 0 && !editing && !editingSearch) {
            std::wstring text(size_t(length) + 1, L'\0');
            SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, (LPARAM) text.data());
            SelectObject(item.hDC, heading || selected ? bold : (HFONT) SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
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
}
