#include <windows.h>
#include <atlbase.h>
#include <atlapp.h>
#include "window.h"
#include <shellapi.h>

CAppModule _Module;

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls { sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&controls);
    _Module.Init(nullptr, instance);
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    std::wstring mode = count > 1 ? args[1] : L"";
    std::wstring host = count > 2 ? args[2] : L"";
    LocalFree(args);
    int result = 0;
    if (mode == L"--remote" && host.empty()) {
        MessageBoxW(nullptr, L"Specify a remote hostname.", L"musikcube", MB_ICONERROR);
        result = 1;
    }
    else if (mode.empty() || mode == L"--library" || mode == L"--indexer" || mode == L"--remote") {
        result = RunMainWindow(show, mode == L"--indexer", mode == L"--remote" ? host : L"");
    }
    else {
        result = RunUri(mode);
    }
    _Module.Term();
    CoUninitialize();
    return result;
}
