#include "theme-menu.h"
#include "theme.h"
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <cwctype>

namespace Theme {
    namespace {
        struct MenuEntry {
            HMENU menu;
            UINT position;
            UINT type;
            ULONG_PTR previousData;
            UINT dpi;
            std::wstring label;
            bool separator;
            bool submenu;
        };

        thread_local std::vector<std::unique_ptr<MenuEntry>>* activeEntries = nullptr;

        const MenuEntry* FindEntry(ULONG_PTR data) {
            if (!activeEntries || !data) {
                return nullptr;
            }
            for (const auto& entry : *activeEntries) {
                if (reinterpret_cast<ULONG_PTR>(entry.get()) == data) {
                    return entry.get();
                }
            }
            return nullptr;
        }

        struct MenuSession {
            std::vector<std::unique_ptr<MenuEntry>> entries;
            std::vector<std::unique_ptr<MenuEntry>>* previous = activeEntries;

            MenuSession() { activeEntries = &this->entries; }
            ~MenuSession() {
                for (const auto& entry : this->entries) {
                    MENUITEMINFOW info { sizeof(info) };
                    info.fMask = MIIM_FTYPE | MIIM_DATA;
                    info.fType = entry->type;
                    info.dwItemData = entry->previousData;
                    SetMenuItemInfoW(entry->menu, entry->position, TRUE, &info);
                }
                activeEntries = this->previous;
            }
        };

        void PrepareMenu(HMENU menu, UINT dpi, std::vector<std::unique_ptr<MenuEntry>>& entries) {
            const int count = GetMenuItemCount(menu);
            for (int i = 0; i < count; ++i) {
                MENUITEMINFOW info { sizeof(info) };
                info.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_SUBMENU | MIIM_STRING;
                if (!GetMenuItemInfoW(menu, i, TRUE, &info)) {
                    continue;
                }
                std::wstring text(info.cch + 1, L'\0');
                info.dwTypeData = text.data();
                info.cch = static_cast<UINT>(text.size());
                if (!GetMenuItemInfoW(menu, i, TRUE, &info)) {
                    continue;
                }
                text.resize(wcslen(text.c_str()));
                if (info.hSubMenu) {
                    PrepareMenu(info.hSubMenu, dpi, entries);
                }
                auto entry = std::make_unique<MenuEntry>();
                entry->menu = menu;
                entry->position = static_cast<UINT>(i);
                entry->type = info.fType;
                entry->previousData = info.dwItemData;
                entry->dpi = dpi;
                entry->label = std::move(text);
                entry->separator = (info.fType & MFT_SEPARATOR) != 0;
                entry->submenu = info.hSubMenu != nullptr;
                MENUITEMINFOW update { sizeof(update) };
                update.fMask = MIIM_FTYPE | MIIM_DATA;
                update.fType = info.fType | MFT_OWNERDRAW;
                update.dwItemData = reinterpret_cast<ULONG_PTR>(entry.get());
                entries.push_back(std::move(entry));
                if (!SetMenuItemInfoW(menu, i, TRUE, &update)) {
                    entries.pop_back();
                }
            }
        }

