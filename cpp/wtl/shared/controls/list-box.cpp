#include "list-box.h"
#include "drawing/panel.h"
#include "theme/theme.h"
#include <commctrl.h>
#include <algorithm>

namespace wtl {
    namespace {
        enum DrawState : DWORD_PTR { Idle, Sizing, Painting };

        LRESULT CALLBACK Input(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

        // Owner-drawn list boxes can send WM_DRAWITEM directly during selection
        // and resize. Only intercept messages originating from decorated lists.
        LRESULT CALLBACK ParentInput(HWND parent, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
            if (message == WM_NCDESTROY) {
                RemoveWindowSubclass(parent, ParentInput, id);
            }
            if (message != WM_DRAWITEM) {
                return DefSubclassProc(parent, message, w, l);
            }
            const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
            DWORD_PTR state = Idle;
            if (item.CtlType != ODT_LISTBOX || !GetWindowSubclass(item.hwndItem, Input, 1, &state) || state == Painting)
            {
                return DefSubclassProc(parent, message, w, l);
            }
            if (state == Sizing) {
                return TRUE;
            }
            if (HasBackdrop(item.hwndItem)) {
                // Alpha belongs to the whole panel. Repaint the affected row
                // through WM_PAINT instead of drawing directly to its screen DC.
                InvalidateRect(item.hwndItem, &item.rcItem, FALSE);
                return TRUE;
            }
            LRESULT result = TRUE;
            PaintBuffered(item.hDC, item.rcItem, [&](HDC dc) {
                auto row = item;
                row.hDC = dc;
                result = DefSubclassProc(parent, message, w, reinterpret_cast<LPARAM>(&row));
            });
            return result;
        }

        LRESULT CALLBACK Input(HWND list, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR state) {
            if (message == WM_NCDESTROY) {
                RemoveWindowSubclass(list, Input, id);
            }
            if (message == WM_SIZE) {
                SetWindowSubclass(list, Input, id, Sizing);
                const auto result = DefSubclassProc(list, message, w, l);
                SetWindowSubclass(list, Input, id, state);
                InvalidateRect(list, nullptr, FALSE);
                return result;
            }
            if (message == WM_ERASEBKGND) {
                if (state == Idle && !HasBackdrop(list)) {
                    // Erase only the unused area below the last item. The
                    // row backgrounds are already covered by the owner.
                    RECT area {}, last {};
                    GetClientRect(list, &area);
                    const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
                    if (count > 0 &&
                        SendMessageW(list, LB_GETITEMRECT, count - 1, reinterpret_cast<LPARAM>(&last)) != LB_ERR)
                    {
                        area.top = std::clamp<LONG>(last.bottom, 0, area.bottom);
                    }
                    FillPanel(list, reinterpret_cast<HDC>(w), area, Theme::Current().background);
                }
                return 1;
            }
            if ((message == WM_PAINT || message == WM_PRINTCLIENT) && state != Painting) {
                PAINTSTRUCT paint {};
                HDC output = message == WM_PAINT ? BeginPaint(list, &paint) : reinterpret_cast<HDC>(w);
                RECT bounds {};
                GetClientRect(list, &bounds);
                PaintPanel(list, output, bounds, [&](HDC dc) {
                    FillPanel(list, dc, bounds, Theme::Current().background);
                    SetWindowSubclass(list, Input, id, Painting);
                    DefSubclassProc(list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                    SetWindowSubclass(list, Input, id, state);
                });
                if (message == WM_PAINT) {
                    EndPaint(list, &paint);
                }
                return 0;
            }
            return DefSubclassProc(list, message, w, l);
        }
    }

    bool ListBox::Attach(HWND list) {
        wchar_t name[32] {};
        if (!GetClassNameW(list, name, 32) || lstrcmpiW(name, L"ListBox") ||
            !(GetWindowLongPtrW(list, GWL_STYLE) & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)))
        {
            return false;
        }

        return SetWindowSubclass(GetParent(list), ParentInput, 1, 0) && SetWindowSubclass(list, Input, 1, Idle);
    }
}
