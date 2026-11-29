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
    };

    void Initialize();
    Mode GetMode();
    void Refresh();
    void SetMode(Mode mode);
    bool IsDark();
    const Palette& Current();
    void ApplyCaption(HWND window);
}
