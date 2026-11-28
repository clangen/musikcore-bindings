#pragma once

#include <windows.h>

// Hosts the source controls so docking moves and clips them as one pane.
class SourcePane {
public:
    HWND Create(HWND owner);
    void SetControls(HWND library, HWND sidebar, HWND settings, HWND equalizer, HWND visualizers);
    void SetZoom(int percent);
    HWND Window() const { return window; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w, LPARAM l);
    void Layout();

    HWND window = nullptr, owner = nullptr;
    HWND library = nullptr, sidebar = nullptr, settings = nullptr, equalizer = nullptr, visualizers = nullptr;
    int zoom = 100;
};
