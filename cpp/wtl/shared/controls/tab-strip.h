#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace wtl {
    // Keep the strip alive for the lifetime of its tab control.
    class TabStrip {
    public:
        void Attach(HWND tabs, std::vector<std::wstring> icons);
        void SetMetrics(int zoomPercent, int paneEdge);

    private:
        static LRESULT CALLBACK Input(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data);
        std::vector<std::wstring> icons;
        int zoomPercent = 100;
        int paneEdge = 0;
    };
}
