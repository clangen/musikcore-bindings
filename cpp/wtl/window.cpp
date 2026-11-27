#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <atlbase.h>
#include <atlapp.h>
#include <atlwin.h>
#include <atlctrls.h>
#include <musikcore/musikcore.hpp>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

extern CAppModule _Module;
namespace api = musik::core::api;

#include "text.h"
#include "sidebar.h"
#include "button-icons.h"
#include "activity-log.h"
#include "result-summary.h"
#include "summary-bar.h"
#include "spectrum.h"
#include "category-browser.h"
#include "playback-panel.h"
#include "track-list.h"
#include "frame-layout.h"
#include "track-sort.h"
#include "transport-bar.h"
#include "dialogs.h"
#include "resources.h"
#include "server.h"
#include "artwork.h"
#include <shlwapi.h>
#include <uxtheme.h>
#include <vsstyle.h>

class MainWindow : public CWindowImpl<MainWindow> {
public:
    DECLARE_WND_CLASS(L"MusikcubeWtl")
    enum {
        Search = 100,
        Tracks,
        Sidebar,
        Previous,
        PlayPause,
        Stop,
        Next,
        Folders,
        Scan,
        CancelScan,
        Shuffle,
        Repeat,
        Mute,
        Position,
        Volume,
        Artists,
        Albums,
        Sources,
        Genres,
        Wake = WM_APP + 1,
        LoadVisible,
        LoadCategoryPages
    };

