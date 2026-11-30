#pragma once
#include <windows.h>
#include <filesystem>
#include <string>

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
        std::filesystem::path icons;
        std::wstring selectedTabIconSuffix;
    };

    void Initialize();
    Mode GetMode();
    void Refresh();
    bool SetMode(Mode mode);
    bool IsDark();
    const Palette& Current();
    COLORREF SearchHighlight();
    const std::filesystem::path& FallbackIcons();
    void ApplyCaption(HWND window);
    void ApplyNativeControl(HWND control);
    void ApplyNativeControls(HWND parent);
}