        HFONT MenuFont() {
            NONCLIENTMETRICSW metrics { sizeof(metrics) };
            if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
                return CreateFontIndirectW(&metrics.lfMenuFont);
            }
            return nullptr;
        }
    }

    int TrackMenu(HMENU menu, UINT flags, int x, int y, HWND owner) {
        if (!IsDark()) {
            return TrackPopupMenu(menu, flags, x, y, 0, owner, nullptr);
        }
        MenuSession session;
        PrepareMenu(menu, GetDpiForWindow(owner), session.entries);
        return TrackPopupMenu(menu, flags, x, y, 0, owner, nullptr);
    }

    bool MeasureMenu(MEASUREITEMSTRUCT& item) {
        if (item.CtlType != ODT_MENU || !item.itemData) {
            return false;
        }
        const auto* found = FindEntry(item.itemData);
        if (!found) return false;
        const auto& entry = *found;
        const int dpi = entry.dpi ? entry.dpi : 96;
        if (entry.separator) {
            item.itemWidth = 0;
            item.itemHeight = MulDiv(9, dpi, 96);
            return true;
        }
        HDC dc = GetDC(nullptr);
        HFONT font = MenuFont();
        HGDIOBJ previous = font ? SelectObject(dc, font) : nullptr;
        SIZE size {};
        GetTextExtentPoint32W(dc, entry.label.c_str(), static_cast<int>(entry.label.size()), &size);
        if (previous) SelectObject(dc, previous);
        if (font) DeleteObject(font);
        ReleaseDC(nullptr, dc);
        item.itemWidth = size.cx + MulDiv(62, dpi, 96);
        item.itemHeight = std::max<int>(size.cy + MulDiv(8, dpi, 96), MulDiv(24, dpi, 96));
        return true;
    }

    bool DrawMenu(const DRAWITEMSTRUCT& item) {
        if (item.CtlType != ODT_MENU || !item.itemData) {
            return false;
        }
        const auto* found = FindEntry(item.itemData);
        if (!found) return false;
        const auto& entry = *found;
        const auto& palette = Current();
        const int dpi = entry.dpi ? entry.dpi : 96;
        const bool disabled = (item.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
        const bool selected = (item.itemState & ODS_SELECTED) != 0;
        const int saved = SaveDC(item.hDC);
        HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(item.hDC, selected && !disabled ? palette.hover : palette.panel);
        FillRect(item.hDC, &item.rcItem, brush);
        if (entry.separator) {
            RECT line = item.rcItem;
            line.left += MulDiv(8, dpi, 96);
            line.right -= MulDiv(8, dpi, 96);
            line.top = (line.top + line.bottom) / 2;
            line.bottom = line.top + 1;
            SetDCBrushColor(item.hDC, palette.border);
            FillRect(item.hDC, &line, brush);
            RestoreDC(item.hDC, saved);
            return true;
        }
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, disabled ? palette.mutedForeground : palette.foreground);
        HFONT font = MenuFont();
        if (font) SelectObject(item.hDC, font);
        RECT text = item.rcItem;
        text.left += MulDiv(30, dpi, 96);
        text.right -= MulDiv(20, dpi, 96);
        DrawTextW(item.hDC, entry.label.c_str(), -1, &text,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | ((item.itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
        if (item.itemState & ODS_CHECKED) {
            RECT mark = item.rcItem;
            mark.right = mark.left + MulDiv(26, dpi, 96);
            DrawTextW(item.hDC, L"\u2713", -1, &mark, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        }
        if (entry.submenu) {
            const int center = (item.rcItem.top + item.rcItem.bottom) / 2;
            const int right = item.rcItem.right - MulDiv(10, dpi, 96);
            const int size = std::max(2, MulDiv(3, dpi, 96));
            POINT arrow[] { { right - size, center - size }, { right - size, center + size }, { right, center } };
            SelectObject(item.hDC, GetStockObject(NULL_PEN));
            SetDCBrushColor(item.hDC, palette.foreground);
            SelectObject(item.hDC, brush);
            Polygon(item.hDC, arrow, 3);
        }
        RestoreDC(item.hDC, saved);
        if (font) DeleteObject(font);
        return true;
    }
    bool MenuChar(HMENU menu, wchar_t character, LRESULT& result) {
        if (!activeEntries) return false;
        const auto key = towlower(character);
        int first = -1;
        int next = -1;
        int selected = -1;
        int matches = 0;
        for (int i = 0; i < GetMenuItemCount(menu); ++i) {
            MENUITEMINFOW info { sizeof(info) };
            info.fMask = MIIM_DATA | MIIM_STATE;
            if (!GetMenuItemInfoW(menu, i, TRUE, &info)) continue;
            const auto* entry = FindEntry(info.dwItemData);
            if (!entry || entry->separator || entry->label.empty() || (info.fState & MFS_DISABLED)) continue;
            wchar_t accelerator = entry->label.front();
            auto ampersand = entry->label.find(L'&');
            if (ampersand != std::wstring::npos && ampersand + 1 < entry->label.size() &&
                entry->label[ampersand + 1] != L'&') {
                accelerator = entry->label[ampersand + 1];
            }
            if (info.fState & MFS_HILITE) selected = i;
            if (towlower(accelerator) == key) {
                if (first < 0) first = i;
                if (selected >= 0 && i > selected && next < 0) next = i;
                ++matches;
            }
        }
        if (!matches) return false;
        result = MAKELRESULT(next >= 0 ? next : first, matches == 1 ? MNC_EXECUTE : MNC_SELECT);
        return true;
    }
}
