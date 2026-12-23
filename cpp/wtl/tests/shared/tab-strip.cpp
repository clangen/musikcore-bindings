#include "controls/tab-strip.h"
#include <commctrl.h>
#undef NDEBUG
#include <cassert>

int main() {
    INITCOMMONCONTROLSEX controls { sizeof(controls), ICC_TAB_CLASSES };
    assert(InitCommonControlsEx(&controls));

    const auto instance = GetModuleHandleW(nullptr);
    HWND host = CreateWindowW(L"STATIC", nullptr, WS_POPUP, 0, 0, 600, 60, nullptr, nullptr, instance, nullptr);
    HWND tabs = CreateWindowW(
        WC_TABCONTROLW, nullptr, WS_CHILD | TCS_FIXEDWIDTH, 0, 0, 600, 60, host, nullptr, instance, nullptr);
    assert(host && tabs);

    // Use the native rectangles so the test follows the current Windows metrics.
    wtl::TabStrip strip;
    std::vector<int> closed;
    int selected = -1;
    int menu = -1;
    strip.Attach(
        tabs,
        [&](int index) {
            closed.push_back(index);
        },
        [&](int index) {
            selected = index;
        },
        {},
        [&](int index) {
            menu = index;
        });
    TabCtrl_SetItemSize(tabs, 120, 28);
    strip.SetItems({ { L"Pinned" }, { L"Active", L"", true }, { L"Offline", L"", true, true } }, 1);
    RECT first {};
    assert(TabCtrl_GetItemRect(tabs, 0, &first));
    strip.SetMetrics(100, first.bottom - 1);

    auto send = [&](UINT message, int index) {
        RECT bounds {};
        assert(TabCtrl_GetItemRect(tabs, index, &bounds));
        const auto point = MAKELPARAM((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
        SendMessageW(tabs, message, message == WM_MBUTTONDOWN ? MK_MBUTTON : 0, point);
    };

    // Opening the menu on an offline tab must not select it or start a retry.
    send(WM_RBUTTONDOWN, 2);
    send(WM_RBUTTONUP, 2);
    assert(menu == 2 && selected == -1 && TabCtrl_GetCurSel(tabs) == 1 && closed.empty());

    // A close request needs a matching press and release on a closable tab.
    send(WM_MBUTTONDOWN, 0);
    send(WM_MBUTTONUP, 0);
    send(WM_MBUTTONDOWN, 2);
    send(WM_MBUTTONUP, 1);
    send(WM_MBUTTONDOWN, 2);
    SendMessageW(tabs, WM_CANCELMODE, 0, 0);
    send(WM_MBUTTONUP, 2);
    assert(closed.empty());

    // The owner decides whether to accept the request. A background tab
    // must stay in the background while its confirmation is open.
    send(WM_MBUTTONDOWN, 2);
    assert(closed.empty());
    send(WM_MBUTTONUP, 2);
    assert(closed.size() == 1 && closed.back() == 2);
    assert(selected == -1 && TabCtrl_GetCurSel(tabs) == 1);

    send(WM_MBUTTONDOWN, 1);
    send(WM_MBUTTONUP, 1);
    assert(closed.size() == 2 && closed.back() == 1);
    assert(GetCapture() != tabs);
    DestroyWindow(host);
}