    // clang-format off
    BEGIN_MSG_MAP(MainWindow)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        COMMAND_ID_HANDLER(2422, OnLog)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, OnMinimum)
        MESSAGE_HANDLER(WM_DPICHANGED, OnDpi)
        MESSAGE_HANDLER(WM_SETTINGCHANGE, OnTheme)
        MESSAGE_HANDLER(WM_THEMECHANGED, OnTheme)
        MESSAGE_HANDLER(WM_ENTERSIZEMOVE, OnResizeStart)
        MESSAGE_HANDLER(WM_EXITSIZEMOVE, OnResizeEnd)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnSplitter)
        MESSAGE_HANDLER(WM_SETCURSOR, OnDividerCursor)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMove)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnRelease)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnLostCapture)
        NOTIFY_HANDLER(Tracks, LVN_BEGINDRAG, OnTrackDrag)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_HSCROLL, OnScroll)
        MESSAGE_HANDLER(WM_VSCROLL, OnScroll)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
        MESSAGE_HANDLER(WM_MEASUREITEM, OnMeasureItem)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnBackground)
        MESSAGE_HANDLER(WM_CTLCOLORLISTBOX, OnStaticColor)
        MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnStaticColor)
        MESSAGE_HANDLER(Artwork::Ready, OnCoverReady)
        MESSAGE_HANDLER(Wake, OnWake)
        MESSAGE_HANDLER(LoadVisible, OnLoadVisible)
        MESSAGE_HANDLER(LoadCategoryPages, OnLoadCategoryPages)
        COMMAND_RANGE_HANDLER(2600,2601, OnLibraryChoice)
        COMMAND_HANDLER(Search, EN_CHANGE, OnSearchChanged)
        COMMAND_HANDLER(Sidebar, LBN_SELCHANGE, OnSidebar)
        COMMAND_RANGE_HANDLER(2250,2251, OnCollection)
        COMMAND_RANGE_HANDLER(2620,2622, OnTools)
        COMMAND_ID_HANDLER(2500, OnSettings)
        COMMAND_RANGE_HANDLER(2420,2421, OnView)
        COMMAND_RANGE_HANDLER(IDM_DOCK_SOURCES, IDM_DOCK_PLAYBACK, OnDockCommand)
        COMMAND_ID_HANDLER(IDM_AUDIO_SETTINGS, OnSettings)
        COMMAND_RANGE_HANDLER(IDM_CREATE_PLAYLIST, IDM_DELETE_PLAYLIST, OnPlaylistCommand)
        COMMAND_ID_HANDLER(Previous, OnPrevious)
        COMMAND_ID_HANDLER(PlayPause, OnPlayPause)
        COMMAND_ID_HANDLER(Stop, OnStop)
        COMMAND_ID_HANDLER(Next, OnNext)
        COMMAND_ID_HANDLER(Folders, OnFolders)
        COMMAND_ID_HANDLER(Scan, OnScan)
        COMMAND_ID_HANDLER(CancelScan, OnCancelScan)
        COMMAND_ID_HANDLER(Shuffle, OnShuffle)
        COMMAND_ID_HANDLER(Repeat, OnRepeat)
        COMMAND_ID_HANDLER(Mute, OnMute)
        NOTIFY_HANDLER(Artists, NM_CUSTOMDRAW, OnStripe)
        NOTIFY_HANDLER(Albums, NM_CUSTOMDRAW, OnStripe)
        NOTIFY_HANDLER(Genres, NM_CUSTOMDRAW, OnStripe)
        NOTIFY_HANDLER(Tracks, NM_CUSTOMDRAW, OnStripe)
        NOTIFY_HANDLER(Position, NM_CUSTOMDRAW, OnTransportDraw)
        NOTIFY_HANDLER(Volume, NM_CUSTOMDRAW, OnTransportDraw)
        NOTIFY_HANDLER(Tracks, LVN_GETDISPINFO, OnDisplayInfo)
        NOTIFY_HANDLER(Artists, LVN_GETDISPINFO, OnCategoryDisplayInfo)
        NOTIFY_HANDLER(Albums, LVN_GETDISPINFO, OnCategoryDisplayInfo)
        NOTIFY_HANDLER(Genres, LVN_GETDISPINFO, OnCategoryDisplayInfo)
        NOTIFY_HANDLER(Artists, LVN_ODCACHEHINT, OnCategoryCacheHint)
        NOTIFY_HANDLER(Albums, LVN_ODCACHEHINT, OnCategoryCacheHint)
        NOTIFY_HANDLER(Genres, LVN_ODCACHEHINT, OnCategoryCacheHint)
        NOTIFY_HANDLER(Tracks, LVN_ODCACHEHINT, OnCacheHint)
        NOTIFY_HANDLER(Tracks, NM_DBLCLK, OnActivate)
        NOTIFY_HANDLER(Tracks, LVN_KEYDOWN, OnKeyDown)
        NOTIFY_HANDLER(Tracks, LVN_COLUMNCLICK, OnColumnClick)
        NOTIFY_HANDLER(Artists, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Albums, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Genres, LVN_ITEMCHANGED, OnCategoryChanged)
    END_MSG_MAP()
    // clang-format on

    void ApplyCaptionTheme() {
        DWORD light = 1;
        DWORD bytes = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
        HIGHCONTRASTW contrast { sizeof(contrast) };
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        BOOL dark = !light && !(contrast.dwFlags & HCF_HIGHCONTRASTON);
        if (FAILED(DwmSetWindowAttribute(m_hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark)))) {
            DwmSetWindowAttribute(m_hWnd, 19, &dark, sizeof(dark)); // Earlier Windows 10 builds.
        }
    }
    LRESULT OnTheme(UINT, WPARAM, LPARAM, BOOL& handled) {
        ApplyCaptionTheme();
        handled = FALSE;
        return 0;
    }
    LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
        ApplyCaptionTheme();
        frameLayout.LoadDocking();
        sidebar.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED |
                LBS_HASSTRINGS,
            0, Sidebar);
        SetWindowSubclass(sidebar, SidebarInput, 1, (DWORD_PTR) this);
        RebuildSidebar();
        SetIcon(Icon(2613, 16), FALSE);
        SetIcon(Icon(2613, 32), TRUE);
        DWORD buttonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_ICON;
        settingsButton.Create(m_hWnd, rcDefault, L"Settings", buttonStyle, 0, 2620);
        eqButton.Create(m_hWnd, rcDefault, L"Equalizer", buttonStyle, 0, 2621);
        visualsButton.Create(m_hWnd, rcDefault, L"Visualizers", buttonStyle, 0, 2622);
        const DWORD toggleStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_RADIOBUTTON | BS_PUSHLIKE;
        localChoice.Create(m_hWnd, CWindow::rcDefault, L"Local", toggleStyle | WS_GROUP, 0, 2600);
        remoteChoice.Create(m_hWnd, CWindow::rcDefault, L"Remote", toggleStyle, 0, 2601);
        UpdateLibraryToggle();
        newPlaylist.Create(
            m_hWnd, CWindow::rcDefault, L"New playlist...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, IDM_CREATE_PLAYLIST);
        search.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, Search);
        search.SendMessage(EM_SETCUEBANNER, FALSE, (LPARAM) L"Search library");
        categories.artistHeading.Create(m_hWnd, CWindow::rcDefault, L"Artists",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        categories.albumHeading.Create(m_hWnd, CWindow::rcDefault, L"Albums",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        categories.artists.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_NOCOLUMNHEADER |
                LVS_SHOWSELALWAYS,
            0, Artists);
        categories.albums.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_NOCOLUMNHEADER |
                LVS_SHOWSELALWAYS,
            0, Albums);
        categories.artists.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        categories.albums.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        categories.genreHeading.Create(
            m_hWnd, CWindow::rcDefault, L"Genres", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        for (HWND heading :
            { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
        {
            SetWindowSubclass(heading, CategoryDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        categories.genres.Create(m_hWnd, CWindow::rcDefault, nullptr, categories.artists.GetStyle(), 0, Genres);
        categories.genres.SetExtendedListViewStyle(categories.artists.GetExtendedListViewStyle());
        categories.genres.InsertColumn(0, L"Genre", LVCFMT_LEFT, 150);
        categories.artists.InsertColumn(0, L"Artist", LVCFMT_LEFT, 300);
        categories.albums.InsertColumn(0, L"Album", LVCFMT_LEFT, 300);
        trackList.control.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS, 0, Tracks);
        trackList.control.SetExtendedListViewStyle(
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
        trackList.InsertColumns();
        int columnOrder[] = { 1, 2, 3, 5, 0, 4, 6 };
        trackList.control.SetColumnOrderArray(7, columnOrder);
        transport.previous.Create(m_hWnd, CWindow::rcDefault, L"Prev", buttonStyle, 0, Previous);
        transport.playPause.Create(m_hWnd, CWindow::rcDefault, L"Play", buttonStyle, 0, PlayPause);
        transport.stop.Create(m_hWnd, CWindow::rcDefault, L"Stop", buttonStyle, 0, Stop);
        transport.next.Create(m_hWnd, CWindow::rcDefault, L"Next", buttonStyle, 0, Next);
        folders.Create(m_hWnd, CWindow::rcDefault, L"Add music folder...", WS_CHILD, 0, Folders);
        scan.Create(m_hWnd, CWindow::rcDefault, L"Scan", WS_CHILD, 0, Scan);
        cancelScan.Create(m_hWnd, CWindow::rcDefault, L"Stop scan", WS_CHILD, 0, CancelScan);
        transport.shuffle.Create(
            m_hWnd, CWindow::rcDefault, L"Shuffle", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Shuffle);
        transport.repeat.Create(
            m_hWnd, CWindow::rcDefault, L"Repeat", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Repeat);
        transport.mute.Create(m_hWnd, CWindow::rcDefault, L"Mute", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Mute);
        transport.position.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Position);
        transport.volume.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_VERT | TBS_NOTICKS, 0, Volume);
        coverView.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 2401);
        transport.elapsed.Create(m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_LEFT | SS_CENTERIMAGE);
        transport.durationLabel.Create(
            m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_RIGHT | SS_CENTERIMAGE);
        transport.position.SetRange(0, 1000);
        transport.volume.SetRange(0, 100);
        ConfigureTransportBar(transport.position);
        ConfigureTransportBar(transport.volume);
        transport.nowPlaying.Create(m_hWnd, CWindow::rcDefault, L"Nothing playing",
            WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS | SS_NOTIFY);
        transport.credits.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS);
        for (HWND child : { transport.nowPlaying.m_hWnd, transport.credits.m_hWnd, transport.elapsed.m_hWnd,
                 transport.durationLabel.m_hWnd })
        {
            CWindow(child).ModifyStyle(0, SS_NOTIFY);
            SetWindowSubclass(child, PlaybackDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        status.Create(m_hWnd, CWindow::rcDefault, L"Opening library...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 2402);
        dividerGuide.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | SS_GRAYRECT);
        for (auto& target : dockTargets) {
            target.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_CENTER | SS_CENTERIMAGE | WS_BORDER);
        }
        dockDragLabel.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_CENTER | SS_CENTERIMAGE | WS_BORDER);
        for (HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
            CWindow(child).ModifyStyle(0, WS_CLIPSIBLINGS);
        }
        transport.toolIcons.Attach(m_hWnd,
            { settingsButton, eqButton, visualsButton, transport.shuffle, transport.repeat, transport.mute,
                transport.previous, transport.playPause, transport.stop, transport.next });
        SetFonts();

        try {
            mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
            options.flags = MC_CONTEXT_START_LOCAL;
            wchar_t dllPath[32768];
            auto module = GetModuleHandleW(L"musikcore.dll");
            auto length = module ? GetModuleFileNameW(module, dllPath, 32768) : 0;
            if (!length || length == 32768) {
                throw std::runtime_error("Unable to locate musikcore.dll");
            }
            auto pluginPath = (std::filesystem::path(dllPath).parent_path() / L"plugins").u8string();
            options.plugin_directory = { pluginPath.data(), pluginPath.size() };
            options.wakeup = [](void* user) {
                ::PostMessage(static_cast<MainWindow*>(user)->m_hWnd, Wake, 0, 0);
            };
            options.wakeup_user_data = this;
            server = LoadServer();
            musikcore = std::make_unique<api::Context>(options);
            playback = std::make_unique<api::Playback>(musikcore->GetPlayback());
            playback->SetChangedCallback(
                [](void* user, mc_playback_event event) {
                    auto* self = static_cast<MainWindow*>(user);
                    self->UpdatePlayback();
                    if (event == MC_PLAYBACK_CHANGED_TRACK) {
                        self->ReadCover();
                    }
                },
                this);
            playback->SetQueueChangedCallback(
                [](void* user) {
                    auto* self = static_cast<MainWindow*>(user);
                    if (self->showQueue) {
                        self->RefreshQueue();
                    }
                },
                this);
            indexer = std::make_unique<api::Indexer>(*musikcore);
            indexer->SetCallback(
                [](void* user, mc_indexer_event event, int updates) {
                    auto* self = static_cast<MainWindow*>(user);
                    auto text = L"Indexing: " + std::to_wstring(updates) + L" tracks processed";
                    self->status.SetWindowText(text.c_str());
                    if (event == MC_INDEXER_FINISHED || event == MC_INDEXER_CANCELLED) {
                        self->RefreshCategories();
                        self->Refresh();
                    }
                },
                this);
            api::SetPlaylistChangedCallback(
                *musikcore,
                [](void* user, mc_playlist_event, int64_t) {
                    static_cast<MainWindow*>(user)->RefreshPlaylists();
                },
                this);
            LoadCollection();
            UpdatePlayback();
            ReadCover();
        }
        catch (const std::exception& error) {
            MessageBoxA(m_hWnd, error.what(), "musikcore startup failed", MB_OK | MB_ICONERROR);
            return -1;
        }
        return 0;
    }

    LRESULT OnMinimum(UINT, WPARAM, LPARAM l, BOOL&) {
        auto* size = reinterpret_cast<MINMAXINFO*>(l);
        size->ptMinTrackSize = { Scale(710), Scale(405) };
        return 0;
    }
    int Scale(int v) const { return frameLayout.Pixels(m_hWnd, v); }
    void SetFonts() {
        LOGFONTW face {};
        face.lfHeight = -MulDiv(8, GetDpiForWindow(m_hWnd) * frameLayout.zoomPercent, 7200);
        wcscpy_s(face.lfFaceName, L"Tahoma");
        HFONT oldRegular = regularFont, oldBold = boldFont;
        regularFont = CreateFontIndirectW(&face);
        face.lfWeight = FW_BOLD;
        boldFont = CreateFontIndirectW(&face);
        for (HWND control : { settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd, newPlaylist.m_hWnd,
                 localChoice.m_hWnd, remoteChoice.m_hWnd, transport.elapsed.m_hWnd, transport.durationLabel.m_hWnd,
                 sidebar.m_hWnd, search.m_hWnd, trackList.control.m_hWnd, transport.previous.m_hWnd,
                 transport.playPause.m_hWnd, transport.stop.m_hWnd, transport.next.m_hWnd, folders.m_hWnd, scan.m_hWnd,
                 cancelScan.m_hWnd, transport.shuffle.m_hWnd, transport.repeat.m_hWnd, transport.mute.m_hWnd,
                 transport.nowPlaying.m_hWnd, transport.credits.m_hWnd, status.m_hWnd, categories.artists.m_hWnd,
                 categories.albums.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
        {
            ::SendMessage(control, WM_SETFONT, (WPARAM) regularFont, TRUE);
        }
        for (auto control : { transport.nowPlaying.m_hWnd, status.m_hWnd }) {
            ::SendMessage(control, WM_SETFONT, (WPARAM) boldFont, TRUE);
        }
        categories.genres.SetFont(regularFont);
        categories.genreHeading.SetFont(regularFont);
        transport.toolIcons.Resize(Scale(16));
        sidebar.SetItemHeight(0, Scale(26));
        if (oldRegular) {
            DeleteObject(oldRegular);
        }
        if (oldBold) {
            DeleteObject(oldBold);
        }
    }
    void Zoom(int delta) {
        frameLayout.zoomPercent = delta ? std::clamp(frameLayout.zoomPercent + delta, 70, 180) : 100;
        SetFonts();
        RECT rc;
        GetClientRect(&rc);
        SendMessage(WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
    }
    LRESULT OnDpi(UINT, WPARAM, LPARAM l, BOOL&) {
        SetFonts();
        RECT* r = (RECT*) l;
        SetWindowPos(nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    LRESULT OnResizeStart(UINT, WPARAM, LPARAM, BOOL&) {
        frameLayout.BeginResize();
        return 0;
    }
    LRESULT OnResizeEnd(UINT, WPARAM, LPARAM, BOOL&) {
        frameLayout.EndResize(m_hWnd);
        Relayout();
        return 0;
    }
    LRESULT OnSize(UINT, WPARAM, LPARAM value, BOOL&) {
        if (frameLayout.DeferResize(m_hWnd)) {
            return 0;
        }
        ArrangeChildren();
        return 0;
    }

    void ArrangeChildren() {
        frameLayout.Arrange(m_hWnd,
            { settingsButton, eqButton, visualsButton, localChoice, remoteChoice, search, sidebar, newPlaylist, status,
                coverView },
            categories, trackList, transport, BrowseVisible(), showGenres, cover.Available());
        RequestVisible();
    }

    LRESULT OnDividerCursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
        POINT p {};
        GetCursorPos(&p);
        ScreenToClient(&p);
        int divider = draggingDivider
            ? draggingDivider
            : ((HWND) child == m_hWnd ? frameLayout.DividerAt(m_hWnd, p, BrowseVisible()) : 0);
        if (!divider) {
            handled = FALSE;
            return 0;
        }
        SetCursor(LoadCursor(nullptr, divider == 1 ? IDC_SIZEWE : IDC_SIZENS));
        return TRUE;
    }
    LRESULT OnSplitter(UINT, WPARAM, LPARAM l, BOOL&) {
        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        RECT bounds {};
        GetClientRect(&bounds);
        if (frameLayout.playbackTop ? pointer.y < Scale(62) : pointer.y >= bounds.bottom - Scale(62)) {
            BeginDockGesture(DockPane::Playback, -1, pointer);
            return 0;
        }
        draggingDivider = frameLayout.DividerAt(m_hWnd, pointer, BrowseVisible());
        if (draggingDivider) {
            SetCapture();
        }
        return 0;
    }
    struct DropTarget {
        int playlistRow = -1;
        int trackRow = -1;
        bool after = false;
    };
    DropTarget FindDropTarget(POINT point) {
        DropTarget target;
        if (dragRow < 0 || dragVersion != trackList.generation || !trackList.window || writePending) {
            return target;
        }
        ClientToScreen(&point);
        auto child = WindowFromPoint(point);
        if (child == sidebar && !showQueue) {
            sidebar.ScreenToClient(&point);
            int row = SidebarRowAt(point);
            int index = PlaylistIndex(row);
            if (index >= 0 && size_t(index) < playlists.size() && Compatible(dragRow, playlists[index])) {
                target.playlistRow = row;
            }
        }
        else if (child == trackList.control && (showQueue || selectedPlaylist)) {
            trackList.control.ScreenToClient(&point);
            LVHITTESTINFO hit {};
            hit.pt = point;
            int row = trackList.control.HitTest(&hit);
            RECT bounds {};
            if (row >= 0 && trackList.control.GetItemRect(row, &bounds, LVIR_BOUNDS)) {
                target.trackRow = row;
                target.after = point.y >= (bounds.top + bounds.bottom) / 2;
            }
        }
        return target;
    }
    void ShowDropTarget(DropTarget target) {
        ChangeSidebarHighlight(dropPlaylistRow, target.playlistRow);
        if (target.trackRow != dropTrackRow || target.after != dropAfter) {
            int previous = dropTrackRow;
            dropTrackRow = target.trackRow;
            dropAfter = target.after;
            if (previous >= 0) {
                trackList.control.RedrawItems(previous, previous);
            }
            if (dropTrackRow >= 0) {
                trackList.control.RedrawItems(dropTrackRow, dropTrackRow);
            }
        }
    }
    LRESULT OnMove(UINT, WPARAM, LPARAM l, BOOL&) {

        POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (pendingDock != DockPane::None || pendingCategory >= 0) {
            int x = std::max(1, GetSystemMetricsForDpi(SM_CXDRAG, GetDpiForWindow(m_hWnd)) / 2);
            int y = std::max(1, GetSystemMetricsForDpi(SM_CYDRAG, GetDpiForWindow(m_hWnd)) / 2);
            if (std::abs(pointer.x - dragOrigin.x) < x && std::abs(pointer.y - dragOrigin.y) < y) {
                return 0;
            }
            if (pendingCategory >= 0) {
                categoryDrag = pendingCategory;
                pendingCategory = -1;
                const wchar_t* labels[] { L"Genres", L"Artists", L"Albums" };
                dockDragLabel.SetWindowText(labels[categoryDrag]);
                dockDragLabel.SetFont(boldFont);
            }
            else {
                auto pane = pendingDock;
                pendingDock = DockPane::None;
                StartDockDrag(pane, pointer);
            }
        }
        if (categoryDrag >= 0) {
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            categoryHover = CategoryTarget(point);
            dockDragLabel.SetWindowPos(HWND_TOP, point.x + Scale(12), point.y + Scale(16), Scale(90), Scale(26),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
            for (HWND heading :
                { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
            {
                ::InvalidateRect(heading, nullptr, FALSE);
            }
            SetCursor(LoadCursor(nullptr, categoryHover >= 0 ? IDC_SIZEALL : IDC_NO));
            return 0;
        }
        if (docking != DockPane::None) {
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            dockHover = frameLayout.DockTarget(m_hWnd, dividerGuide, docking, pointer);
            dockDragLabel.SetWindowPos(HWND_TOP, pointer.x + Scale(12), pointer.y + Scale(16), Scale(90), Scale(26),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
            for (auto& target : dockTargets) {
                target.Invalidate();
            }
            return 0;
        }
        if (dragRow >= 0) {
            auto target = FindDropTarget({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            ShowDropTarget(target);
            SetCursor(LoadCursor(nullptr, target.playlistRow >= 0 || target.trackRow >= 0 ? IDC_ARROW : IDC_NO));
        }
        if (draggingDivider) {
            pendingDividerExtent = frameLayout.Preview(m_hWnd, dividerGuide, draggingDivider, l, false);
            if (!dividerTimerPending) {
                dividerTimerPending = SetTimer(DividerTimer, 16) != 0;
                if (!dividerTimerPending) {
                    ApplyDividerExtent();
                }
            }
        }
        return 0;
    }
    bool Compatible(size_t row, const api::PlaylistEntry& target) const {
        if (!target.sourceId) {
            return true;
        }
        if (!trackList.window) {
            return false;
        }
        auto view = trackList.DisplayRow(row);
        if (!view) {
            return false;
        }
        return view->Value(MC_TRACK_FIELD_SOURCE_ID) == std::to_string(*target.sourceId);
    }
    LRESULT OnTrackDrag(int, LPNMHDR header, BOOL&) {
        dragRow = reinterpret_cast<NMLISTVIEW*>(header)->iItem;
        dragVersion = trackList.generation;
        if (dragRow >= 0) {
            SetCapture();
        }
        return 0;
    }
    LRESULT OnLostCapture(UINT, WPARAM, LPARAM, BOOL&) {

        KillTimer(DividerTimer);
        dividerTimerPending = false;
        pendingDividerExtent.reset();
        ShowDropTarget({});
        dragRow = -1;
        if (draggingDivider || docking != DockPane::None) {
            dividerGuide.ShowWindow(SW_HIDE);
        }
        docking = DockPane::None;
        pendingDock = DockPane::None;
        pendingCategory = -1;
        categoryDrag = -1;
        categoryHover = -1;
        dividerGuide.ShowWindow(SW_HIDE);
        dockHover.reset();
        dockDragLabel.ShowWindow(SW_HIDE);
        for (auto& target : dockTargets) {
            target.ShowWindow(SW_HIDE);
        }
        for (HWND heading :
            { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
        {
            ::InvalidateRect(heading, nullptr, FALSE);
        }
        draggingDivider = 0;
        return 0;
    }
    void EditRow(int from, int to) {
        if (!trackList.window || writePending || from < 0 || (size_t) from >= trackList.window->Result().Size() ||
            from == to)
        {
            return;
        }
        if (to >= 0 && (size_t) to >= trackList.window->Result().Size()) {
            return;
        }
        from = static_cast<int>(trackList.SourceRow(from));
        if (to >= 0) {
            to = static_cast<int>(trackList.SourceRow(to));
            trackList.manualColumn = -1;
        }
        if (showQueue && visibleQueue) {
            Report(to < 0 ? playback->Remove(*visibleQueue, from) : playback->Move(*visibleQueue, from, to));
        }
        else if (selectedPlaylist) {
            std::vector<int64_t> ids;
            for (size_t i = 0; i < trackList.window->Result().Size(); ++i) {
                ids.push_back(trackList.window->Result().Id(i));
            }
            auto moved = ids[from];
            ids.erase(ids.begin() + from);
            if (to >= 0) {
                ids.insert(ids.begin() + to, moved);
            }
            api::SavePlaylist(
                *musikcore, *catalog, selectedPlaylist, "", ids, [this](mc_result r, int64_t, std::string_view) {
                    writePending = false;
                    PlaylistWritten(r);
                });
            writePending = true;
        }
    }

    void AppendRow(int row, const api::PlaylistEntry& playlist) {
        if (writePending || !trackList.window || !Compatible(row, playlist)) {
            return;
        }
        api::AppendPlaylist(*musikcore, *catalog, playlist.id,
            { trackList.window->Result().Id(trackList.SourceRow(row)) },
            [this](mc_result status, int64_t, std::string_view) {
                writePending = false;
                PlaylistWritten(status);
            });
        writePending = true;
    }
    bool CancelDrag() {
        if (dragRow < 0 && !draggingDivider && docking == DockPane::None && categoryDrag < 0 &&
            pendingDock == DockPane::None && pendingCategory < 0)
        {
            return false;
        }
        ReleaseCapture();
        return true;
    }
    LRESULT OnRelease(UINT, WPARAM, LPARAM l, BOOL&) {

        if (pendingDock != DockPane::None || pendingCategory >= 0) {
            ReleaseCapture();
            return 0;
        }
        if (categoryDrag >= 0) {
            int from = categoryDrag;
            int to = CategoryTarget({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            ReleaseCapture();
            if (to >= 0 && to != from) {
                auto& order = frameLayout.categoryOrder;
                auto source = std::find(order.begin(), order.end(), from);
                auto target = std::find(order.begin(), order.end(), to);
                std::iter_swap(source, target);
                CommitDocking();
            }
            return 0;
        }
        if (docking != DockPane::None) {
            auto pane = docking;
            auto target = frameLayout.DockTarget(m_hWnd, dividerGuide, pane, { GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            ReleaseCapture();
            if (target) {
                if (pane == DockPane::Sources) {
                    frameLayout.sourcesRight = *target;
                }
                else {
                    frameLayout.playbackTop = *target;
                }
                CommitDocking();
            }
            return 0;
        }
        if (draggingDivider) {
            pendingDividerExtent = frameLayout.Preview(m_hWnd, dividerGuide, draggingDivider, l, false);
            ApplyDividerExtent();
            ReleaseCapture();
            return 0;
        }
        const int from = dragRow;
        auto target = FindDropTarget({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        if (GetCapture() == m_hWnd) {
            ReleaseCapture();
        }
        try {
            if (target.trackRow >= 0) {
                int insert = target.trackRow + int(target.after);
                EditRow(from, insert - int(insert > from));
            }
            else if (target.playlistRow >= 0) {
                int index = PlaylistIndex(target.playlistRow);
                if (index >= 0) {
                    AppendRow(from, playlists[index]);
                }
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&) {
        closing = true;
        KillTimer(CategoryRetryTimer);
        transport.StopTimers(m_hWnd);
        cover.Clear();
        ++categories.categoryGeneration;
        ++trackList.generation;
        ResetSummary();
        trackList.window.reset();
        indexer.reset();
        playback.reset();
        musikcore.reset();
        DeleteObject(regularFont);
        DeleteObject(boldFont);
        PostQuitMessage(0);
        return 0;
    }

    LRESULT OnMeasureItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        if (id != Sidebar) {
            handled = FALSE;
            return 0;
        }
        reinterpret_cast<MEASUREITEMSTRUCT*>(value)->itemHeight = Scale(26);
        return TRUE;
    }

    LRESULT OnDrawItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(value);
        if (id == 2401) {
            cover.Draw(item->hDC, item->rcItem);
            return TRUE;
        }
        if (id == 2402) {
            wchar_t caption[512] {};
            status.GetWindowText(caption, 512);
            bool showSpectrum = transport.spectrumActive && trackList.window && trackList.window->Result().Size();
            DrawSummaryBar(item->hDC, item->rcItem, boldFont, caption, showSpectrum ? &transport.spectrum : nullptr,
                transport.isPlaying, Scale(1));
            return TRUE;
        }
        if (id != Sidebar) {
            handled = FALSE;
            return 0;
        }
        const int row = static_cast<int>(item->itemID);
        const bool heading = IsSidebarHeading(row);
        SHSTOCKICONID kind = SIID_DOCASSOC;
        if (row == 1) {
            kind = SIID_STACK;
        }
        else if (row == 2) {
            kind = SIID_AUDIOFILES;
        }
        else if (row >= 0 && size_t(row) < sidebarRows.size() && sidebarRows[row].source >= 0) {
            const auto& label = sourceEntries[sidebarRows[row].source].second;
            kind = label == L"Audio CDs" || label == L"Audio CD" ? SIID_DRIVECD : SIID_FOLDER;
        }
        const int size = Scale(16);
        return DrawSidebarItem(*item, heading, boldFont, heading ? nullptr : sidebarIcons.Get(kind, size), size,
            row == dropPlaylistRow, row == hoverSidebarRow);
    }

    LRESULT OnBackground(UINT, WPARAM dc, LPARAM, BOOL&) {
        RECT bounds;
        GetClientRect(&bounds);
        SetDCBrushColor((HDC) dc, RGB(214, 211, 203));
        FillRect((HDC) dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        return TRUE;
    }

    LRESULT OnStaticColor(UINT, WPARAM dc, LPARAM control, BOOL&) {
        if ((HWND) control == dockDragLabel.m_hWnd) {
            SetTextColor((HDC) dc, RGB(255, 255, 255));
            SetBkColor((HDC) dc, RGB(110, 80, 41));
            SetDCBrushColor((HDC) dc, RGB(110, 80, 41));
            return (LRESULT) GetStockObject(DC_BRUSH);
        }
        for (int i = 0; i < 2; ++i) {
            if ((HWND) control == dockTargets[i].m_hWnd) {
                bool selected = dockHover && *dockHover == (docking == DockPane::Playback ? i == 0 : i == 1);
                SetTextColor((HDC) dc, RGB(255, 255, 255));
                SetBkColor((HDC) dc, selected ? RGB(45, 112, 181) : RGB(53, 68, 87));
                SetDCBrushColor((HDC) dc, selected ? RGB(45, 112, 181) : RGB(53, 68, 87));
                return (LRESULT) GetStockObject(DC_BRUSH);
            }
        }
        HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
        if (categoryDrag >= 0 && categoryHover >= 0 && categoryHover != categoryDrag &&
            (HWND) control == headings[categoryHover])
        {
            SetTextColor((HDC) dc, RGB(255, 255, 255));
            SetBkColor((HDC) dc, RGB(45, 112, 181));
            SetDCBrushColor((HDC) dc, RGB(45, 112, 181));
            return (LRESULT) GetStockObject(DC_BRUSH);
        }
        bool caption = (HWND) control == categories.artistHeading || (HWND) control == categories.albumHeading ||
            (HWND) control == categories.genreHeading;
        auto color = caption ? RGB(20, 40, 84) : RGB(214, 211, 203);
        SetTextColor((HDC) dc, caption ? RGB(255, 255, 255) : RGB(25, 25, 25));
        SetBkColor((HDC) dc, color);
        SetDCBrushColor((HDC) dc, color);
        return (LRESULT) GetStockObject(DC_BRUSH);
    }

    LRESULT OnWake(UINT, WPARAM, LPARAM, BOOL&) {
        if (musikcore) {
            Report(musikcore->Dispatch());
        }
        return 0;
    }

    LRESULT OnTimer(UINT, WPARAM id, LPARAM, BOOL&) {
        if (id == CategoryRetryTimer) {
            KillTimer(CategoryRetryTimer);
            categories.RetryPages();
        }
        if (id == DividerTimer) {
            KillTimer(DividerTimer);
            dividerTimerPending = false;
            ApplyDividerExtent();
        }
        if (id == FrameLayout::ResizeTimer) {
            frameLayout.FinishDeferredResize(m_hWnd);
            ArrangeChildren();
        }
        if (id == PlaybackPanel::ClockTimer && playback) {
            try {
                if (auto s = playback->Snapshot()) {
                    transport.DisplayTime(*s);
                }
            }
            catch (const api::Error& e) {
                Report(e.Result());
            }
        }
        if (id == PlaybackPanel::SpectrumTimer) {
            transport.TickSpectrum(m_hWnd, status);
        }
        if (id == 4) {
            KillTimer(4);
            if (trackList.window) {
                try {
                    summary.Read(*musikcore, trackList.window->Result(), [this](bool complete) {
                        if (!complete) {
                            SetTimer(4, 15);
                        }
                        else if (trackList.window) {
                            status.SetWindowText(summary.Caption(trackList.window->Result().Size()).c_str());
                        }
                    });
                }
                catch (const api::Error& error) {
                    if (error.Result() == MC_ERROR_BUSY || error.Result() == MC_ERROR_QUEUE_FULL) {
                        SetTimer(4, 250);
                    }
                }
            }
        }
        if (id == 1) {
            KillTimer(1);
            RefreshCategories();
            Refresh();
        }
        return 0;
    }

    LRESULT OnSearchChanged(WORD, WORD, HWND, BOOL&) {
        if ((showQueue || selectedPlaylist) && search.GetWindowTextLength() > 0) {
            sidebar.SetCurSel(1);
            SendMessage(WM_COMMAND, MAKEWPARAM(Sidebar, LBN_SELCHANGE), (LPARAM) sidebar.m_hWnd);
        }
        SetTimer(1, 300);
        return 0;
    }
    void UpdateLibraryToggle() {
        localChoice.SetCheck(remote ? BST_UNCHECKED : BST_CHECKED);
        remoteChoice.SetCheck(remote ? BST_CHECKED : BST_UNCHECKED);
        remoteChoice.EnableWindow(!connecting);
    }
    LRESULT OnLibraryChoice(WORD, WORD id, HWND, BOOL&) {
        if (id == 2600) {
            if (remote || connecting) {
                SendMessage(WM_COMMAND, 2250);
            }
        }
        else if (!remote && !connecting) {
            if (server.host.empty() || connectionDraft) {
                SendMessage(WM_COMMAND, 2251);
            }
            else {
                StartRemote(server);
            }
        }
        return 0;
    }
    LRESULT OnCollection(WORD, WORD command, HWND, BOOL&) {
        try {
            if (command == 2250) {
                ++connectionTicket;
                connecting = false;
                UpdateLibraryToggle();
                auto result = musikcore->SelectLibrary(MC_LIBRARY_LOCAL);
                if (result != MC_OK) {
                    Report(result);
                    return 0;
                }
                remote.reset();
                LoadCollection();
                return 0;
            }
            auto settings = EditServer(m_hWnd, connectionDraft.value_or(server));
            if (!settings) {
                return 0;
            }
            StartRemote(*settings);
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    void StartRemote(Server settings) {
        connectionDraft = settings;
        const auto ticket = ++connectionTicket;
        connecting = true;
        UpdateLibraryToggle();
        auto notice = L"Connecting to " + settings.host + L"...";
        status.SetWindowText(notice.c_str());
        try {
            auto host = Utf8(settings.host), password = Utf8(settings.password);
            mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
            options.host = { host.data(), host.size() };
            options.password = { password.data(), password.size() };
            options.websocket_port = (uint16_t) settings.metadata;
            options.http_port = (uint16_t) settings.audio;
            options.websocket_tls = options.http_tls = settings.tls;
            options.http_tls_allow_untrusted_certificate = settings.allowUntrusted;
            auto candidate = std::make_shared<api::RemoteSession>(options);
            candidate->Connect(
                *musikcore, [this, candidate, ticket, settings](mc_result r, mc_remote_state, std::string_view detail) {
                    if (closing || ticket != connectionTicket) {
                        return;
                    }
                    if (r != MC_OK) {
                        ConnectionFailed(settings, r, detail);
                        return;
                    }
                    try {
                        auto library = candidate->OpenLibrary();
                        musikcore->SetLibrary(library);
                        remote = candidate;
                        server = settings;
                        connectionDraft.reset();
                        LoadCollection();
                        try {
                            SaveServer(server);
                        }
                        catch (const std::exception& e) {
                            status.SetWindowText(Wide(e.what()).c_str());
                        }
                    }
                    catch (const api::Error& error) {
                        ConnectionFailed(settings, error.Result(), error.what());
                    }
                });
        }
        catch (const api::Error& error) {
            ConnectionFailed(settings, error.Result(), error.what());
        }
    }
    void ConnectionFailed(const Server& endpoint, mc_result result, std::string_view detail) {
        connecting = false;
        UpdateLibraryToggle();
        const auto message = L"Could not connect to " + endpoint.host + L":" + std::to_wstring(endpoint.metadata);
        activityLog.Append(
            message + L". " + (detail.empty() ? L"musikcore error " + std::to_wstring(result) : Wide(detail)));
        status.SetWindowText((message + L". See Settings > Activity log.").c_str());
    }
    LRESULT OnLog(WORD, WORD, HWND, BOOL&) {
        activityLog.Open(m_hWnd);
        return 0;
    }

    void ConnectHost(std::wstring host) {
        Server settings;
        settings.host = std::move(host);
        StartRemote(settings);
    }

    void LoadCollection() {
        connecting = false;
        UpdateLibraryToggle();
        catalog = musikcore->GetLibrary();
        if (!catalog) {
            throw std::runtime_error("Library unavailable");
        }
        categories.constraints.clear();
        auto desired = selectedSources[remote ? 1 : 0];
        if (desired) {
            catalog->SelectSources({ *desired });
        }
        else {
            catalog->ClearScope();
        }
        ResetSummary();
        trackList.window.reset();
        trackList.control.SetItemCountEx(0, 0);
        selectedPlaylist = 0;
        showQueue = false;
        sidebar.SetCurSel(1);
        search.EnableWindow(TRUE);
        sourceEntries.clear();
        playlists.clear();
        RebuildSidebar();
        const auto ticket = ++collectionTicket;
        api::ListSources(*musikcore, *catalog,
            [this, ticket](mc_result result, std::vector<api::SourceEntry> entries, std::string_view) {
                if (closing || ticket != collectionTicket) {
                    return;
                }
                if (result != MC_OK) {
                    Report(result);
                    return;
                }
                for (const auto& entry : entries) {
                    sourceEntries.emplace_back(entry.id, Wide(entry.label));
                }
                RebuildSidebar();
                LayoutBrowse();
            });
        RefreshPlaylists();
        RefreshCategories();
        Refresh();
    }

    LRESULT OnView(WORD, WORD id, HWND, BOOL&) {
        if (id == 2421) {
            search.SetFocus();
            search.SetSelAll();
            return 0;
        }
        showGenres = !showGenres;
        LayoutBrowse();
        RECT rc;
        GetClientRect(&rc);
        SendMessage(WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
        return 0;
    }
    static HICON Icon(int id, int size) {
        return (HICON) LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), IMAGE_ICON, size, size, LR_SHARED);
    }
    LRESULT OnTools(WORD, WORD id, HWND, BOOL&) {
        if (id == 2621) {
            EqualizerSettings(m_hWnd);
            return 0;
        }
        HMENU menu = CreatePopupMenu();
        auto button = id == 2620 ? settingsButton.m_hWnd : visualsButton.m_hWnd;
        try {
            if (id == 2620) {
                AppendMenuW(menu, MF_STRING, IDM_AUDIO_SETTINGS, L"Audio settings...");
                AppendMenuW(menu, MF_STRING, 2500, L"Plugins...");
                AppendMenuW(menu, MF_STRING, 2251, L"Configure remote library...");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                UINT flags = MF_STRING | (remote ? MF_GRAYED : MF_ENABLED);
                AppendMenuW(menu, flags, Folders, L"Music folders...");
                AppendMenuW(menu, flags, Scan, L"Scan library");
                AppendMenuW(menu, flags, CancelScan, L"Stop scan");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING | (showGenres ? MF_CHECKED : 0), 2420, L"Genre pane");
                AppendMenuW(menu, MF_STRING | (frameLayout.sourcesRight ? MF_CHECKED : 0), IDM_DOCK_SOURCES,
                    L"Dock sources on right");
                AppendMenuW(menu, MF_STRING | (frameLayout.playbackTop ? MF_CHECKED : 0), IDM_DOCK_PLAYBACK,
                    L"Dock playback at top");
                AppendMenuW(menu, MF_STRING, 2422, L"Activity log");
            }
            else {
                int index = 0;
                for (const auto& name : api::ListVisualizers()) {
                    AppendMenuW(menu, MF_STRING, ++index, Wide(name).c_str());
                }
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 0xfffe, L"Hide visualizer");
            }
            RECT rect {};
            ::GetWindowRect(button, &rect);
            int command =
                TrackPopupMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN, rect.left, rect.top, 0, m_hWnd, nullptr);
            if (command && id == 2620) {
                PostMessage(WM_COMMAND, command);
            }
            else if (command) {
                Report(command == 0xfffe ? api::HideVisualizer() : api::ShowVisualizer(command - 1));
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        DestroyMenu(menu);
        return 0;
    }
    LRESULT OnSettings(WORD, WORD id, HWND, BOOL&) {
        if (id == 2500) {
            ConfigurePlugins(m_hWnd);
        }
        else {
            AudioSettings(m_hWnd, *playback);
        }
        return 0;
    }

    void PlaylistWritten(mc_result result) {
        if (closing) {
            return;
        }
        if (result != MC_OK) {
            Report(result);
            return;
        }
        RefreshPlaylists();
        if (selectedPlaylist) {
            OpenSelectedPlaylist();
        }
    }

    LRESULT OnPlaylistCommand(WORD, WORD command, HWND, BOOL&) { return PlaylistCommand(command, selectedPlaylist); }
    LRESULT PlaylistCommand(WORD command, int64_t target) {
        if (!catalog) {
            return 0;
        }
        try {
            auto complete = [this](mc_result r, int64_t, std::string_view) {
                PlaylistWritten(r);
            };
            if (command == IDM_CREATE_PLAYLIST) {
                auto name = PlaylistName(m_hWnd, {});
                if (!name) {
                    return 0;
                }
                auto utf8 = Utf8(*name);
                mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
                options.name = { utf8.data(), utf8.size() };
                if (selectedSources[remote ? 1 : 0]) {
                    options.ownership = MC_PLAYLIST_SOURCE;
                    options.source_id = *selectedSources[remote ? 1 : 0];
                }
                catalog->CreatePlaylist(
                    *musikcore, options, {},
                    [](mc_result r, int64_t, const mc_error*, void* user) {
                        static_cast<MainWindow*>(user)->PlaylistWritten(r);
                    },
                    this);
            }
            else if (target) {
                if (command == IDM_RENAME_PLAYLIST) {
                    auto entry = std::find_if(playlists.begin(), playlists.end(), [target](auto& p) {
                        return p.id == target;
                    });
                    if (entry == playlists.end()) {
                        return 0;
                    }
                    auto name = PlaylistName(m_hWnd, Wide(entry->name));
                    if (name) {
                        api::RenamePlaylist(*musikcore, *catalog, target, Utf8(*name), complete);
                    }
                }
                else if (MessageBox(L"Delete this playlist?", L"musikcube", MB_YESNO | MB_DEFBUTTON2) == IDYES) {
                    api::DeletePlaylist(*musikcore, *catalog, target, complete);
                }
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    int SidebarRowAt(POINT point) {
        auto hit = sidebar.SendMessage(LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
        int row = LOWORD(hit);
        RECT rect {};
        if (HIWORD(hit) || sidebar.GetItemRect(row, &rect) == LB_ERR || !PtInRect(&rect, point)) {
            return -1;
        }
        return row;
    }
    void ChangeSidebarHighlight(int& current, int next) {
        if (current == next) {
            return;
        }
        for (int row : { current, next }) {
            RECT rect {};
            if (row >= 0 && sidebar.GetItemRect(row, &rect) != LB_ERR) {
                sidebar.InvalidateRect(&rect, FALSE);
            }
        }
        current = next;
    }

    LRESULT OnDockCommand(WORD, WORD id, HWND, BOOL&) {
        if (id == IDM_DOCK_SOURCES) {
            frameLayout.sourcesRight = !frameLayout.sourcesRight;
        }
        else {
            frameLayout.playbackTop = !frameLayout.playbackTop;
        }
        CommitDocking();
        return 0;
    }

    void CommitDocking() {
        Relayout();
        if (!frameLayout.SaveDocking()) {
            activityLog.Append(L"Could not save the docking layout.");
        }
    }

    void ShowDockTargets() {
        RECT bounds {};
        GetClientRect(&bounds);
        const bool playback = docking == DockPane::Playback;
        int width = Scale(76), height = Scale(30), margin = Scale(8);
        for (int i = 0; i < 2; ++i) {
            dockTargets[i].SetWindowText(playback ? (i ? L"Bottom" : L"Top") : (i ? L"Right" : L"Left"));
            dockTargets[i].SetFont(boldFont);
            int x = playback ? (bounds.right - width) / 2 : (i ? bounds.right - width - margin : margin);
            int y = playback ? (i ? bounds.bottom - height - margin : margin) : (bounds.bottom - height) / 2;
            dockTargets[i].SetWindowPos(HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    void StartDockDrag(DockPane pane, POINT point) {

        docking = pane;
        ShowDockTargets();
        dockDragLabel.SetWindowText(pane == DockPane::Playback ? L"Playback" : L"Sources");
        dockDragLabel.SetFont(boldFont);
        dockDragLabel.SetWindowPos(
            HWND_TOP, point.x + Scale(12), point.y + Scale(16), Scale(90), Scale(26), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    void BeginDockGesture(DockPane pane, int category, POINT point) {

        pendingDock = pane;
        pendingCategory = category;
        dragOrigin = point;
        SetCapture();
    }

    int CategoryTarget(POINT point) {
        HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
        HWND lists[] { categories.genres, categories.artists, categories.albums };
        for (int i = 0; i < 3; ++i) {
            if (!::IsWindowVisible(headings[i])) {
                continue;
            }
            RECT rect {};
            ::GetWindowRect(headings[i], &rect);
            ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&rect), 2);
            RECT pane = rect;
            RECT list {};
            ::GetWindowRect(lists[i], &list);
            ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&list), 2);
            pane.bottom = list.bottom;
            if (PtInRect(&pane, point)) {
                dividerGuide.SetWindowPos(HWND_TOP, rect.left, rect.bottom - Scale(3), rect.right - rect.left, Scale(3),
                    SWP_NOACTIVATE | SWP_SHOWWINDOW);
                return i;
            }
        }
        dividerGuide.ShowWindow(SW_HIDE);
        return -1;
    }

    static LRESULT CALLBACK CategoryDockInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_LBUTTONDOWN) {
            auto& self = *reinterpret_cast<MainWindow*>(data);
            int category = hwnd == self.categories.genreHeading ? 0 : hwnd == self.categories.artistHeading ? 1 : 2;
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
            self.BeginDockGesture(DockPane::None, category, pointer);
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK PlaybackDockInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_LBUTTONDOWN) {
            auto& self = *reinterpret_cast<MainWindow*>(data);
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            ::MapWindowPoints(hwnd, self.m_hWnd, &point, 1);
            self.BeginDockGesture(DockPane::Playback, -1, point);
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK SidebarInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        auto heading = [&](int row) {
            return self.IsSidebarHeading(row);
        };
        if (message == WM_MOUSEMOVE) {
            int row = self.SidebarRowAt({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            self.ChangeSidebarHighlight(self.hoverSidebarRow, heading(row) ? -1 : row);
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
        }
        else if (message == WM_MOUSELEAVE) {
            self.ChangeSidebarHighlight(self.hoverSidebarRow, -1);
        }
        if (message == WM_CONTEXTMENU) {
            return self.SendMessage(WM_CONTEXTMENU, (WPARAM) hwnd, l);
        }
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
            auto hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, l);
            RECT bounds {};
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            const int row = LOWORD(hit);
            if (row == 0 && !HIWORD(hit) && self.sidebar.GetItemRect(0, &bounds) != LB_ERR &&
                PtInRect(&bounds, pointer))
            {
                ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
                self.BeginDockGesture(DockPane::Sources, -1, pointer);
                return 0;
            }
            if (HIWORD(hit) || self.sidebar.GetItemRect(row, &bounds) == LB_ERR || !PtInRect(&bounds, pointer) ||
                heading(row))
            {
                return 0;
            }
        }
        if (message == WM_KEYDOWN &&
            (w == VK_UP || w == VK_DOWN || w == VK_HOME || w == VK_END || w == VK_PRIOR || w == VK_NEXT))
        {
            int row = self.sidebar.GetCurSel(), count = self.sidebar.GetCount();
            int step = (w == VK_UP || w == VK_PRIOR || w == VK_END) ? -1 : 1;
            RECT rect;
            ::GetClientRect(hwnd, &rect);
            int distance = (w == VK_PRIOR || w == VK_NEXT)
                ? std::max(1, (int) rect.bottom / std::max(1, self.sidebar.GetItemHeight(0)))
                : 1;
            int next = w == VK_HOME ? 0 : w == VK_END ? count - 1 : std::clamp(row + step * distance, 0, count - 1);
            while (next >= 0 && next < count && heading(next)) {
                next += step;
            }
            if (next >= 0 && next < count && next != row) {
                self.sidebar.SetCurSel(next);
                self.SendMessage(WM_COMMAND, MAKEWPARAM(Sidebar, LBN_SELCHANGE), (LPARAM) hwnd);
            }
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }
    struct SidebarRow {
        int source = -1;
        int playlist = -1;
        bool heading = false;
    };
    bool IsSidebarHeading(int row) const {
        return row >= 0 && size_t(row) < sidebarRows.size() && sidebarRows[row].heading;
    }
    int PlaylistIndex(int row) const {
        return row >= 0 && size_t(row) < sidebarRows.size() ? sidebarRows[row].playlist : -1;
    }


    int ActiveRow() const {
        if (showQueue) {
            return 2;
        }
        for (size_t i = 0; i < sidebarRows.size(); ++i) {
            int playlist = sidebarRows[i].playlist;
            if (playlist >= 0 && selectedPlaylist == playlists[playlist].id) {
                return (int) i;
            }
        }
        auto source = selectedSources[remote ? 1 : 0];
        for (size_t i = 0; i < sidebarRows.size(); ++i) {
            int index = sidebarRows[i].source;
            if (index >= 0 && source == sourceEntries[index].first) {
                return (int) i;
            }
        }
        return 1;
    }

    bool BrowseVisible() const {
        if (showQueue || selectedPlaylist) {
            return false;
        }
        auto selected = selectedSources[remote ? 1 : 0];
        for (auto& entry : sourceEntries) {
            if (selected == entry.first && (entry.second == L"Audio CDs" || entry.second == L"Audio CD")) {
                return false;
            }
        }
        return true;
    }

    void LayoutBrowse() { Relayout(); }

    void RebuildSidebar() {
        int top = sidebar.GetTopIndex();
        std::vector<SidebarRow> nextRows;
        std::vector<std::wstring> labels;
        auto add = [&](const std::wstring& label, SidebarRow row) {
            nextRows.push_back(row);
            labels.push_back(label);
        };
        add(L"Library", { -1, -1, true });
        add(L"All tracks", {});
        add(L"Now Playing", {});
        add(L"Browse by source", { -1, -1, true });
        auto selectedSource = selectedSources[remote ? 1 : 0];
        for (size_t i = 0; i < sourceEntries.size(); ++i) {
            add(sourceEntries[i].second, { (int) i, -1, false });
            if (selectedSource && *selectedSource == sourceEntries[i].first) {
                for (size_t j = 0; j < playlists.size(); ++j) {
                    if (playlists[j].sourceId == selectedSource) {
                        add(L"    " + Wide(playlists[j].name), { -1, (int) j, false });
                    }
                }
            }
        }
        add(L"Playlists", { -1, -1, true });
        for (size_t i = 0; i < playlists.size(); ++i) {
            if (!selectedSource || !playlists[i].sourceId) {
                add(Wide(playlists[i].name), { -1, (int) i, false });
            }
        }
        auto matches = [&](size_t oldIndex, size_t newIndex) {
            if (oldIndex >= sidebarRows.size() || newIndex >= nextRows.size()) {
                return false;
            }
            const auto& before = sidebarRows[oldIndex];
            const auto& after = nextRows[newIndex];
            int length = sidebar.GetTextLen(static_cast<int>(oldIndex));
            if (length < 0) {
                return false;
            }
            std::wstring text(length + 1, L'\0');
            sidebar.GetText(static_cast<int>(oldIndex), text.data());
            text.resize(length);
            return before.source == after.source && before.playlist == after.playlist &&
                before.heading == after.heading && text == labels[newIndex];
        };
        size_t prefix = 0;
        while (prefix < sidebarRows.size() && prefix < nextRows.size() && matches(prefix, prefix)) {
            ++prefix;
        }
        size_t suffix = 0;
        while (suffix < sidebarRows.size() - prefix && suffix < nextRows.size() - prefix &&
            matches(sidebarRows.size() - suffix - 1, nextRows.size() - suffix - 1))
        {
            ++suffix;
        }
        bool unchanged = prefix == sidebarRows.size() && prefix == nextRows.size();
        /* A failed or partially constructed list must be rebuilt from the actual control state. */
        if (sidebar.GetCount() != static_cast<int>(sidebarRows.size())) {
            prefix = suffix = 0;
            unchanged = false;
        }
        if (unchanged) {
            sidebarRows = std::move(nextRows);
            int active = ActiveRow();
            if (sidebar.GetCurSel() != active) {
                sidebar.SetCurSel(active);
            }
            return;
        }
        sidebar.SetRedraw(FALSE);
        hoverSidebarRow = dropPlaylistRow = -1;
        while (sidebar.GetCount() > static_cast<int>(prefix + suffix)) {
            sidebar.DeleteString(static_cast<int>(prefix));
        }
        sidebarRows = std::move(nextRows);
        for (size_t i = prefix; i < labels.size() - suffix; ++i) {
            sidebar.InsertString(static_cast<int>(i), labels[i].c_str());
        }
        sidebar.SetCurSel(ActiveRow());
        if (top >= 0 && top < sidebar.GetCount()) {
            sidebar.SetTopIndex(top);
        }
        sidebar.SetRedraw(TRUE);
        RECT changed {};
        sidebar.GetClientRect(&changed);
        RECT first {};
        if (sidebar.GetItemRect(static_cast<int>(prefix), &first) != LB_ERR) {
            changed.top = std::max(changed.top, first.top);
        }
        sidebar.InvalidateRect(&changed, FALSE);
    }

    LRESULT OnSidebar(WORD, WORD, HWND, BOOL&) {

        int row = sidebar.GetCurSel();
        if (!catalog || row < 0 || size_t(row) >= sidebarRows.size() || IsSidebarHeading(row)) {
            sidebar.SetCurSel(ActiveRow());
            return 0;
        }
        try {
            // A playlist load is asynchronous. Retire its predecessor before changing the edit target.
            ClearDisplayedResult();
            visibleQueue.reset();
            trackList.manualColumn = -1;
            if (row == 2) {
                selectedPlaylist = 0;
                showQueue = true;
                RefreshQueue();
            }
            else if (PlaylistIndex(row) >= 0) {
                showQueue = false;
                selectedPlaylist = playlists.at(PlaylistIndex(row)).id;
                OpenSelectedPlaylist();
            }
            else {
                auto source = row == 1 ? std::optional<int32_t> {}
                                       : std::optional<int32_t> { sourceEntries.at(sidebarRows[row].source).first };
                if (source) {
                    catalog->SelectSources({ *source });
                }
                else {
                    catalog->ClearScope();
                }
                const bool sourceChanged = selectedSources[remote ? 1 : 0] != source;
                selectedSources[remote ? 1 : 0] = source;
                selectedPlaylist = 0;
                showQueue = false;
                categories.constraints.clear();
                KillTimer(1);
                ++categories.categoryGeneration;
                ++playlistTicket;
                if (sourceChanged) {
                    // Global playlists remain valid while the new scoped list is loading.
                    playlists.erase(std::remove_if(playlists.begin(), playlists.end(),
                                        [](const auto& playlist) {
                                            return playlist.sourceId.has_value();
                                        }),
                        playlists.end());
                    RebuildSidebar();
                }
                pendingSourceRefresh = true;
                Refresh();
            }

            LayoutBrowse();
        }
        catch (const api::Error& error) {
            sidebar.SetCurSel(ActiveRow());
            Report(error.Result());
        }
        return 0;
    }
    LRESULT OnPrevious(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_PREVIOUS));
        return 0;
    }
    LRESULT OnPlayPause(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_TOGGLE_PAUSE));
        return 0;
    }
    LRESULT OnStop(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_STOP));
        return 0;
    }
    LRESULT OnNext(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_NEXT));
        return 0;
    }
    LRESULT OnScan(WORD, WORD, HWND, BOOL&) {
        Report(indexer->Schedule(MC_INDEXER_SCAN_LOCAL));
        return 0;
    }
    LRESULT OnCancelScan(WORD, WORD, HWND, BOOL&) {
        Report(indexer->Cancel());
        return 0;
    }
    LRESULT OnShuffle(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_TOGGLE_SHUFFLE));
        return 0;
    }
    LRESULT OnRepeat(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_TOGGLE_REPEAT));
        return 0;
    }
    LRESULT OnMute(WORD, WORD, HWND, BOOL&) {
        Report(playback->Control(MC_PLAYBACK_TOGGLE_MUTE));
        return 0;
    }

    LRESULT OnTransportDraw(int, LPNMHDR header, BOOL&) {
        return DrawTransportBar(*reinterpret_cast<NMCUSTOMDRAW*>(header));
    }
    LRESULT OnScroll(UINT, WPARAM event, LPARAM control, BOOL&) {
        if (control) {
            ::InvalidateRect((HWND) control, nullptr, FALSE);
        }
        if (!playback) {
            return 0;
        }
        if ((HWND) control == transport.position.m_hWnd) {
            auto snapshot = playback->Snapshot();
            if (snapshot && snapshot->duration > 0) {
                double target = snapshot->duration * transport.position.GetPos() / 1000.0;
                if (LOWORD(event) == TB_THUMBTRACK) {
                    transport.elapsed.SetWindowText(PlaybackPanel::Time(target).c_str());
                }
                else {
                    Report(playback->Control(MC_PLAYBACK_SET_POSITION, target));
                }
            }
        }
        else if ((HWND) control == transport.volume.m_hWnd) {
            Report(playback->Control(MC_PLAYBACK_SET_VOLUME, (100 - transport.volume.GetPos()) / 100.0));
        }
        return 0;
    }

    LRESULT OnContextMenu(UINT, WPARAM control, LPARAM coordinates, BOOL&) {
        POINT point { GET_X_LPARAM(coordinates), GET_Y_LPARAM(coordinates) };
        bool keyboard = point.x == -1 && point.y == -1;
        if ((HWND) control == sidebar) {
            int row = sidebar.GetCurSel();
            if (keyboard) {
                RECT r {};
                sidebar.GetItemRect(row, &r);
                point = { r.left + 12, r.bottom };
                sidebar.ClientToScreen(&point);
            }
            else {
                POINT local = point;
                sidebar.ScreenToClient(&local);
                auto hit = sidebar.SendMessage(LB_ITEMFROMPOINT, 0, MAKELPARAM(local.x, local.y));
                row = HIWORD(hit) ? -1 : LOWORD(hit);
                RECT r {};
                if (row >= 0 && (sidebar.GetItemRect(row, &r) == LB_ERR || !PtInRect(&r, local))) {
                    row = -1;
                }
            }
            int index = PlaylistIndex(row);
            int64_t target = index >= 0 && (size_t) index < playlists.size() ? playlists[index].id : 0;
            HMENU popup = CreatePopupMenu();
            AppendMenuW(popup, MF_STRING, IDM_CREATE_PLAYLIST, L"New playlist...");
            if (target) {
                AppendMenuW(popup, MF_STRING, IDM_RENAME_PLAYLIST, L"Rename playlist...");
                AppendMenuW(popup, MF_STRING, IDM_DELETE_PLAYLIST, L"Delete playlist...");
            }
            auto ticket = collectionTicket;
            int command = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, m_hWnd, nullptr);
            DestroyMenu(popup);
            if (command && ticket == collectionTicket) {
                PlaylistCommand(command, target);
            }
            return 0;
        }
        if ((HWND) control != trackList.control.m_hWnd || !trackList.window || !playback) {
            return 0;
        }
        int row = trackList.control.GetNextItem(-1, LVNI_SELECTED);
        if (!keyboard) {
            LVHITTESTINFO hit {};
            hit.pt = point;
            trackList.control.ScreenToClient(&hit.pt);
            row = trackList.control.HitTest(&hit);
        }
        if (row < 0 || (size_t) row >= trackList.window->Result().Size()) {
            return 0;
        }
        if (keyboard) {
            RECT r {};
            trackList.control.GetItemRect(row, &r, LVIR_BOUNDS);
            point = { r.left + 12, r.bottom };
            trackList.control.ClientToScreen(&point);
        }
        auto revision = trackList.generation;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Play");
        {
            AppendMenuW(menu, MF_STRING, 2, L"Play next");
            AppendMenuW(menu, MF_STRING, 3, L"Add to queue");
        }
        if (showQueue || selectedPlaylist) {
            AppendMenuW(menu, MF_STRING, 4, showQueue ? L"Remove from queue" : L"Remove from playlist");
            if (row > 0) {
                AppendMenuW(menu, MF_STRING, 5, L"Move up");
            }
            if ((size_t) (row + 1) < trackList.window->Result().Size()) {
                AppendMenuW(menu, MF_STRING, 6, L"Move down");
            }
        }
        auto targets = playlists;
        if (!showQueue && !targets.empty()) {
            auto submenu = CreatePopupMenu();
            for (size_t i = 0; i < targets.size(); ++i) {
                AppendMenuW(submenu, MF_STRING | (Compatible(row, targets[i]) ? MF_ENABLED : MF_GRAYED), 1000 + i,
                    Wide(targets[i].name).c_str());
            }
            AppendMenuW(menu, MF_POPUP, (UINT_PTR) submenu, L"Add to playlist");
        }
        auto action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, m_hWnd, nullptr);
        DestroyMenu(menu);
        if (revision != trackList.generation || !trackList.window) {
            return 0;
        }
        try {
            if (action >= 1000 && (size_t) (action - 1000) < targets.size()) {
                AppendRow(row, targets[action - 1000]);
            }
            if (action == 1) {
                if (showQueue && visibleQueue) {
                    Report(playback->PlayQueueRow(*visibleQueue, trackList.SourceRow(row)));
                }
                else {
                    Report(playback->Play(trackList.window->Result(), trackList.SourceRow(row)));
                }
            }
            if (action == 2 || action == 3) {
                auto track = trackList.window->Result().Track(trackList.SourceRow(row));
                Report(playback->UseTrack(track, action == 2 ? MC_PLAYBACK_TRACK_PLAY_NEXT : MC_PLAYBACK_TRACK_APPEND));
            }
            if (action == 4) {
                EditRow(row, -1);
            }
            if (action == 5) {
                EditRow(row, row - 1);
            }
            if (action == 6) {
                EditRow(row, row + 1);
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    LRESULT OnFolders(WORD, WORD, HWND, BOOL&) {
        ManageFolders(m_hWnd, *indexer);
        return 0;
    }
    LRESULT OnStripe(int, LPNMHDR hdr, BOOL&) {
        auto* draw = reinterpret_cast<NMLVCUSTOMDRAW*>(hdr);
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
            return CDRF_NOTIFYITEMDRAW;
        }
        if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
            CListViewCtrl list(hdr->hwndFrom);
            int row = (int) draw->nmcd.dwItemSpec;
            RECT line {}, client {};
            if (!list.GetItemRect(row, &line, LVIR_BOUNDS)) {
                return CDRF_DODEFAULT;
            }
            list.GetClientRect(&client);
            line.left = 0;
            line.right = client.right;
            bool selected = (list.GetItemState(row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
            bool playing = false;
            if (hdr->idFrom == Tracks) {
                playing = transport.playingId && trackList.window && (size_t) row < trackList.window->Result().Size() &&
                    trackList.window->Result().Id(trackList.SourceRow(row)) == transport.playingId;
            }
            else if (row > 0) {
                auto& name = hdr->idFrom == Artists ? transport.playingArtist
                    : hdr->idFrom == Albums         ? transport.playingAlbum
                                                    : transport.playingGenre;
                auto field = hdr->idFrom == Artists ? CategoryField::Artist
                    : hdr->idFrom == Albums         ? CategoryField::Album
                                                    : CategoryField::Genre;
                const auto* value = categories.Entry(field, row);
                playing = value && !name.empty() && value->value == name;
            }
            HDC dc = draw->nmcd.hdc;
            auto bg = selected ? RGB(210, 207, 199) : row % 2 ? RGB(244, 244, 244) : RGB(255, 255, 255);
            SetDCBrushColor(dc, bg);
            FillRect(dc, &line, (HBRUSH) GetStockObject(DC_BRUSH));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(22, 22, 22));
            auto savedFont = SelectObject(dc, playing ? boldFont : regularFont);
            auto header = list.GetHeader();
            for (int column = 0; column < header.GetItemCount(); ++column) {
                RECT cell {};
                header.GetItemRect(column, &cell);
                ::MapWindowPoints(header, list, (POINT*) &cell, 2);
                cell.top = line.top;
                cell.bottom = line.bottom;
                cell.left += 4;
                cell.right -= 3;
                wchar_t label[1024] {};
                if (hdr->idFrom == Tracks) {
                    list.GetItemText(row, column, label, 1024);
                }
                else {
                    NMLVDISPINFOW info {};
                    info.hdr = *hdr;
                    info.item.mask = LVIF_TEXT;
                    info.item.iItem = row;
                    info.item.iSubItem = column;
                    info.item.pszText = label;
                    info.item.cchTextMax = static_cast<int>(std::size(label));
                    BOOL handled = FALSE;
                    OnCategoryDisplayInfo(0, &info.hdr, handled);
                }
                DrawTextW(dc, label, -1, &cell, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
            if (selected && ::GetFocus() == list && list.GetItemState(row, LVIS_FOCUSED) &&
                !(list.SendMessage(WM_QUERYUISTATE) & UISF_HIDEFOCUS))
            {
                DrawFocusRect(dc, &line);
            }
            if (hdr->idFrom == Tracks && row == dropTrackRow) {
                RECT marker = line;
                if (dropAfter) {
                    marker.top = marker.bottom - Scale(2);
                }
                else {
                    marker.bottom = marker.top + Scale(2);
                }
                SetDCBrushColor(dc, RGB(20, 40, 84));
                FillRect(dc, &marker, (HBRUSH) GetStockObject(DC_BRUSH));
            }
            SelectObject(dc, savedFont);
            return CDRF_SKIPDEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    LRESULT OnCategoryDisplayInfo(int, LPNMHDR header, BOOL&) {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);
        if (!(info->item.mask & LVIF_TEXT) || info->item.iItem < 0) {
            return 0;
        }
        auto field = header->idFrom == Genres ? CategoryField::Genre
            : header->idFrom == Artists       ? CategoryField::Artist
                                              : CategoryField::Album;
        std::wstring label;
        if (info->item.iItem == 0) {
            label = header->idFrom == Genres ? L"All Genres"
                : header->idFrom == Artists  ? L"All Artists"
                                             : L"All Albums";
        }
        else if (const auto* entry = categories.Entry(field, info->item.iItem)) {
            label = Wide(entry->value);
            if (label.find_first_not_of(L" \t\n\r\f\v") == std::wstring::npos) {
                label = L"Unknown";
            }
        }
        else {
            label = L"...";
            RequestCategoryPages();
        }
        wcsncpy_s(info->item.pszText, info->item.cchTextMax, label.c_str(), _TRUNCATE);
        return 0;
    }

    LRESULT OnDisplayInfo(int, LPNMHDR header, BOOL&) {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);
        if (!(info->item.mask & LVIF_TEXT) || !trackList.window) {
            return 0;
        }
        auto text = trackList.CellText(info->item.iItem, info->item.iSubItem);
        wcsncpy_s(info->item.pszText, info->item.cchTextMax, text.c_str(), _TRUNCATE);
        if (!trackList.DisplayRow(info->item.iItem)) {
            RequestVisible();
        }
        return 0;
    }

    LRESULT OnCacheHint(int, LPNMHDR, BOOL&) {
        RequestVisible();
        return 0;
    }
    LRESULT OnCategoryCacheHint(int, LPNMHDR, BOOL&) {
        RequestCategoryPages();
        return 0;
    }
    void RequestCategoryPages() {
        if (!categoryPagesQueued) {
            categoryPagesQueued = PostMessage(LoadCategoryPages) != FALSE;
        }
    }
    LRESULT OnLoadCategoryPages(UINT, WPARAM, LPARAM, BOOL&) {
        categoryPagesQueued = false;
        categories.LoadVisible();
        return 0;
    }
    void RequestVisible() {
        if (!visibleQueued) {
            visibleQueued = PostMessage(LoadVisible) != FALSE;
        }
    }
    LRESULT OnLoadVisible(UINT, WPARAM, LPARAM, BOOL&) {
        visibleQueued = false;
        auto result = trackList.LoadVisible();
        if (result != MC_OK && result != MC_ERROR_BUSY && result != MC_ERROR_QUEUE_FULL) {
            Report(result);
        }
        return 0;
    }

    LRESULT OnActivate(int, LPNMHDR, BOOL&) {
        PlaySelection();
        return 0;
    }
    LRESULT OnKeyDown(int, LPNMHDR header, BOOL&) {
        if (reinterpret_cast<NMLVKEYDOWN*>(header)->wVKey == VK_RETURN) {
            PlaySelection();
        }
        return 0;
    }

    LRESULT OnColumnClick(int, LPNMHDR header, BOOL&) {
        int column = reinterpret_cast<NMLISTVIEW*>(header)->iSubItem;
        if (!trackList.SelectSort(column, showQueue || selectedPlaylist)) {
            return 0;
        }
        if (showQueue) {
            visibleQueue.reset();
            RefreshQueue();
        }
        else if (selectedPlaylist) {
            OpenSelectedPlaylist();
        }
        else {
            Refresh();
        }
        return 0;
    }

    LRESULT OnCategoryChanged(int, LPNMHDR header, BOOL&) {
        if (categories.updatingCategories || showQueue || selectedPlaylist) {
            return 0;
        }
        auto* change = reinterpret_cast<NMLISTVIEW*>(header);
        if (!(change->uChanged & LVIF_STATE) || (change->uOldState & LVIS_SELECTED) ||
            !(change->uNewState & LVIS_SELECTED))
        {
            return 0;
        }
        CategoryField field = header->idFrom == Genres ? CategoryField::Genre
            : header->idFrom == Artists                ? CategoryField::Artist
                                                       : CategoryField::Album;
        if (!categories.Select(field, change->iItem)) {
            return 0;
        }
        trackList.ResetLibrarySort();
        RefreshCategories();
        Refresh();
        return 0;
    }

private:
    void RefreshCategories() {
        if (!musikcore || !catalog) {
            return;
        }
        int length = search.GetWindowTextLength();
        std::wstring input(length + 1, L'\0');
        search.GetWindowText(input.data(), length + 1);
        input.resize(length);
        categories.Refresh(
            *musikcore, *catalog, Utf8(input),
            [this](mc_result error) {
                Report(error);
            },
            [this] {
                SetTimer(CategoryRetryTimer, 250);
            });
    }

    void Relayout() {
        RECT rect {};
        GetClientRect(&rect);
        SendMessage(WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    }
    void ApplyDividerExtent() {
        if (!pendingDividerExtent || !draggingDivider) {
            return;
        }
        int& current = draggingDivider == 1 ? frameLayout.sideWidth : frameLayout.categoryHeight;
        int next = *pendingDividerExtent;
        pendingDividerExtent.reset();
        if (current == next) {
            return;
        }
        current = next;
        Relayout();
        if (draggingDivider == 2) {
            for (auto* list : { &categories.genres, &categories.artists, &categories.albums, &trackList.control }) {
                list->Invalidate(FALSE);
            }
        }
    }
    LRESULT OnCoverReady(UINT, WPARAM, LPARAM, BOOL&) {
        const bool hadCover = cover.Available();
        cover.Complete(coverView);
        if (hadCover != cover.Available()) {
            Relayout();
        }
        return 0;
    }
    void ReadCover() {
        const bool hadCover = cover.Available();
        try {
            cover.Read(*musikcore, *playback, coverView,
                remote ? Utf8(server.host) + ":" + std::to_string(server.metadata) : "local");
            if (hadCover) {
                Relayout();
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void UpdatePlayback() {
        if (!playback) {
            return;
        }
        try {
            auto previousId = transport.playingId;
            transport.Update(*playback, m_hWnd, status);
            if (transport.playingId != previousId) {
                for (auto* list : { &trackList.control, &categories.artists, &categories.albums, &categories.genres }) {
                    list->Invalidate(FALSE);
                }
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void PlaySelection() {
        int row = trackList.control.GetNextItem(-1, LVNI_SELECTED);
        if (row < 0 || !trackList.window) {
            return;
        }
        if (showQueue) {
            if (visibleQueue) {
                Report(playback->PlayQueueRow(*visibleQueue, trackList.SourceRow(row)));
            }
        }
        else {
            Report(playback->Play(trackList.window->Result(), trackList.SourceRow(row)));
        }
    }

    void Refresh() {
        if (!musikcore || showQueue || selectedPlaylist) {
            return;
        }
        int length = search.GetWindowTextLength();
        std::wstring input(length + 1, L'\0');
        search.GetWindowText(input.data(), length + 1);
        input.resize(length);
        auto text = Utf8(input);
        auto version = ++trackList.generation;
        try {
            api::TrackSearch query;
            query.filter.trackFilter = text;
            query.order = trackList.order;
            query.filter.selections = categories.constraints;

            api::OpenTrackSearch(*musikcore, *catalog, query,
                [this, version](mc_result result, api::TrackResult found, std::string_view) {
                    if (version != trackList.generation) {
                        return;
                    }
                    if (result != MC_OK) {
                        Report(result);
                        FinishSourceRefresh();
                        return;
                    }
                    const bool reverseSearch = trackList.reverseOrder && trackList.sortColumn != 0;
                    if (!reverseSearch) {
                        SetResult(std::move(found));
                        FinishSourceRefresh();
                        return;
                    }
                    std::vector<int64_t> ids;
                    ids.reserve(found.Size());
                    for (size_t i = 0; i < found.Size(); ++i) {
                        ids.push_back(found.Id(i));
                    }
                    std::reverse(ids.begin(), ids.end());
                    SetResult(api::MakeTrackResult(*catalog, ids.data(), ids.size()));
                    FinishSourceRefresh();
                });
        }
        catch (const api::Error& error) {
            Report(error.Result());
            FinishSourceRefresh();
        }
    }

    void RefreshPlaylists() {
        if (!musikcore) {
            return;
        }
        try {
            auto ticket = ++playlistTicket;

            api::ListPlaylists(*musikcore, *catalog,
                [this, ticket](mc_result result, std::vector<api::PlaylistEntry> entries, std::string_view) {
                    if (closing || ticket != playlistTicket) {
                        return;
                    }
                    if (result != MC_OK) {
                        Report(result);
                        return;
                    }
                    playlists = std::move(entries);
                    if (selectedPlaylist &&
                        std::none_of(playlists.begin(), playlists.end(),
                            [this](auto& p) {
                                return p.id == selectedPlaylist;
                            }))
                    {
                        ClearDisplayedResult();
                        selectedPlaylist = 0;
                        search.EnableWindow(TRUE);
                        Refresh();
                        LayoutBrowse();
                    }
                    RebuildSidebar();
                });
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void OpenSelectedPlaylist() {
        auto version = ++trackList.generation;
        try {
            api::OpenPlaylist(*musikcore, *catalog, selectedPlaylist,
                [this, version](mc_result result, api::TrackResult found, std::string_view) {
                    if (version != trackList.generation) {
                        return;
                    }
                    if (result != MC_OK) {
                        Report(result);
                        return;
                    }
                    SetResult(std::move(found));
                });
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void RefreshQueue() {
        try {
            auto queue = playback->Queue();
            if (queue) {
                if (visibleQueue && trackList.window && visibleQueue->SameRows(*queue)) {
                    visibleQueue = std::move(queue);
                    return;
                }
                ++trackList.generation;
                visibleQueue = std::move(queue);
                SetResult(visibleQueue->Tracks());
            }
            else {
                ++trackList.generation;
                ResetSummary();
                trackList.window.reset();
                trackList.sortedRows = {};
                trackList.UpdateSortHeader(trackList.manualColumn, trackList.manualDescending);
                trackList.control.SetItemCountEx(0, 0);
                status.SetWindowText(L"Queue is empty");
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void ClearDisplayedResult() {
        pendingSourceRefresh = false;
        ++trackList.generation;
        ResetSummary();
        trackList.window.reset();
        trackList.sortedRows = {};
        trackList.control.SetItemCountEx(0, 0);
        status.SetWindowText(L"");
    }

    void ResetSummary() {
        KillTimer(4);
        if (musikcore) {
            summary.Reset(*musikcore);
        }
    }
    void FinishSourceRefresh() {
        if (!pendingSourceRefresh) {
            return;
        }
        pendingSourceRefresh = false;
        RefreshCategories();
        RefreshPlaylists();
    }
    void SetResult(api::TrackResult found) {
        InstallResult(std::move(found));
        const bool manual = showQueue || selectedPlaylist;
        trackList.ApplySort(
            *musikcore, manual,
            [this](std::vector<int64_t> ids) {
                InstallResult(api::MakeTrackResult(*catalog, ids.data(), ids.size()));
            },
            [this](mc_result error) {
                Report(error);
            });
    }

    void InstallResult(api::TrackResult found) {
        trackList.sortedRows = {};
        ResetSummary();
        auto count = found.Size();
        trackList.Install(*musikcore, std::move(found), [this](mc_result error) {
            Report(error);
        });
        auto message = summary.Caption(count);
        if (count) {
            SetTimer(4, 350);
        }
        status.SetWindowText(message.c_str());
        // Submit the visible page before lower-priority category and playlist work.
        auto result = trackList.LoadVisible();
        if (result != MC_OK && result != MC_ERROR_BUSY && result != MC_ERROR_QUEUE_FULL) {
            Report(result);
        }
        RequestVisible();
    }

    void Report(mc_result result) {
        if (result != MC_OK) {
            auto message = L"musikcore error " + std::to_wstring(result);
            activityLog.Append(message);
            status.SetWindowText(message.c_str());
        }
    }

    Server server;
    std::optional<Server> connectionDraft;
    ActivityLog activityLog;
    std::optional<int32_t> selectedSources[2];
    std::shared_ptr<api::RemoteSession> remote;
    unsigned connectionTicket = 0, collectionTicket = 0;
    std::optional<api::PlayQueue> visibleQueue;
    bool writePending = false;
    int draggingDivider = 0, dragRow = -1;
    static constexpr UINT DividerTimer = 6;
    static constexpr UINT CategoryRetryTimer = 7;
    bool dividerTimerPending = false;
    std::optional<int> pendingDividerExtent;
    size_t dragVersion = 0;
    PlaybackPanel transport;
    bool visibleQueued = false, categoryPagesQueued = false;
    FrameLayout frameLayout;
    DockPane docking = DockPane::None;
    DockPane pendingDock = DockPane::None;
    int pendingCategory = -1;
    POINT dragOrigin {};
    int categoryDrag = -1;
    int categoryHover = -1;
    CStatic dockTargets[2];
    CStatic dockDragLabel;
    std::optional<bool> dockHover;
    bool showGenres = true;
    HFONT regularFont = nullptr, boldFont = nullptr;
    ResultSummary summary;
    Artwork cover;
    CStatic coverView;
    bool closing = false;
    size_t playlistTicket = 0;
    std::optional<api::Library> catalog;
    SidebarIcons sidebarIcons;
    int dropPlaylistRow = -1, dropTrackRow = -1;
    bool dropAfter = false;
    int hoverSidebarRow = -1;
    CListBox sidebar;
    std::vector<std::pair<int32_t, std::wstring>> sourceEntries;
    std::vector<SidebarRow> sidebarRows;
    CButton settingsButton, eqButton, visualsButton;
    CButton localChoice, remoteChoice, newPlaylist;
    bool connecting = false;
    CEdit search;
    TrackList trackList;
    CButton folders, scan, cancelScan;
    CStatic dividerGuide, status;
    std::unique_ptr<api::Context> musikcore;
    std::unique_ptr<api::Playback> playback;
    std::unique_ptr<api::Indexer> indexer;
    bool showQueue = false;
    bool pendingSourceRefresh = false;
    int64_t selectedPlaylist = 0;
    std::vector<api::PlaylistEntry> playlists;
    CategoryBrowser categories;
};

int RunMainWindow(int show, bool indexer, std::wstring remoteHost) {
    MainWindow window;
    if (!window.Create(nullptr, CWindow::rcDefault, L"musikcube", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN)) {
        return 1;
    }
    window.ResizeClient(1000, 650);
    window.ShowWindow(show);
    if (indexer) {
        window.PostMessage(WM_COMMAND, MainWindow::Folders);
    }
    if (!remoteHost.empty()) {
        window.ConnectHost(std::move(remoteHost));
    }
    MSG message {};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE && window.CancelDrag()) {
            continue;
        }
        if (message.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0) {
            if (message.wParam == VK_ADD || message.wParam == VK_OEM_PLUS) {
                window.Zoom(10);
                continue;
            }
            if (message.wParam == VK_SUBTRACT || message.wParam == VK_OEM_MINUS) {
                window.Zoom(-10);
                continue;
            }
            if (message.wParam == '0') {
                window.Zoom(0);
                continue;
            }
        }
        if (message.message == WM_KEYDOWN && message.wParam == 'F' && (GetKeyState(VK_CONTROL) < 0)) {
            auto input = window.GetDlgItem(MainWindow::Search);
            input.SetFocus();
            input.SendMessage(EM_SETSEL, 0, -1);
            continue;
        }
        TranslateMessage(&message);
        DispatchMessage(&message);
    }
    return (int) message.wParam;
}
