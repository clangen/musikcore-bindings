#include "activity-log.h"
#include "list-position.h"
#include "theme/theme.h"
#include "layout/window-placement.h"
#include <algorithm>
#include <vector>
#include <windowsx.h>

namespace wtl {
    void ActivityLog::ApplyTheme() {
        if (!this->m_hWnd) {
            return;
        }

        Theme::ApplyCaption(this->m_hWnd);
        Theme::ApplyNativeControl(this->view);
        const auto& palette = Theme::Current();
        view.SetBkColor(palette.surface);
        view.SetTextBkColor(palette.surface);
        view.SetTextColor(palette.foreground);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    void ActivityLog::Append(const std::wstring& message) {
        SYSTEMTIME now {};
        GetLocalTime(&now);
        wchar_t time[16] {};
        swprintf_s(time, L"[%02u:%02u:%02u]", now.wHour, now.wMinute, now.wSecond);
        entries.push_back({ time, message.substr(0, 4096) });
        characters += entries.back().Size();

        // Evict a batch at a time so a full log doesn't renumber every row on every append.
        int removed = 0;
        constexpr size_t capacity = 65536;
        if (characters > capacity) {
            while (characters > capacity - 8192) {
                characters -= entries.front().Size();
                entries.pop_front();
                ++removed;
            }
        }

        if (!m_hWnd || !IsWindowVisible()) {
            return;
        }

        const auto position = ListPosition::Capture(view);
        const bool follow = position.top + view.GetCountPerPage() >= view.GetItemCount();
        const auto count = static_cast<int>(entries.size());
        if (removed) {
            // The control stores selection by index. Keep it attached to the same messages.
            std::vector<int> selection;
            for (int row = removed - 1; (row = view.GetNextItem(row, LVNI_SELECTED)) >= 0;) {
                selection.push_back(row - removed);
            }
            const int focus = view.GetNextItem(-1, LVNI_FOCUSED) - removed;
            const int anchor = view.GetSelectionMark() - removed;
            view.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            view.SetItemCountEx(count, LVSICF_NOSCROLL);
            for (int row : selection) {
                view.SetItemState(row, LVIS_SELECTED, LVIS_SELECTED);
            }
            if (focus >= 0) {
                view.SetItemState(focus, LVIS_FOCUSED, LVIS_FOCUSED);
            }
            view.SetSelectionMark(std::max(-1, anchor));
            if (!follow) {
                ListPosition { position.top - removed, position.left }.Restore(view);
            }
        }
        else {
            view.SetItemCountEx(count, LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
        }
        FitColumns();
        if (follow) {
            view.EnsureVisible(count - 1, FALSE);
        }
    }

    void ActivityLog::Open(HWND owner, const wchar_t* title, Actions labels) {
        actions = std::move(labels);
        if (!m_hWnd) {
            RECT bounds {};
            ::GetWindowRect(owner, &bounds);
            bounds.right = bounds.left + 1;
            bounds.bottom = bounds.top + 1;
            if (!Create(owner, bounds, title, WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW)) {
                return;
            }

            SizeInitialWindow(m_hWnd, { 600, 280 });
            CenterWindowInWorkArea(this->m_hWnd, owner);
        }

        const bool opening = !IsWindowVisible();
        if (opening) {
            view.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            view.SetItemCountEx(static_cast<int>(entries.size()), 0);
        }
        ApplyTheme();
        ShowWindow(SW_SHOWNORMAL);
        FitColumns();
        if (opening && !entries.empty()) {
            view.EnsureVisible(view.GetItemCount() - 1, FALSE);
        }
        SetForegroundWindow(m_hWnd);
        view.SetFocus();
    }

    LRESULT ActivityLog::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
        if (!view.Create(m_hWnd, rcDefault, nullptr,
                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, 0, ListId))
        {
            return -1;
        }
        view.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        view.InsertColumn(0, L"", LVCFMT_LEFT, 0);
        view.InsertColumn(1, L"", LVCFMT_LEFT, 0);
        UpdateFont();
        return 0;
    }

    void ActivityLog::FitColumns() {
        RECT bounds {};
        view.GetClientRect(&bounds);
        const int width = std::max(0, static_cast<int>(bounds.right) - view.GetColumnWidth(0));
        if (width != view.GetColumnWidth(1)) {
            view.SetColumnWidth(1, width);
        }
    }

    void ActivityLog::UpdateFont() {
        NONCLIENTMETRICSW metrics { sizeof(metrics) };
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(m_hWnd)))
        {
            if (auto next = CreateFontIndirectW(&metrics.lfMessageFont)) {
                view.SetFont(next);
                if (font) {
                    font.DeleteObject();
                }
                font.Attach(next);
                const int padding = MulDiv(24, GetDpiForWindow(m_hWnd), 96);
                view.SetColumnWidth(0, view.GetStringWidth(L"[88:88:88]") + padding);
                FitColumns();
            }
        }
    }

    LRESULT ActivityLog::OnDpi(UINT, WPARAM, LPARAM l, BOOL&) {
        UpdateFont();
        ApplyDpiBounds(m_hWnd, l);
        return 0;
    }

    LRESULT ActivityLog::OnSize(UINT, WPARAM, LPARAM size, BOOL&) {
        view.MoveWindow(0, 0, LOWORD(size), HIWORD(size));
        FitColumns();
        return 0;
    }

    LRESULT ActivityLog::OnClose(UINT, WPARAM, LPARAM, BOOL&) {
        ShowWindow(SW_HIDE);
        return 0;
    }

    LRESULT ActivityLog::OnFocus(UINT, WPARAM, LPARAM, BOOL&) {
        view.SetFocus();
        return 0;
    }

    LRESULT ActivityLog::OnDisplayInfo(int, LPNMHDR header, BOOL&) {
        auto& item = reinterpret_cast<NMLVDISPINFOW*>(header)->item;
        if ((item.mask & LVIF_TEXT) && item.pszText && item.cchTextMax > 0) {
            item.pszText[0] = L'\0';
            if (static_cast<size_t>(item.iItem) < entries.size()) {
                const auto& entry = entries[item.iItem];
                const auto& text = item.iSubItem == 0 ? entry.time : entry.message;
                wcsncpy_s(item.pszText, item.cchTextMax, text.c_str(), _TRUNCATE);
                // Keep each entry on one line. Copy preserves the original message.
                for (auto* p = item.pszText; *p; ++p) {
                    if (*p == L'\r' || *p == L'\n') {
                        *p = L' ';
                    }
                }
            }
        }
        return 0;
    }

    void ActivityLog::CopySelection() {
        std::wstring text;
        for (int row = -1; (row = view.GetNextItem(row, LVNI_SELECTED)) >= 0;) {
            const auto& entry = entries[row];
            text += entry.time + L" " + entry.message + L"\r\n";
        }
        if (text.empty()) {
            return;
        }
        const auto bytes = (text.size() + 1) * sizeof(wchar_t);
        auto data = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!data) {
            return;
        }
        if (auto buffer = GlobalLock(data)) {
            memcpy(buffer, text.c_str(), bytes);
            GlobalUnlock(data);
            if (::OpenClipboard(m_hWnd)) {
                if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data)) {
                    data = nullptr;
                }
                CloseClipboard();
            }
        }
        if (data) {
            GlobalFree(data);
        }
    }

    LRESULT ActivityLog::OnKeyDown(int, LPNMHDR header, BOOL&) {
        const auto key = reinterpret_cast<NMLVKEYDOWN*>(header)->wVKey;
        if (GetKeyState(VK_CONTROL) < 0) {
            if (key == 'A') {
                view.SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
            }
            else if (key == 'C' || key == VK_INSERT) {
                CopySelection();
            }
        }
        return 0;
    }

    LRESULT ActivityLog::OnContextMenu(UINT, WPARAM, LPARAM coordinates, BOOL&) {
        POINT point { GET_X_LPARAM(coordinates), GET_Y_LPARAM(coordinates) };
        if (point.x == -1 && point.y == -1) {
            RECT row {};
            view.GetItemRect(view.GetNextItem(-1, LVNI_FOCUSED), &row, LVIR_BOUNDS);
            point = { row.left, row.bottom };
            view.ClientToScreen(&point);
        }
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, view.GetSelectedCount() ? MF_STRING : MF_GRAYED, 1, (actions.copy + L"\tCtrl+C").c_str());
        AppendMenuW(menu, entries.empty() ? MF_GRAYED : MF_STRING, 2, (actions.selectAll + L"\tCtrl+A").c_str());
        const auto command =
            TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, m_hWnd, nullptr);
        DestroyMenu(menu);
        if (command == 1) {
            CopySelection();
        }
        else if (command == 2) {
            view.SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
        }
        return 0;
    }
}
