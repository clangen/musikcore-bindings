#include "theme/menu.h"
#include "theme/theme.h"
#undef NDEBUG
#include <cassert>

namespace {
    bool checked = false;

    void CheckArrows(HWND popup) {
        // Capture the same client bitmap Windows uses for menu animations.
        // Reading the screen after a hover would hide a bad opening frame.
        RECT client {};
        GetClientRect(popup, &client);
        HDC target = GetDC(popup);
        HDC dc = CreateCompatibleDC(target);
        HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
        auto previous = SelectObject(dc, bitmap);
        SendMessageW(popup, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);

        const auto& palette = wtl::Theme::Current();
        const int gutter = MulDiv(20, GetDpiForWindow(popup), USER_DEFAULT_SCREEN_DPI);
        for (int row = 0; row < 2; ++row) {
            const COLORREF expected = row ? palette.mutedForeground : palette.foreground;
            bool found = false;
            for (int y = row * client.bottom / 2; y < (row + 1) * client.bottom / 2; ++y) {
                for (int x = client.right - gutter; x < client.right; ++x) {
                    found |= GetPixel(dc, x, y) == expected;
                }
            }
            assert(found);
        }

        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(popup, target);
    }

    LRESULT CALLBACK Owner(HWND window, UINT message, WPARAM w, LPARAM l) {
        if (message == WM_MEASUREITEM) {
            return wtl::Theme::MeasureMenu(*reinterpret_cast<MEASUREITEMSTRUCT*>(l));
        }
        if (message == WM_DRAWITEM) {
            return wtl::Theme::DrawMenu(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        }
        if (message == WM_ENTERIDLE && w == MSGF_MENU) {
            CheckArrows(reinterpret_cast<HWND>(l));
            checked = true;
            EndMenu();
            return 0;
        }
        if (message == WM_TIMER) {
            EndMenu();
            return 0;
        }
        return DefWindowProcW(window, message, w, l);
    }
}

int main() {
    wtl::Theme::Initialize(wtl::Theme::Mode::Dark);
    WNDCLASSW type {};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = Owner;
    type.lpszClassName = L"WtlMenuTest";
    assert(RegisterClassW(&type));
    HWND owner =
        CreateWindowW(type.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, type.hInstance, nullptr);
    assert(owner);
    HMENU menu = CreatePopupMenu();
    for (UINT flags : { MF_ENABLED, MF_GRAYED }) {
        HMENU submenu = CreatePopupMenu();
        assert(AppendMenuW(submenu, MF_STRING, 1, L"Item"));
        assert(AppendMenuW(menu, MF_POPUP | flags, reinterpret_cast<UINT_PTR>(submenu), L"Submenu"));
    }
    assert(SetTimer(owner, 1, 3000, nullptr));
    wtl::Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_NOANIMATION, 0, 0, owner);
    KillTimer(owner, 1);
    DestroyMenu(menu);
    DestroyWindow(owner);
    assert(checked);
}
