#include "app/settings/theme-settings.h"
#include "main-window.h"
#include "shared/layout/window-placement.h"
#include "shared/controls/icon-button.h"
#include "shared/controls/sidebar.h"
#include "shared/theme/menu.h"
#include "app/library/summary-bar.h"
#include "shared/drawing/panel.h"
#include "shared/theme/caption-theme.h"
#include "shared/drawing/icon-cache.h"

void MainWindow::SetWindowIcons() {
    const UINT dpi = GetDpiForWindow(m_hWnd);
    SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE), IMAGE_ICON,
                GetSystemMetricsForDpi(SM_CXSMICON, dpi), GetSystemMetricsForDpi(SM_CYSMICON, dpi), LR_SHARED)),
        FALSE);
    SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE), IMAGE_ICON,
                GetSystemMetricsForDpi(SM_CXICON, dpi), GetSystemMetricsForDpi(SM_CYICON, dpi), LR_SHARED)),
        TRUE);
}

void MainWindow::CreateToolbar() {
    SetWindowIcons();
    connectionsButton.Create(m_hWnd, rcDefault, Localize(L"connections").c_str(), ToolbarStyle, 0, IDC_CONNECTIONS);
    settingsButton.Create(m_hWnd, rcDefault, L"Settings", ToolbarStyle, 0, IDC_SETTINGS);
    eqButton.Create(m_hWnd, rcDefault, L"Equalizer", ToolbarStyle, 0, IDC_EQUALIZER);
    visualsButton.Create(m_hWnd, rcDefault, L"Visualizers", ToolbarStyle, 0, IDC_VISUALIZERS);
    libraryChoice.Create(m_hWnd, CWindow::rcDefault, nullptr,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN | TCS_FIXEDWIDTH | TCS_TOOLTIPS, 0, IDC_LIBRARY_CHOICE);

    tabs.Attach(
        libraryChoice,
        [this](int index) {
            if (index >= 0 && static_cast<size_t>(index) < libraryTabs.size() && libraryTabs[index] != LocalLibrary) {
                PostMessage(CloseLibraryTab, libraryTabs[index]);
            }
        },
        [this](int index) {
            SelectLibraryTab(index);
        },
        [this](int from, int to) {
            MoveLibraryTab(from, to);
        },
        [this](int index) {
            if (index >= 0 && static_cast<size_t>(index) < libraryTabs.size() && libraryTabs[index] != LocalLibrary) {
                ShowLibraryTabMenu(libraryTabs[index]);
            }
        });
}

void MainWindow::ApplyTheme() {
    this->ApplyCaptionTheme();
    acrylic.Apply(m_hWnd, AcrylicEnabled());
    for (HWND child : { equalizer, reconnect.m_hWnd, navigation.search.m_hWnd, navigation.playlistEditor }) {
        acrylic.Opaque(child);
    }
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
        acrylic.Opaque(list);
    }

    if (libraryChoice.IsWindow()) {
        tabs.Invalidate();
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
    const bool saved = id == IDM_ACRYLIC ? SetAcrylicEnabled(!AcrylicEnabled())
                                         : SetApplicationTheme(static_cast<wtl::Theme::Mode>(id - IDM_THEME_SYSTEM));
    this->ApplyTheme();

    if (!saved) {
        ::MessageBoxW(this->m_hWnd, Localize(L"theme_save_failed").c_str(), L"musikcube", MB_OK | MB_ICONWARNING);
    }

    return 0;
}

int MainWindow::Scale(int v) const {
    return frameLayout.Pixels(m_hWnd, v);
}

HFONT MainWindow::FontFor(HWND control, bool bold) {
    constexpr int FontSizePoints = 8;
    const auto scale = wtl::DisplayScale::For(control, frameLayout.zoomPercent);
    const int height = scale.FontHeight(FontSizePoints);
    auto& font = fonts[{ height, bold }];

    if (!font) {
        LOGFONTW face {};
        face.lfHeight = height;
        face.lfWeight = bold ? FW_BOLD : FW_NORMAL;
        wcscpy_s(face.lfFaceName, L"Tahoma");
        font.CreateFontIndirect(&face);
    }

    return font;
}

