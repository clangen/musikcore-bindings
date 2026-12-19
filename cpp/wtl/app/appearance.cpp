#include "app/settings/theme-settings.h"
#include "main-window.h"
#include "shared/controls/icon-button.h"
#include "shared/controls/sidebar.h"
#include "shared/theme/menu.h"
#include "app/library/summary-bar.h"
#include "shared/drawing/buffered-paint.h"
#include "shared/theme/caption-theme.h"
#include "shared/drawing/icon-cache.h"

void MainWindow::CreateToolbar() {
    SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE), IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED)),
        FALSE);
    SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE), IMAGE_ICON,
                GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED)),
        TRUE);
    settingsButton.Create(m_hWnd, rcDefault, L"Settings", ToolbarStyle, 0, IDC_SETTINGS);
    eqButton.Create(m_hWnd, rcDefault, L"Equalizer", ToolbarStyle, 0, IDC_EQUALIZER);
    visualsButton.Create(m_hWnd, rcDefault, L"Visualizers", ToolbarStyle, 0, IDC_VISUALIZERS);
    libraryChoice.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_FIXEDWIDTH, 0,
        IDC_LIBRARY_CHOICE);
    tabs.Attach(libraryChoice, { L"computer", L"network-server" });
    libraryChoice.InsertItem(0, Localize(L"local").c_str());
    libraryChoice.InsertItem(1, Localize(L"remote").c_str());
    UpdateLibraryToggle();
}

