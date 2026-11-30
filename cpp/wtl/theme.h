#pragma once
#include <windows.h>

namespace Theme {
    enum class Mode { System, Light, Dark, GruvboxDarkMedium };

    struct Palette {
        COLORREF background, foreground, panel, surface, surfaceAlt, border, hover;
        COLORREF selection, selectionText, playing, accent, heading, headingText;
        COLORREF control, controlHover, controlPressed, spectrumBackground;
        COLORREF tabStrip, tabSurface, tabEdge, tabHover, tabOutline, tabHighlight;
        COLORREF dropTarget, dropBorder, dockTarget, dockActive, dockHover, dockPressed, playingText, mutedForeground, dockText;
        COLORREF sidebarSelectionBorder, sidebarAddHover, sidebarAddPressed;
        COLORREF categoryHeading, categoryFilterText, checkmark, searchHighlight;
        const wchar_t* iconSuffix;
        const wchar_t* selectedTabIconSuffix;
    };

    void Initialize();
    Mode GetMode();
    void Refresh();
    bool SetMode(Mode mode);
    bool IsDark();
    const Palette& Current();
    COLORREF SearchHighlight();
    void ApplyCaption(HWND window);
    void ApplyNativeControl(HWND control);
    void ApplyNativeControls(HWND parent);
}