void MainWindow::SetFonts() {
    sourcePane.SetZoom(frameLayout.zoomPercent);
    const HFONT regularFont = FontFor(m_hWnd);
    boldFont = FontFor(m_hWnd, true);

    for (HWND control : { connectionsButton.m_hWnd, settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd,
             libraryChoice.m_hWnd, transport.elapsed.m_hWnd, transport.durationLabel.m_hWnd,
             transport.volumeLabel.m_hWnd, transport.volumePercent.m_hWnd, navigation.sidebar.m_hWnd,
             navigation.search.m_hWnd, trackList.control.m_hWnd, transport.previous.m_hWnd, transport.playPause.m_hWnd,
             transport.stop.m_hWnd, transport.next.m_hWnd, scan.m_hWnd, cancelScan.m_hWnd, transport.shuffle.m_hWnd,
             transport.repeat.m_hWnd, transport.mute.m_hWnd, transport.nowPlaying.m_hWnd, transport.credits.m_hWnd,
             reconnect.m_hWnd, categories.genres.m_hWnd, categories.genreHeading.m_hWnd, equalizerHeading.m_hWnd,
             categories.artists.m_hWnd, categories.albums.m_hWnd, categories.artistHeading.m_hWnd,
             categories.albumHeading.m_hWnd })
    {
        const auto font = FontFor(control);
        if (reinterpret_cast<HFONT>(::SendMessageW(control, WM_GETFONT, 0, 0)) != font) {
            ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        }
    }

    status.SetFont(boldFont);
    tabs.SetMetrics(frameLayout.zoomPercent, TabPaneEdge());
    SizeLibraryTabs();
    connectionMessage.SetFonts(regularFont, Scale(16), Scale(13), Scale(5));

    // The themes include native 16, 20, 24, 28 and 32 px icons. Round the
    // inset when centering so we don't resample the icon to fit the button.
    constexpr int IconSize = 16;
    transport.toolIcons.Resize(frameLayout.Pixels(transport.playPause, IconSize), Scale(IconSize));
    navigation.sidebar.SetItemHeight(0, frameLayout.Pixels(navigation.sidebar, 26));

    if (navigation.playlistEditor) {
        const bool selected = navigation.playlistEditRow == navigation.sidebar.GetCurSel();
        const auto font = FontFor(navigation.sidebar, selected);
        ::SendMessageW(navigation.playlistEditor, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        PositionPlaylistEditor();
    }

    PositionSearch();
}

void MainWindow::Zoom(int delta) {
    constexpr int minZoom = 70;
    constexpr int maxZoom = 180;
    constexpr int defaultZoom = 100;

    const int previous = frameLayout.zoomPercent;
    const int next = delta ? std::clamp(previous + delta, minZoom, maxZoom) : defaultZoom;
    if (next == previous) {
        return;
    }

    frameLayout.zoomPercent = next;
    SetFonts();
    windowZoom.Resize(m_hWnd, previous, next);
    // The client size may stay fixed when maximized or at the screen limits.
    ArrangeChildren();

    for (auto& pane : dock.floating) {
        if (pane) {
            pane->RefreshLayout();
        }
    }
}

LRESULT MainWindow::OnDpi(UINT, WPARAM, LPARAM l, BOOL&) {
    SetWindowIcons();
    SetFonts();
    wtl::ApplyDpiBounds(m_hWnd, l);
    // A DPI change can leave a maximized window at its previous pixel size.
    ArrangeChildren();
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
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

    wtl::DrawIconButton(button, dc, bounds, state, transport.toolIcons.Size(button), toggled);
}

LRESULT MainWindow::OnDrawItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
    auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(value);

    if (wtl::Theme::DrawMenu(*item)) {
        return TRUE;
    }

    if (id == IDC_CONNECTIONS) {
        tabs.DrawAddButton(*item);
        return TRUE;
    }

    if ((id >= IDC_SETTINGS && id <= IDC_VISUALIZERS) || (id >= Previous && id <= Next) || id == Shuffle ||
        id == Repeat || id == Mute)
    {
        wtl::PaintOpaque(item->hwndItem, item->hDC, item->rcItem, [&](HDC dc) {
            this->DrawToolbarButton(item->hwndItem, dc, item->rcItem, item->itemState);
        });

        return TRUE;
    }

    if (id == IDC_READOUT || id == IDC_CREDITS || id == IDC_NOW_PLAYING) {
        transport.DrawTrackInfo(*item, FontFor(item->hwndItem), FontFor(item->hwndItem, true));

        return TRUE;
    }

    if (id == IDC_COVER) {
        wtl::PaintOpaque(item->hwndItem, item->hDC, item->rcItem, [&](HDC dc) {
            cover.Draw(dc, item->rcItem);
        });

        return TRUE;
    }

    if (id == IDC_STATUS) {
        if (connections && !connections->Ready()) {
            connectionMessage.Draw(item->hwndItem, item->hDC, item->rcItem);
            return TRUE;
        }

        wchar_t caption[512] {};
        status.GetWindowText(caption, _countof(caption));
        bool showSpectrum = trackList.window && trackList.window->Result().Size();
        DrawSummaryBar(
            item->hwndItem, item->hDC, item->rcItem, boldFont, caption, showSpectrum ? &transport.spectrum : nullptr);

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

    // Native selection changes can bypass WM_PAINT and write directly to
    // the list box. Route those rows through the same alpha-aware buffer.
    if (wtl::HasBackdrop(item->hwndItem) && !navigation.sidebarPrinting) {
        navigation.sidebar.InvalidateRect(&item->rcItem, FALSE);
        return TRUE;
    }

    const int row = static_cast<int>(item->itemID);
    const bool heading = navigation.IsSidebarHeading(row);
    const wchar_t* kind = L"view-media-playlist";

    if (row == 1) {
        kind = L"view-media-track";
    }
    else if (row == Navigation::NowPlayingRow) {
        kind = L"view-media-queue";
    }
    else if (row == 3) {
        kind = L"edit-find";
    }
    else if (row >= 0 && size_t(row) < navigation.sidebarRows.size() && navigation.sidebarRows[row].source >= 0) {
        const auto& label = navigation.sourceEntries[navigation.sidebarRows[row].source].second;
        kind = label == L"Audio CDs" || label == L"Audio CD" ? L"media-optical-audio" : L"folder";
    }
    else if (int index = navigation.PlaylistIndex(row);
        index >= 0 && navigation.playlists[index].kind == MC_PLAYLIST_SMART)
    {
        kind = L"lightbulb";
    }

    const int size = frameLayout.Pixels(item->hwndItem, 16);

    return wtl::DrawSidebarItem(*item, heading, FontFor(item->hwndItem, true),
        heading ? nullptr : wtl::LoadThemedIcon(kind, size), size, row == navigation.dropPlaylistRow,
        row == navigation.hoverSidebarRow, navigation.CanAddPlaylist(row),
        row == navigation.pressedAddRow && row == navigation.hoverAddRow ? 2
            : row == navigation.hoverAddRow                              ? 1
                                                                         : 0,
        navigation.playlistEditor && row == navigation.playlistEditRow,
        row == 3 && navigation.search.GetWindowTextLength() > 0, !navigation.sidebarPrinting);
}

LRESULT MainWindow::OnBackground(UINT, WPARAM dc, LPARAM, BOOL&) {
    RECT bounds;
    GetClientRect(&bounds);
    const auto& palette = wtl::Theme::Current();
    const auto output = reinterpret_cast<HDC>(dc);
    const int saved = acrylic.Active() ? SaveDC(output) : 0;
    if (saved) {
        Acrylic::ExcludeLayeredChildren(m_hWnd, output);
    }

    wtl::FillPanel(m_hWnd, output, bounds, palette.background);
    bounds.bottom = Scale(FrameLayout::ToolbarHeight);
    wtl::PaintPanel(m_hWnd, output, bounds, [&](HDC buffer) {
        tabs.PaintBackground(buffer, bounds);
    });
    if (saved) {
        RestoreDC(output, saved);
    }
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