void MainWindow::ApplyTheme() {
    this->ApplyCaptionTheme();
    const auto& palette = wtl::Theme::Current();
    wtl::Theme::ApplyNativeControls(this->m_hWnd);

    for (HWND list :
        { categories.genres.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd, trackList.control.m_hWnd })
    {
        if (!::IsWindow(list)) {
            continue;
        }

        ListView_SetBkColor(list, palette.surface);
        ListView_SetTextBkColor(list, palette.surface);
        ListView_SetTextColor(list, palette.foreground);
    }

    if (libraryChoice.IsWindow()) {
        transport.toolIcons.Refresh();
    }

    if (::IsWindow(equalizer)) {
        wtl::Theme::ApplyCaption(equalizer);
    }

    session.activityLog.ApplyTheme();

    for (auto& pane : dock.floating) {
        if (pane && ::IsWindow(pane->window)) {
            wtl::Theme::ApplyCaption(pane->window);
            wtl::Theme::ApplyNativeControls(pane->window);
            ::RedrawWindow(pane->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        }
    }

    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

LRESULT MainWindow::OnTheme(UINT, WPARAM, LPARAM, BOOL& handled) {
    wtl::Theme::Refresh();
    this->ApplyTheme();
    handled = FALSE;
    return 0;
}

LRESULT MainWindow::OnAppearance(WORD, WORD id, HWND, BOOL&) {
    const bool saved = SetApplicationTheme(static_cast<wtl::Theme::Mode>(id - IDM_THEME_SYSTEM));
    this->ApplyTheme();

    if (!saved) {
        ::MessageBoxW(this->m_hWnd, Localize(L"theme_save_failed").c_str(), L"musikcube", MB_OK | MB_ICONWARNING);
    }

    return 0;
}

int MainWindow::Scale(int v) const {
    return frameLayout.Pixels(m_hWnd, v);
}

void MainWindow::SetFonts() {
    sourcePane.SetZoom(frameLayout.zoomPercent);
    LOGFONTW face {};
    constexpr int fontSizePoints = 8;
    constexpr int pointsPerInch = 72;
    face.lfHeight = -MulDiv(fontSizePoints, GetDpiForWindow(m_hWnd) * frameLayout.zoomPercent, pointsPerInch * 100);
    wcscpy_s(face.lfFaceName, L"Tahoma");
    HFONT oldRegular = regularFont, oldBold = boldFont;
    regularFont = CreateFontIndirectW(&face);
    face.lfWeight = FW_BOLD;
    boldFont = CreateFontIndirectW(&face);

    for (HWND control :
        { settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd, libraryChoice.m_hWnd, transport.elapsed.m_hWnd,
            transport.durationLabel.m_hWnd, transport.volumeLabel.m_hWnd, transport.volumePercent.m_hWnd,
            navigation.sidebar.m_hWnd, navigation.search.m_hWnd, trackList.control.m_hWnd, transport.previous.m_hWnd,
            transport.playPause.m_hWnd, transport.stop.m_hWnd, transport.next.m_hWnd, folders.m_hWnd, scan.m_hWnd,
            cancelScan.m_hWnd, transport.shuffle.m_hWnd, transport.repeat.m_hWnd, transport.mute.m_hWnd,
            transport.nowPlaying.m_hWnd, transport.credits.m_hWnd, status.m_hWnd, categories.artists.m_hWnd,
            categories.albums.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
    {
        ::SendMessage(control, WM_SETFONT, (WPARAM) regularFont, TRUE);
    }

    status.SetFont(boldFont);
    categories.genres.SetFont(regularFont);
    categories.genreHeading.SetFont(regularFont);
    equalizerHeading.SetFont(regularFont);
    tabs.SetMetrics(frameLayout.zoomPercent, TabPaneEdge());
    TabCtrl_SetItemSize(libraryChoice, Scale(88), Scale(27));
    transport.toolIcons.Resize(Scale(16));
    navigation.sidebar.SetItemHeight(0, Scale(26));

    if (oldRegular) {
        DeleteObject(oldRegular);
    }

    if (oldBold) {
        DeleteObject(oldBold);
    }
}

void MainWindow::Zoom(int delta) {
    constexpr int minZoom = 70;
    constexpr int maxZoom = 180;
    constexpr int defaultZoom = 100;

    frameLayout.zoomPercent = delta ? std::clamp(frameLayout.zoomPercent + delta, minZoom, maxZoom) : defaultZoom;
    SetFonts();
    RECT rc;
    GetClientRect(&rc);
    SendMessage(WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
}

LRESULT MainWindow::OnDpi(UINT, WPARAM, LPARAM l, BOOL&) {
    SetFonts();
    RECT* r = (RECT*) l;
    SetWindowPos(nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
}

int MainWindow::TabPaneEdge() const {
    return Scale(FrameLayout::ToolbarHeight) - Scale(4);
}

LRESULT MainWindow::OnMenuChar(UINT, WPARAM key, LPARAM menu, BOOL& handled) {
    LRESULT result = 0;

    if (wtl::Theme::MenuChar(reinterpret_cast<HMENU>(menu), LOWORD(key), result)) {
        return result;
    }

    handled = FALSE;
    return 0;
}

LRESULT MainWindow::OnMeasureItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
    if (wtl::Theme::MeasureMenu(*reinterpret_cast<MEASUREITEMSTRUCT*>(value))) {
        return TRUE;
    }

    if (id != Sidebar) {
        handled = FALSE;
        return 0;
    }

    reinterpret_cast<MEASUREITEMSTRUCT*>(value)->itemHeight = Scale(26);

    return TRUE;
}

void MainWindow::DrawToolbarButton(HWND button, HDC dc, const RECT& bounds, UINT state) {
    const auto id = ::GetDlgCtrlID(button);
    const bool toggled = (id == Shuffle && transport.shuffleActive) || (id == Repeat && transport.repeatActive) ||
        (id == Mute && transport.muteActive);

    int size = Scale(16);

    if (id == Folders || id == IDC_SETTINGS || id == IDC_EQUALIZER) {
        size += (bounds.right - bounds.left - size) & 1;
    }

    wtl::DrawIconButton(button, dc, bounds, state, size, toggled);
}

LRESULT MainWindow::OnDrawItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
    auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(value);

    if (wtl::Theme::DrawMenu(*item)) {
        return TRUE;
    }

    if (id == Folders || (id >= IDC_SETTINGS && id <= IDC_VISUALIZERS) || (id >= Previous && id <= Next) ||
        id == Shuffle || id == Repeat || id == Mute)
    {
        this->DrawToolbarButton(item->hwndItem, item->hDC, item->rcItem, item->itemState);

        return TRUE;
    }

    if (id == IDC_CREDITS || item->hwndItem == transport.nowPlaying.m_hWnd) {
        transport.DrawTrackInfo(*item, this->regularFont, this->boldFont);

        return TRUE;
    }

    if (id == IDC_COVER) {
        wtl::PaintBuffered(item->hDC, item->rcItem, [&](HDC dc) {
            cover.Draw(dc, item->rcItem);
        });

        return TRUE;
    }

    if (id == IDC_STATUS) {
        wchar_t caption[512] {};
        status.GetWindowText(caption, _countof(caption));
        bool showSpectrum = trackList.window && trackList.window->Result().Size();
        DrawSummaryBar(item->hDC, item->rcItem, boldFont, caption, showSpectrum ? &transport.spectrum : nullptr);

        return TRUE;
    }

    if (id != Sidebar) {
        handled = FALSE;
        return 0;
    }

    // Native size handling can draw rows before their siblings have finished moving.
    if (navigation.sidebarSizing && !navigation.sidebarPrinting) {
        return TRUE;
    }

    const int row = static_cast<int>(item->itemID);
    const bool heading = navigation.IsSidebarHeading(row);
    const wchar_t* kind = L"view-media-playlist";

    if (row == 1) {
        kind = L"view-media-track";
    }
    else if (row == 2) {
        kind = L"view-media-queue";
    }
    else if (row == 3) {
        kind = L"edit-find";
    }
    else if (row >= 0 && size_t(row) < navigation.sidebarRows.size() && navigation.sidebarRows[row].source >= 0) {
        const auto& label = navigation.sourceEntries[navigation.sidebarRows[row].source].second;
        kind = label == L"Audio CDs" || label == L"Audio CD" ? L"media-optical-audio" : L"folder";
    }

    const int size = Scale(16);

    return wtl::DrawSidebarItem(*item, heading, boldFont, heading ? nullptr : wtl::LoadThemedIcon(kind, size), size,
        row == navigation.dropPlaylistRow, row == navigation.hoverSidebarRow, navigation.CanAddPlaylist(row),
        row == navigation.pressedAddRow && row == navigation.hoverAddRow ? 2
            : row == navigation.hoverAddRow                              ? 1
                                                                         : 0,
        navigation.playlistEditor && row == navigation.playlistEditRow,
        row == 3 && navigation.search.GetWindowTextLength() > 0, !navigation.sidebarPrinting);
}

LRESULT MainWindow::OnBackground(UINT, WPARAM dc, LPARAM, BOOL&) {
    RECT bounds;
    GetClientRect(&bounds);
    SetDCBrushColor((HDC) dc, wtl::Theme::Current().background);
    FillRect((HDC) dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));

    return TRUE;
}

LRESULT MainWindow::OnStaticColor(UINT, WPARAM dc, LPARAM control, BOOL&) {
    if ((HWND) control == dock.dragLabel.m_hWnd) {
        SetTextColor((HDC) dc, wtl::Theme::Current().dockText);
        SetBkColor((HDC) dc, wtl::Theme::Current().dockActive);
        SetDCBrushColor((HDC) dc, wtl::Theme::Current().dockActive);

        return (LRESULT) GetStockObject(DC_BRUSH);
    }

    for (int i = 0; i < _countof(dock.targets); ++i) {
        if ((HWND) control == dock.targets[i].m_hWnd) {
            bool selected = dock.categoryDrag >= 0
                ? dock.edgeHover && static_cast<int>(*dock.edgeHover) == i % DockController::EdgeCount &&
                    dock.rootHover == (i >= DockController::EdgeCount)
                : i < 2 && dock.hover && *dock.hover == (dock.activePane == DockPane::Playback ? i == 0 : i == 1);
            SetTextColor((HDC) dc, wtl::Theme::Current().dockText);
            SetBkColor((HDC) dc, selected ? wtl::Theme::Current().dockActive : wtl::Theme::Current().dockTarget);
            SetDCBrushColor((HDC) dc, selected ? wtl::Theme::Current().dockActive : wtl::Theme::Current().dockTarget);

            return (LRESULT) GetStockObject(DC_BRUSH);
        }
    }

    HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };

    if (dock.categoryDrag >= 0 && dock.categoryHover >= 0 && dock.categoryHover != dock.categoryDrag &&
        (HWND) control == headings[dock.categoryHover])
    {
        SetTextColor((HDC) dc, wtl::Theme::Current().dockText);
        SetBkColor((HDC) dc, wtl::Theme::Current().dockActive);
        SetDCBrushColor((HDC) dc, wtl::Theme::Current().dockActive);

        return (LRESULT) GetStockObject(DC_BRUSH);
    }

    bool caption = (HWND) control == categories.artistHeading || (HWND) control == categories.albumHeading ||
        (HWND) control == categories.genreHeading || (HWND) control == equalizerHeading;
    auto color = caption ? wtl::Theme::Current().heading : wtl::Theme::Current().background;
    SetTextColor((HDC) dc, caption ? wtl::Theme::Current().headingText : wtl::Theme::Current().foreground);
    SetBkColor((HDC) dc, color);
    SetDCBrushColor((HDC) dc, color);

    return (LRESULT) GetStockObject(DC_BRUSH);
}
