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
#include "spectrum.h"
#include "transport-bar.h"
#include "dialogs.h"
#include "resources.h"
#include "server.h"
#include "artwork.h"
#include <shlwapi.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include "categories.h"
#include <unordered_set>

class MainWindow : public CWindowImpl<MainWindow> {
public:
    DECLARE_WND_CLASS(L"MusikcubeWtl")
    enum { Search = 100, Tracks, Sidebar, Previous, PlayPause, Stop, Next, Folders, Scan, CancelScan,
        Shuffle, Repeat, Mute, Position, Volume, Artists, Albums, Sources, Genres, Wake = WM_APP + 1, LoadVisible };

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
        COMMAND_RANGE_HANDLER(2600,2601, OnLibraryChoice)
        COMMAND_HANDLER(Search, EN_CHANGE, OnSearchChanged)
        COMMAND_HANDLER(Sidebar, LBN_SELCHANGE, OnSidebar)
        COMMAND_RANGE_HANDLER(2250,2251, OnCollection)
        COMMAND_RANGE_HANDLER(2620,2622, OnTools)
        COMMAND_ID_HANDLER(2500, OnSettings)
        COMMAND_RANGE_HANDLER(2420,2421, OnView)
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
        NOTIFY_HANDLER(Tracks, LVN_ODCACHEHINT, OnCacheHint)
        NOTIFY_HANDLER(Tracks, NM_DBLCLK, OnActivate)
        NOTIFY_HANDLER(Tracks, LVN_KEYDOWN, OnKeyDown)
        NOTIFY_HANDLER(Tracks, LVN_COLUMNCLICK, OnColumnClick)
        NOTIFY_HANDLER(Artists, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Albums, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Genres, LVN_ITEMCHANGED, OnCategoryChanged)
    END_MSG_MAP()

    void ApplyCaptionTheme() {
        DWORD light = 1;
        DWORD bytes = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
        HIGHCONTRASTW contrast{sizeof(contrast)};
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        BOOL dark = !light && !(contrast.dwFlags & HCF_HIGHCONTRASTON);
        if (FAILED(DwmSetWindowAttribute(m_hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark))))
            DwmSetWindowAttribute(m_hWnd, 19, &dark, sizeof(dark)); // Earlier Windows 10 builds.
    }
    LRESULT OnTheme(UINT, WPARAM, LPARAM, BOOL& handled) {
        ApplyCaptionTheme();
        handled = FALSE;
        return 0;
    }
    LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
        ApplyCaptionTheme();
        sidebar.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP |
            LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, 0, Sidebar);
        SetWindowSubclass(sidebar,SidebarInput,1,(DWORD_PTR)this);
        RebuildSidebar();
        SetIcon(Icon(2613,16),FALSE);
        SetIcon(Icon(2613,32),TRUE);
        DWORD buttonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_ICON;
        settingsButton.Create(m_hWnd, rcDefault, L"Settings", buttonStyle, 0, 2620);
        eqButton.Create(m_hWnd, rcDefault, L"Equalizer", buttonStyle, 0, 2621);
        visualsButton.Create(m_hWnd, rcDefault, L"Visualizers", buttonStyle, 0, 2622);
        const DWORD toggleStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_RADIOBUTTON | BS_PUSHLIKE;
        localChoice.Create(m_hWnd, CWindow::rcDefault, L"Local", toggleStyle | WS_GROUP, 0, 2600);
        remoteChoice.Create(m_hWnd, CWindow::rcDefault, L"Remote", toggleStyle, 0, 2601);
        UpdateLibraryToggle();
        newPlaylist.Create(m_hWnd, CWindow::rcDefault, L"New playlist...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, IDM_CREATE_PLAYLIST);
        search.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, Search);
        search.SendMessage(EM_SETCUEBANNER, FALSE, (LPARAM) L"Search library");
        artistHeading.Create(m_hWnd, CWindow::rcDefault, L"Artists", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
        albumHeading.Create(m_hWnd, CWindow::rcDefault, L"Albums", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
        artists.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, 0, Artists);
        albums.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, 0, Albums);
        artists.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        albums.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        genreHeading.Create(m_hWnd,CWindow::rcDefault,L"Genres",WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_NOPREFIX);
        genres.Create(m_hWnd,CWindow::rcDefault,nullptr,artists.GetStyle(),0,Genres);
        genres.SetExtendedListViewStyle(artists.GetExtendedListViewStyle());
        genres.InsertColumn(0,L"Genre",LVCFMT_LEFT,150);
        artists.InsertColumn(0, L"Artist", LVCFMT_LEFT, 300);
        albums.InsertColumn(0, L"Album", LVCFMT_LEFT, 300);
        tracks.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS, 0, Tracks);
        tracks.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
        tracks.InsertColumn(0, L"#", LVCFMT_LEFT, 55);
        tracks.InsertColumn(1, L"Title", LVCFMT_LEFT, 220);
        tracks.InsertColumn(2, L"Artist", LVCFMT_LEFT, 150);
        tracks.InsertColumn(3, L"Album", LVCFMT_LEFT, 150);
        tracks.InsertColumn(4, L"Genre", LVCFMT_LEFT, 100);
        tracks.InsertColumn(5, L"Time", LVCFMT_LEFT, 65);
        tracks.InsertColumn(6, L"Rating", LVCFMT_LEFT, 60);
        int columnOrder[] = {1, 2, 3, 5, 0, 4, 6};
        tracks.SetColumnOrderArray(7, columnOrder);
        previous.Create(m_hWnd, CWindow::rcDefault, L"Prev", buttonStyle, 0, Previous);
        playPause.Create(m_hWnd, CWindow::rcDefault, L"Play", buttonStyle, 0, PlayPause);
        stop.Create(m_hWnd, CWindow::rcDefault, L"Stop", buttonStyle, 0, Stop);
        next.Create(m_hWnd, CWindow::rcDefault, L"Next", buttonStyle, 0, Next);
        folders.Create(m_hWnd, CWindow::rcDefault, L"Add music folder...", WS_CHILD, 0, Folders);
        scan.Create(m_hWnd, CWindow::rcDefault, L"Scan", WS_CHILD, 0, Scan);
        cancelScan.Create(m_hWnd, CWindow::rcDefault, L"Stop scan", WS_CHILD, 0, CancelScan);
        shuffle.Create(m_hWnd, CWindow::rcDefault, L"Shuffle", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Shuffle);
        repeat.Create(m_hWnd, CWindow::rcDefault, L"Repeat", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Repeat);
        mute.Create(m_hWnd, CWindow::rcDefault, L"Mute", buttonStyle | BS_CHECKBOX | BS_PUSHLIKE, 0, Mute);
        position.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Position);
        volume.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_VERT | TBS_NOTICKS, 0, Volume);
        coverView.Create(m_hWnd,CWindow::rcDefault,nullptr,WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,2401);
        elapsed.Create(m_hWnd,CWindow::rcDefault,L"0:00",WS_VISIBLE|WS_CHILD|SS_LEFT|SS_CENTERIMAGE);
        durationLabel.Create(m_hWnd,CWindow::rcDefault,L"0:00",WS_VISIBLE|WS_CHILD|SS_RIGHT|SS_CENTERIMAGE);
        position.SetRange(0, 1000);
        volume.SetRange(0, 100);
        ConfigureTransportBar(position);
        ConfigureTransportBar(volume);
        nowPlaying.Create(m_hWnd, CWindow::rcDefault, L"Nothing playing", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS);
        credits.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS);
        status.Create(m_hWnd, CWindow::rcDefault, L"Opening library...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,0,2402);
        dividerGuide.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | SS_GRAYRECT);
        for (HWND child = ::GetWindow(m_hWnd,GW_CHILD); child; child = ::GetWindow(child,GW_HWNDNEXT))
            CWindow(child).ModifyStyle(0, WS_CLIPSIBLINGS);
        toolIcons.Attach(m_hWnd,{settingsButton,eqButton,visualsButton,shuffle,repeat,mute,previous,playPause,stop,next});
        SetFonts();

        try {
            mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
            options.flags = MC_CONTEXT_START_LOCAL;
            wchar_t dllPath[32768];
            auto module = GetModuleHandleW(L"musikcore.dll");
            auto length = module ? GetModuleFileNameW(module, dllPath, 32768) : 0;
            if (!length || length == 32768) throw std::runtime_error("Unable to locate musikcore.dll");
            auto pluginPath = (std::filesystem::path(dllPath).parent_path() / L"plugins").u8string();
            options.plugin_directory = { pluginPath.data(), pluginPath.size() };
            options.wakeup = [](void* user) { ::PostMessage(static_cast<MainWindow*>(user)->m_hWnd, Wake, 0, 0); };
            options.wakeup_user_data = this;
            server=LoadServer();
            musikcore = std::make_unique<api::Context>(options);
            playback = std::make_unique<api::Playback>(musikcore->GetPlayback());
            playback->SetChangedCallback([](void* user, mc_playback_event event) {
                auto* self = static_cast<MainWindow*>(user);
                self->UpdatePlayback();
                if (event == MC_PLAYBACK_CHANGED_TRACK) self->ReadCover();
            }, this);
            playback->SetQueueChangedCallback([](void* user) {
                auto* self = static_cast<MainWindow*>(user);
                if (self->showQueue) self->RefreshQueue();
            }, this);
            indexer = std::make_unique<api::Indexer>(*musikcore);
            indexer->SetCallback([](void* user, mc_indexer_event event, int updates) {
                auto* self = static_cast<MainWindow*>(user);
                auto text = L"Indexing: " + std::to_wstring(updates) + L" tracks processed";
                self->status.SetWindowText(text.c_str());
                if (event == MC_INDEXER_FINISHED || event == MC_INDEXER_CANCELLED) {
                    self->RefreshCategories();
                    self->Refresh();
                }
            }, this);
            api::SetPlaylistChangedCallback(*musikcore, [](void* user, mc_playlist_event, int64_t) {
                static_cast<MainWindow*>(user)->RefreshPlaylists();
            }, this);
            LoadCollection();
            UpdatePlayback();
            ReadCover();
        } catch (const std::exception& error) {
            MessageBoxA(m_hWnd, error.what(), "musikcore startup failed", MB_OK | MB_ICONERROR);
            return -1;
        }
        return 0;
    }

    LRESULT OnMinimum(UINT,WPARAM,LPARAM l,BOOL&) {
        auto* size=reinterpret_cast<MINMAXINFO*>(l);
        size->ptMinTrackSize={Scale(710),Scale(405)};
        return 0;
    }
    int Scale(int v) const { return MulDiv(v,(int)GetDpiForWindow(m_hWnd)*zoomPercent,9600); }
    void SetFonts() {
        LOGFONTW face{};
        face.lfHeight=-MulDiv(8,GetDpiForWindow(m_hWnd)*zoomPercent,7200);
        wcscpy_s(face.lfFaceName,L"Tahoma");
        HFONT oldRegular=regularFont, oldBold=boldFont;
        regularFont=CreateFontIndirectW(&face);
        face.lfWeight=FW_BOLD;
        boldFont=CreateFontIndirectW(&face);
        for (HWND control : { settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd, newPlaylist.m_hWnd, localChoice.m_hWnd, remoteChoice.m_hWnd, elapsed.m_hWnd,durationLabel.m_hWnd,sidebar.m_hWnd, search.m_hWnd, tracks.m_hWnd, previous.m_hWnd,
            playPause.m_hWnd, stop.m_hWnd, next.m_hWnd, folders.m_hWnd, scan.m_hWnd, cancelScan.m_hWnd,
            shuffle.m_hWnd, repeat.m_hWnd, mute.m_hWnd, nowPlaying.m_hWnd, credits.m_hWnd, status.m_hWnd,
            artists.m_hWnd, albums.m_hWnd, artistHeading.m_hWnd, albumHeading.m_hWnd }) {
            ::SendMessage(control, WM_SETFONT, (WPARAM) regularFont, TRUE);
        }
        for (auto control : {nowPlaying.m_hWnd,status.m_hWnd})
            ::SendMessage(control,WM_SETFONT,(WPARAM)boldFont,TRUE);
        genres.SetFont(regularFont);
        genreHeading.SetFont(regularFont);
        toolIcons.Resize(Scale(16));
        sidebar.SetItemHeight(0,Scale(26));
        if(oldRegular) DeleteObject(oldRegular);
        if(oldBold) DeleteObject(oldBold);
    }
    void Zoom(int delta) {
        zoomPercent=delta ? std::clamp(zoomPercent+delta,70,180) : 100;
        SetFonts(); previousTableWidth=0;
        RECT rc; GetClientRect(&rc); SendMessage(WM_SIZE,0,MAKELPARAM(rc.right,rc.bottom));
    }
    LRESULT OnDpi(UINT,WPARAM,LPARAM l,BOOL&) {
        SetFonts(); previousTableWidth=0;
        RECT* r=(RECT*)l;
        SetWindowPos(nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    LRESULT OnResizeStart(UINT, WPARAM, LPARAM, BOOL&) {
        resizing = true;
        return 0;
    }
    LRESULT OnResizeEnd(UINT, WPARAM, LPARAM, BOOL&) {
        resizing = false;
        KillTimer(5);
        layoutQueued = false;
        Relayout();
        return 0;
    }
    LRESULT OnSize(UINT, WPARAM, LPARAM value, BOOL&) {
        if (resizing && !applyingLayout) {
            if (!layoutQueued) {
                layoutQueued = true;
                SetTimer(5, 16);
            }
            return 0;
        }
        int width=MulDiv(LOWORD(value),9600,GetDpiForWindow(m_hWnd)*zoomPercent);
        int height=MulDiv(HIWORD(value),9600,GetDpiForWindow(m_hWnd)*zoomPercent);
        int side = std::clamp(sideWidth ? sideWidth : width * 17 / 100, 158, std::max(158,width/2));
        sidebarEdge = Scale(side + 6);
        auto layout = BeginDeferWindowPos(17);
        auto move = [&](HWND window, int x, int y, int w, int h) {
            if (layout) layout = ::DeferWindowPos(layout, window, nullptr, Scale(x), Scale(y), Scale(std::max(0,w)), Scale(std::max(0,h)), SWP_NOZORDER | SWP_NOACTIVATE);
        };
        int bottom = height - 62;
        auto iconRow = [&](std::initializer_list<HWND> buttons, int y) {
            const int count = static_cast<int>(buttons.size());
            const int spacing = Scale(2);
            const int left = Scale(4);
            const int usable = Scale(side - 2) - (count - 1) * spacing;
            int index = 0;
            for (HWND button : buttons) {
                int start = usable * index / count;
                int end = usable * (index + 1) / count;
                if (layout) layout = ::DeferWindowPos(layout,button,nullptr,left + start + index * spacing,
                    Scale(y),end - start,Scale(23),SWP_NOZORDER | SWP_NOACTIVATE);
                ++index;
            }
        };
        iconRow({settingsButton,eqButton,visualsButton},bottom-26);
        int x = side + 10;
        int area = std::max(0, width - x - 4);
        int left = area / (showGenres ? 3 : 2);
        int pane = std::clamp(facetHeight ? facetHeight : height / 5, 50, std::max(50,height/2));
        facetEdge = Scale(pane + 6);
        int half = (side - 2) / 2;
        move(localChoice, 4, 3, half, 22);
        move(remoteChoice, 4 + half, 3, side - 2 - half, 22);
        move(search, 4, 31, side - 2, 17);
        move(sidebar, 4, 54, side - 2, bottom - 107);
        move(newPlaylist, 4, bottom - 50, side - 2, 23);
        int artistX = showGenres ? x + left : x;
        int albumX = artistX + left;
        move(artistHeading, artistX, 3, left - 2, 17);
        move(albumHeading, albumX, 3, x + area - albumX, 17);
        move(genreHeading, x, 3, left - 2, 17);
        move(artists, artistX, 20, left - 2, pane - 17);
        move(albums, albumX, 20, x + area - albumX, pane - 17);
        move(genres,x,20,left - 2,pane - 17);
        pane=BrowseVisible()?pane:0;
        move(status, x, pane + 10, area, 26);
        move(tracks, x, pane + 37, area, bottom - pane - 39);
        iconRow({shuffle,repeat,mute},bottom+7);
        iconRow({previous,playPause,stop,next},bottom+32);
        int info = side + 10;
        int right = width - 27;
        if (cover.Available()) {
            move(coverView, right - 50, bottom + 5, 50, 50);
            right -= 55;
        } else {
            move(coverView, right, bottom, 0, 0);
        }
        move(nowPlaying, info, bottom + 5, right - info, 16);
        move(credits, info, bottom + 21, right - info, 15);
        move(elapsed, info, bottom + 35, 34, 22);
        move(position, info + 34, bottom + 35, right - info - 71, 22);
        move(durationLabel, right - 37, bottom + 35, 37, 22);
        move(volume, width - 24, bottom + 4, 22, 52);
        if (layout) EndDeferWindowPos(layout);
        for (auto* list : {&artists, &albums, &genres}) {
            RECT bounds{};
            list->GetWindowRect(&bounds);
            // Reserve the vertical scrollbar even while an asynchronous facet is empty.
            const int width = std::max(0, int(bounds.right - bounds.left) -
                GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(list->m_hWnd)) - Scale(4));
            if (list->GetColumnWidth(0) != width) list->SetColumnWidth(0, width);
        }
        if (!resizing && area != previousTableWidth) {
            tracks.SetRedraw(FALSE);
            int usable=std::max(Scale(350),Scale(area)-GetSystemMetrics(SM_CXVSCROLL)-4);
            int weights[]{6,30,19,19,10,7,9};
            for(int i=0;i<7;++i) tracks.SetColumnWidth(i,usable*weights[i]/100);
            previousTableWidth=area;
            tracks.SetRedraw(TRUE);
            tracks.RedrawWindow(nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        RequestVisible();
        return 0;
    }

    int DividerAt(POINT p) const {
        if (std::abs(p.x-sidebarEdge) <= Scale(4)) return 1;
        if (p.x > sidebarEdge && BrowseVisible() && std::abs(p.y-facetEdge) <= Scale(3)) return 2;
        return 0;
    }
    LRESULT OnDividerCursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
        POINT p{}; GetCursorPos(&p); ScreenToClient(&p);
        int divider = draggingDivider ? draggingDivider : ((HWND)child == m_hWnd ? DividerAt(p) : 0);
        if (!divider) { handled = FALSE; return 0; }
        SetCursor(LoadCursor(nullptr, divider == 1 ? IDC_SIZEWE : IDC_SIZENS));
        return TRUE;
    }
    LRESULT OnSplitter(UINT,WPARAM,LPARAM l,BOOL&) {
        draggingDivider = DividerAt({GET_X_LPARAM(l),GET_Y_LPARAM(l)});
        if (draggingDivider) { SetCapture(); PreviewDivider(l); }
        return 0;
    }
    struct DropTarget {
        int playlistRow = -1;
        int trackRow = -1;
        bool after = false;
    };
    DropTarget FindDropTarget(POINT point) {
        DropTarget target;
        if (dragRow < 0 || dragVersion != generation || !window || writePending) return target;
        ClientToScreen(&point);
        auto child = WindowFromPoint(point);
        if (child == sidebar && !showQueue) {
            sidebar.ScreenToClient(&point);
            int row = SidebarRowAt(point);
            int index = row - PlaylistStart();
            if (index >= 0 && size_t(index) < playlists.size() && Compatible(dragRow, playlists[index]))
                target.playlistRow = row;
        } else if (child == tracks && (showQueue || selectedPlaylist)) {
            tracks.ScreenToClient(&point);
            LVHITTESTINFO hit{};
            hit.pt = point;
            int row = tracks.HitTest(&hit);
            RECT bounds{};
            if (row >= 0 && tracks.GetItemRect(row, &bounds, LVIR_BOUNDS)) {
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
            if (previous >= 0) tracks.RedrawItems(previous, previous);
            if (dropTrackRow >= 0) tracks.RedrawItems(dropTrackRow, dropTrackRow);
        }
    }
    LRESULT OnMove(UINT, WPARAM, LPARAM l, BOOL&) {
        if (dragRow >= 0) {
            auto target = FindDropTarget({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            ShowDropTarget(target);
            SetCursor(LoadCursor(nullptr, target.playlistRow >= 0 || target.trackRow >= 0 ? IDC_ARROW : IDC_NO));
        }
        if (draggingDivider) PreviewDivider(l);
        return 0;
    }
    int PreviewDivider(LPARAM pointer) {
        RECT bounds{};
        GetClientRect(&bounds);
        auto logical = [&](int pixels) { return MulDiv(pixels,9600,GetDpiForWindow(m_hWnd)*zoomPercent); };
        int thickness = std::max(1, Scale(2));
        if (draggingDivider == 1) {
            int width = std::clamp(logical(GET_X_LPARAM(pointer))-6,158,std::max(158,logical(bounds.right)/2));
            dividerGuide.SetWindowPos(HWND_TOP,Scale(width+6)-thickness/2,Scale(3),thickness,
                std::max(0,int(bounds.bottom)-Scale(65)),SWP_NOACTIVATE | SWP_SHOWWINDOW);
            return width;
        }
        int height = std::clamp(logical(GET_Y_LPARAM(pointer))-6,50,std::max(50,logical(bounds.bottom)/2));
        int left = sidebarEdge+Scale(4);
        dividerGuide.SetWindowPos(HWND_TOP,left,Scale(height+6)-thickness/2,
            std::max(0,int(bounds.right)-left-Scale(4)),thickness,SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return height;
    }
    bool Compatible(size_t row,const api::PlaylistEntry& target) const {
        if(!target.sourceId) return true;
        if(!window) return false;
        auto view = DisplayRow(row);
        if(!view) return false;
        return view->Value(MC_TRACK_FIELD_SOURCE_ID)==std::to_string(*target.sourceId);
    }
    LRESULT OnTrackDrag(int,LPNMHDR header,BOOL&) {
        dragRow = reinterpret_cast<NMLISTVIEW*>(header)->iItem;
        dragVersion = generation;
        if (dragRow >= 0) SetCapture();
        return 0;
    }
    LRESULT OnLostCapture(UINT,WPARAM,LPARAM,BOOL&) {
        ShowDropTarget({});
        dragRow = -1;
        if (draggingDivider) dividerGuide.ShowWindow(SW_HIDE);
        draggingDivider = 0;
        return 0;
    }
    void EditRow(int from,int to) {
        if (!window || writePending || from<0 || (size_t)from>=window->Result().Size() || from==to) return;
        if (to>=0 && (size_t)to>=window->Result().Size()) return;
        from = static_cast<int>(SourceRow(from));
        if (to >= 0) {
            to = static_cast<int>(SourceRow(to));
            manualColumn = -1;
        }
        if (showQueue && visibleQueue) {
            Report(to<0 ? playback->Remove(*visibleQueue,from) : playback->Move(*visibleQueue,from,to));
        } else if (selectedPlaylist) {
            std::vector<int64_t> ids;
            for(size_t i=0;i<window->Result().Size();++i) ids.push_back(window->Result().Id(i));
            auto moved=ids[from]; ids.erase(ids.begin()+from);
            if(to>=0) ids.insert(ids.begin()+to,moved);
            api::SavePlaylist(*musikcore,*catalog,selectedPlaylist,"",ids,
                [this](mc_result r,int64_t,std::string_view){writePending=false; PlaylistWritten(r);});
            writePending=true;
        }
    }

    void AppendRow(int row, const api::PlaylistEntry& playlist) {
        if (writePending || !window || !Compatible(row, playlist)) return;
        api::AppendPlaylist(*musikcore, *catalog, playlist.id, {window->Result().Id(SourceRow(row))},
            [this](mc_result status, int64_t, std::string_view) {
                writePending = false;
                PlaylistWritten(status);
            });
        writePending = true;
    }
    bool CancelDrag() {
        if (dragRow < 0 && !draggingDivider) return false;
        ReleaseCapture();
        return true;
    }
    LRESULT OnRelease(UINT,WPARAM,LPARAM l,BOOL&) {
        if (draggingDivider) {
            int extent = PreviewDivider(l);
            if (draggingDivider == 1) sideWidth = extent;
            else facetHeight = extent;
            ReleaseCapture();
            Relayout();
            RedrawWindow(nullptr,nullptr,RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            return 0;
        }
        const int from = dragRow;
        auto target = FindDropTarget({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        if (GetCapture() == m_hWnd) ReleaseCapture();
        try {
            if (target.trackRow >= 0) {
                int insert = target.trackRow + int(target.after);
                EditRow(from, insert - int(insert > from));
            } else if (target.playlistRow >= 0) {
                AppendRow(from, playlists[target.playlistRow - PlaylistStart()]);
            }
        } catch (const api::Error& error) { Report(error.Result()); }
        return 0;
    }

    LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&) {
        closing = true;
        KillTimer(2);
        if (spectrumActive) mc_visualizer_set_spectrum_enabled(false);
        cover.Clear();
        ++categoryGeneration;
        ++generation;
        ResetSummary();
        window.reset();
        indexer.reset();
        playback.reset();
        musikcore.reset();
        DeleteObject(regularFont);
        DeleteObject(boldFont);
        PostQuitMessage(0);
        return 0;
    }

    LRESULT OnMeasureItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        if (id != Sidebar) { handled = FALSE; return 0; }
        reinterpret_cast<MEASUREITEMSTRUCT*>(value)->itemHeight = Scale(26);
        return TRUE;
    }

    LRESULT OnDrawItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(value);
        if (id == 2401) { cover.Draw(item->hDC,item->rcItem); return TRUE; }
        if (id == 2402) {
            int width=item->rcItem.right, height=item->rcItem.bottom;
            if(width<=0 || height<=0) return TRUE;
            HDC buffer=CreateCompatibleDC(item->hDC);
            HBITMAP bitmap=CreateCompatibleBitmap(item->hDC,width,height);
            auto previous=SelectObject(buffer,bitmap);
            SetDCBrushColor(buffer,RGB(214,211,203));
            FillRect(buffer,&item->rcItem,(HBRUSH)GetStockObject(DC_BRUSH));
            if (spectrumActive && window && window->Result().Size()) spectrum.Draw(buffer, item->rcItem);
            auto font=SelectObject(buffer,boldFont);
            SetBkMode(buffer,TRANSPARENT);
            wchar_t caption[512]{};
            status.GetWindowText(caption,512);
            constexpr UINT format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            constexpr COLORREF ink = RGB(24,24,24);
            SetTextColor(buffer, ink);
            if (isPlaying) {
                HDC shadow = CreateCompatibleDC(buffer);
                HBITMAP layer = CreateCompatibleBitmap(buffer, width, height);
                if (shadow && layer) {
                    auto oldBitmap = SelectObject(shadow, layer);
                    auto oldFont = SelectObject(shadow, boldFont);
                    BitBlt(shadow, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
                    SetBkMode(shadow, TRANSPARENT);
                    DrawShadowText(shadow, caption, -1, &item->rcItem, format,
                        ink, RGB(185,183,177), 0, Scale(1));
                    // Both layers contain the lettering, so only the shadow fades.
                    DrawTextW(buffer, caption, -1, &item->rcItem, format);
                    GdiAlphaBlend(buffer, 0, 0, width, height, shadow, 0, 0, width, height,
                        {AC_SRC_OVER, 0, 128, 0});
                    SelectObject(shadow, oldFont);
                    SelectObject(shadow, oldBitmap);
                } else {
                    DrawTextW(buffer, caption, -1, &item->rcItem, format);
                }
                if (layer) DeleteObject(layer);
                if (shadow) DeleteDC(shadow);
            } else {
                DrawTextW(buffer, caption, -1, &item->rcItem, format);
            }
            BitBlt(item->hDC,0,0,width,height,buffer,0,0,SRCCOPY);
            SelectObject(buffer,font); SelectObject(buffer,previous);
            DeleteObject(bitmap); DeleteDC(buffer);
            return TRUE;
        }
        if (id != Sidebar) { handled = FALSE; return 0; }
        const int row = static_cast<int>(item->itemID);
        const bool heading = row == 0 || row == 3 || row == PlaylistStart() - 1;
        SHSTOCKICONID kind = SIID_DOCASSOC;
        if (row == 1) kind = SIID_STACK;
        else if (row == 2) kind = SIID_AUDIOFILES;
        else if (row >= 4 && row < PlaylistStart() - 1) {
            const auto& label = sourceEntries[row - 4].second;
            kind = label == L"Audio CDs" || label == L"Audio CD" ? SIID_DRIVECD : SIID_FOLDER;
        }
        const int size = Scale(16);
        return DrawSidebarItem(*item, heading, boldFont, heading ? nullptr : sidebarIcons.Get(kind, size),
            size, row == dropPlaylistRow, row == hoverSidebarRow);
    }

    LRESULT OnBackground(UINT, WPARAM dc, LPARAM, BOOL&) {
        RECT bounds;
        GetClientRect(&bounds);
        SetDCBrushColor((HDC) dc, RGB(214, 211, 203));
        FillRect((HDC) dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        return TRUE;
    }

    LRESULT OnStaticColor(UINT, WPARAM dc, LPARAM control, BOOL&) {
        bool caption = (HWND)control == artistHeading || (HWND)control == albumHeading || (HWND)control == genreHeading;
        auto color = caption ? RGB(20, 40, 84) :
            RGB(214, 211, 203);
        SetTextColor((HDC) dc, caption ? RGB(255,255,255) : RGB(25,25,25));
        SetBkColor((HDC) dc, color);
        SetDCBrushColor((HDC) dc, color);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }

    LRESULT OnWake(UINT, WPARAM, LPARAM, BOOL&) {
        if (musikcore) Report(musikcore->Dispatch());
        return 0;
    }

    LRESULT OnTimer(UINT, WPARAM id, LPARAM, BOOL&) {
        if (id == 5) {
            KillTimer(5);
            layoutQueued = false;
            applyingLayout = true;
            Relayout();
            applyingLayout = false;
        }
        if (id==3 && playback) {
            try { if(auto s=playback->Snapshot()) DisplayTime(*s); } catch(const api::Error& e) { Report(e.Result()); }
        }
        if (id == 2) {
            RECT bounds{};
            status.GetClientRect(&bounds);
            bool active = spectrum.Update(MulDiv(bounds.right, 96, GetDpiForWindow(m_hWnd)), spectrumActive);
            status.Invalidate(FALSE);
            if (!spectrumActive && !active) KillTimer(2);
        }
        if (id == 4) {
            KillTimer(4);
            if (window) {
                try {
                    summary.Read(*musikcore, window->Result(), [this](bool complete) {
                        if (!complete) SetTimer(4, 15);
                        else if (window) status.SetWindowText(summary.Caption(window->Result().Size()).c_str());
                    });
                } catch (const api::Error& error) {
                    if (error.Result() == MC_ERROR_BUSY || error.Result() == MC_ERROR_QUEUE_FULL) SetTimer(4, 250);
                }
            }
        }
        if (id == 1) { KillTimer(1); RefreshCategories(); Refresh(); }
        return 0;
    }

    LRESULT OnSearchChanged(WORD, WORD, HWND, BOOL&) { if ((showQueue || selectedPlaylist) && search.GetWindowTextLength() > 0) {
            sidebar.SetCurSel(1);
            SendMessage(WM_COMMAND, MAKEWPARAM(Sidebar,LBN_SELCHANGE), (LPARAM)sidebar.m_hWnd);
        }
        SetTimer(1, 300); return 0; }
    void UpdateLibraryToggle() {
        localChoice.SetCheck(remote ? BST_UNCHECKED : BST_CHECKED);
        remoteChoice.SetCheck(remote ? BST_CHECKED : BST_UNCHECKED);
        remoteChoice.EnableWindow(!connecting);
    }
    LRESULT OnLibraryChoice(WORD, WORD id, HWND, BOOL&) {
        if (id == 2600) {
            if (remote || connecting) SendMessage(WM_COMMAND, 2250);
        } else if (!remote && !connecting) {
            if (server.host.empty() || connectionDraft) SendMessage(WM_COMMAND, 2251);
            else StartRemote(server);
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
                if (result != MC_OK) { Report(result); return 0; }
                remote.reset();
                LoadCollection();
                return 0;
            }
            auto settings = EditServer(m_hWnd, connectionDraft.value_or(server));
            if (!settings) return 0;
            StartRemote(*settings);
        } catch (const api::Error& error) { Report(error.Result()); }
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
            options.host = {host.data(),host.size()};
            options.password = {password.data(),password.size()};
            options.websocket_port = (uint16_t)settings.metadata;
            options.http_port = (uint16_t)settings.audio;
            options.websocket_tls = options.http_tls = settings.tls;
            options.http_tls_allow_untrusted_certificate = settings.allowUntrusted;
            auto candidate = std::make_shared<api::RemoteSession>(options);
            candidate->Connect(*musikcore,[this,candidate,ticket,settings](mc_result r,mc_remote_state,std::string_view detail) {
                if (closing || ticket != connectionTicket) return;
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
                    try { SaveServer(server); } catch(const std::exception& e) { status.SetWindowText(Wide(e.what()).c_str()); }
                } catch (const api::Error& error) { ConnectionFailed(settings,error.Result(),error.what()); }
            });
        } catch (const api::Error& error) { ConnectionFailed(settings,error.Result(),error.what()); }
    }
    void ConnectionFailed(const Server& endpoint, mc_result result, std::string_view detail) {
        connecting = false;
        UpdateLibraryToggle();
        const auto message = L"Could not connect to " + endpoint.host + L":" + std::to_wstring(endpoint.metadata);
        activityLog.Append(message + L". " + (detail.empty() ? L"musikcore error " + std::to_wstring(result) : Wide(detail)));
        status.SetWindowText((message + L". See Settings > Activity log.").c_str());
    }
    LRESULT OnLog(WORD, WORD, HWND, BOOL&) {
        activityLog.Open(m_hWnd);
        return 0;
    }

    void ConnectHost(std::wstring host) {
        Server settings;
        settings.host=std::move(host);
        StartRemote(settings);
    }

    void LoadCollection() {
        connecting = false;
        UpdateLibraryToggle();
        catalog = musikcore->GetLibrary();
        if (!catalog) throw std::runtime_error("Library unavailable");
        constraints.clear();
        auto desired=selectedSources[remote ? 1 : 0];
        if(desired) catalog->SelectSources({*desired}); else catalog->ClearScope();
        ResetSummary();
        window.reset();
        tracks.SetItemCountEx(0,0);
        selectedPlaylist = 0;
        showQueue = false;
        sidebar.SetCurSel(1);
        search.EnableWindow(TRUE);
        sourceEntries.clear(); playlists.clear(); RebuildSidebar();
        struct Delivery { MainWindow* app; unsigned ticket; };
        auto delivery = std::make_unique<Delivery>(Delivery{this,++collectionTicket});
        catalog->ListSources(*musikcore, [](mc_result result,const mc_library_source* rows,size_t count,const mc_error*,void* data) {
            std::unique_ptr<Delivery> delivery(static_cast<Delivery*>(data));
            auto& self = *delivery->app;
            if (self.closing || delivery->ticket != self.collectionTicket) return;
            if (result != MC_OK) { self.Report(result); return; }
            for (size_t i = 0; i < count; ++i) {
                self.sourceEntries.emplace_back(rows[i].id,Wide(api::AsStringView(rows[i].label)));
            }
            self.RebuildSidebar();
            self.LayoutBrowse();
        },delivery.get());
        delivery.release();
        RefreshPlaylists();
        RefreshCategories();
        Refresh();
    }

    LRESULT OnView(WORD,WORD id,HWND,BOOL&) {
        if (id==2421) { search.SetFocus(); search.SetSelAll(); return 0; }
        showGenres=!showGenres;
        LayoutBrowse();
        RECT rc; GetClientRect(&rc);
        SendMessage(WM_SIZE,0,MAKELPARAM(rc.right,rc.bottom));
        return 0;
    }
    static HICON Icon(int id,int size) {
        return (HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),IMAGE_ICON,size,size,LR_SHARED);
    }
    LRESULT OnTools(WORD, WORD id, HWND, BOOL&) {
        if (id == 2621) { EqualizerSettings(m_hWnd); return 0; }
        HMENU menu = CreatePopupMenu();
        auto button = id == 2620 ? settingsButton.m_hWnd : visualsButton.m_hWnd;
        try {
            if (id == 2620) {
                AppendMenuW(menu,MF_STRING,IDM_AUDIO_SETTINGS,L"Audio settings...");
                AppendMenuW(menu,MF_STRING,2500,L"Plugins...");
                AppendMenuW(menu,MF_STRING,2251,L"Configure remote library...");
                AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
                UINT flags = MF_STRING | (remote ? MF_GRAYED : MF_ENABLED);
                AppendMenuW(menu,flags,Folders,L"Music folders...");
                AppendMenuW(menu,flags,Scan,L"Scan library");
                AppendMenuW(menu,flags,CancelScan,L"Stop scan");
                AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
                AppendMenuW(menu,MF_STRING | (showGenres ? MF_CHECKED : 0),2420,L"Genre pane");
                AppendMenuW(menu,MF_STRING,2422,L"Activity log");
            } else {
                int index = 0;
                for (const auto& name : api::ListVisualizers())
                    AppendMenuW(menu,MF_STRING,++index,Wide(name).c_str());
                AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
                AppendMenuW(menu,MF_STRING,0xfffe,L"Hide visualizer");
            }
            RECT rect{}; ::GetWindowRect(button,&rect);
            int command = TrackPopupMenu(menu,TPM_RETURNCMD | TPM_BOTTOMALIGN,rect.left,rect.top,0,m_hWnd,nullptr);
            if (command && id == 2620) PostMessage(WM_COMMAND,command);
            else if (command) Report(command == 0xfffe ? api::HideVisualizer() : api::ShowVisualizer(command-1));
        } catch (const api::Error& error) { Report(error.Result()); }
        DestroyMenu(menu);
        return 0;
    }
    LRESULT OnSettings(WORD, WORD id, HWND, BOOL&) { if (id == 2500) ConfigurePlugins(m_hWnd); else AudioSettings(m_hWnd,*playback); return 0; }

    void PlaylistWritten(mc_result result) {
        if (closing) return;
        if (result != MC_OK) { Report(result); return; }
        RefreshPlaylists();
        if (selectedPlaylist) OpenSelectedPlaylist();
    }

    LRESULT OnPlaylistCommand(WORD, WORD command, HWND, BOOL&) {
        return PlaylistCommand(command,selectedPlaylist);
    }
    LRESULT PlaylistCommand(WORD command,int64_t target) {
        if (!catalog) return 0;
        try {
            auto complete = [this](mc_result r, int64_t, std::string_view) { PlaylistWritten(r); };
            if (command == IDM_CREATE_PLAYLIST) {
                auto name = PlaylistName(m_hWnd, {});
                if (!name) return 0;
                auto utf8 = Utf8(*name);
                mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
                options.name = {utf8.data(),utf8.size()};
                if (selectedSources[remote?1:0]) {
                    options.ownership = MC_PLAYLIST_SOURCE;
                    options.source_id = *selectedSources[remote?1:0];
                }
                catalog->CreatePlaylist(*musikcore,options,{},[](mc_result r,int64_t,const mc_error*,void* user) {
                    static_cast<MainWindow*>(user)->PlaylistWritten(r);
                },this);
            } else if (target) {
                if (command == IDM_RENAME_PLAYLIST) {
                    auto entry = std::find_if(playlists.begin(),playlists.end(),
                        [target](auto& p) { return p.id == target; });
                    if (entry == playlists.end()) return 0;
                    auto name = PlaylistName(m_hWnd,Wide(entry->name));
                    if (name) api::RenamePlaylist(*musikcore,*catalog,target,Utf8(*name),complete);
                } else if (MessageBox(L"Delete this playlist?", L"musikcube",MB_YESNO | MB_DEFBUTTON2) == IDYES) {
                    api::DeletePlaylist(*musikcore,*catalog,target,complete);
                }
            }
        } catch (const api::Error& error) { Report(error.Result()); }
        return 0;
    }

    int SidebarRowAt(POINT point) {
        auto hit = sidebar.SendMessage(LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
        int row = LOWORD(hit);
        RECT rect{};
        if (HIWORD(hit) || sidebar.GetItemRect(row, &rect) == LB_ERR || !PtInRect(&rect, point))
            return -1;
        return row;
    }
    void ChangeSidebarHighlight(int& current, int next) {
        if (current == next) return;
        for (int row : {current, next}) {
            RECT rect{};
            if (row >= 0 && sidebar.GetItemRect(row, &rect) != LB_ERR) sidebar.InvalidateRect(&rect, FALSE);
        }
        current = next;
    }

    static LRESULT CALLBACK SidebarInput(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
        auto& self=*reinterpret_cast<MainWindow*>(data);
        auto heading=[&](int row){return row==0 || row==3 || row==self.PlaylistStart()-1;};
        if (message == WM_MOUSEMOVE) {
            int row = self.SidebarRowAt({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            self.ChangeSidebarHighlight(self.hoverSidebarRow, heading(row) ? -1 : row);
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tracking);
        } else if (message == WM_MOUSELEAVE) {
            self.ChangeSidebarHighlight(self.hoverSidebarRow, -1);
        }
        if(message==WM_CONTEXTMENU) return self.SendMessage(WM_CONTEXTMENU,(WPARAM)hwnd,l);
        if(message==WM_LBUTTONDOWN || message==WM_LBUTTONDBLCLK) {
            auto hit=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l);
            RECT bounds{};
            POINT pointer{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            const int row = LOWORD(hit);
            if (HIWORD(hit) || self.sidebar.GetItemRect(row, &bounds) == LB_ERR ||
                !PtInRect(&bounds, pointer) || heading(row)) return 0;
        }
        if(message==WM_KEYDOWN && (w==VK_UP || w==VK_DOWN || w==VK_HOME || w==VK_END || w==VK_PRIOR || w==VK_NEXT)) {
            int row=self.sidebar.GetCurSel(), count=self.sidebar.GetCount();
            int step=(w==VK_UP || w==VK_PRIOR || w==VK_END)?-1:1;
            RECT rect; ::GetClientRect(hwnd,&rect);
            int distance=(w==VK_PRIOR || w==VK_NEXT)?std::max(1,(int)rect.bottom/std::max(1,self.sidebar.GetItemHeight(0))):1;
            int next=w==VK_HOME?0:w==VK_END?count-1:std::clamp(row+step*distance,0,count-1);
            while(next>=0 && next<count && heading(next)) next+=step;
            if(next>=0 && next<count && next!=row) {
                self.sidebar.SetCurSel(next);
                self.SendMessage(WM_COMMAND,MAKEWPARAM(Sidebar,LBN_SELCHANGE),(LPARAM)hwnd);
            }
            return 0;
        }
        return DefSubclassProc(hwnd,message,w,l);
    }
    int PlaylistStart() const { return 5 + (int)sourceEntries.size(); }


    int ActiveRow() const {
        if (showQueue) return 2;
        for (size_t i=0;i<playlists.size();++i)
            if (selectedPlaylist==playlists[i].id) return PlaylistStart()+(int)i;
        auto source=selectedSources[remote?1:0];
        for (size_t i=0;i<sourceEntries.size();++i)
            if (source==sourceEntries[i].first) return 4+(int)i;
        return 1;
    }

    bool BrowseVisible() const {
        if (showQueue || selectedPlaylist) return false;
        auto selected=selectedSources[remote?1:0];
        for (auto& entry:sourceEntries) {
            if (selected==entry.first && (entry.second==L"Audio CDs" || entry.second==L"Audio CD")) return false;
        }
        return true;
    }

    void LayoutBrowse() {
        bool visible=BrowseVisible();
        for (HWND pane : {artists.m_hWnd,albums.m_hWnd,artistHeading.m_hWnd,albumHeading.m_hWnd})
            ::ShowWindow(pane,visible?SW_SHOW:SW_HIDE);
        genres.ShowWindow(visible && showGenres?SW_SHOW:SW_HIDE);
        genreHeading.ShowWindow(visible && showGenres?SW_SHOW:SW_HIDE);
        RECT r; GetClientRect(&r);
        SendMessage(WM_SIZE,0,MAKELPARAM(r.right,r.bottom));
    }

    void RebuildSidebar() {
        int top=sidebar.GetTopIndex();
        sidebar.SetRedraw(FALSE);
        hoverSidebarRow = dropPlaylistRow = -1;
        sidebar.ResetContent();
        for (auto label : {L"Library",L"All tracks",L"Now Playing",L"Browse by source"}) sidebar.AddString(label);
        for (auto& entry:sourceEntries) sidebar.AddString(entry.second.c_str());
        sidebar.AddString(L"Playlists");
        for (auto& entry:playlists) sidebar.AddString(Wide(entry.name).c_str());
        sidebar.SetCurSel(ActiveRow());
        if (top>=0 && top<sidebar.GetCount()) sidebar.SetTopIndex(top);
        sidebar.SetRedraw(TRUE);
        sidebar.Invalidate(FALSE);
    }

    LRESULT OnSidebar(WORD, WORD, HWND, BOOL&) {
        int row=sidebar.GetCurSel();
        if (!catalog || row<0 || row==0 || row==3 || row==PlaylistStart()-1) {
            sidebar.SetCurSel(ActiveRow()); return 0;
        }
        try {
            visibleQueue.reset();
            manualColumn = -1;
            if(row==2) {
                selectedPlaylist=0; showQueue=true; RefreshQueue();
            } else if(row>=PlaylistStart()) {
                showQueue=false; selectedPlaylist=playlists.at(row-PlaylistStart()).id; OpenSelectedPlaylist();
            } else {
                auto source=row==1 ? std::optional<int32_t>{} : std::optional<int32_t>{sourceEntries.at(row-4).first};
                if(source) catalog->SelectSources({*source}); else catalog->ClearScope();
                selectedSources[remote?1:0]=source;
                selectedPlaylist=0; showQueue=false; constraints.clear();
                Refresh(); RefreshCategories(); RefreshPlaylists();
            }

            LayoutBrowse();
        } catch(const api::Error& error) { sidebar.SetCurSel(ActiveRow()); Report(error.Result()); }
        return 0;
    }
    LRESULT OnPrevious(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_PREVIOUS)); return 0; }
    LRESULT OnPlayPause(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_TOGGLE_PAUSE)); return 0; }
    LRESULT OnStop(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_STOP)); return 0; }
    LRESULT OnNext(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_NEXT)); return 0; }
    LRESULT OnScan(WORD, WORD, HWND, BOOL&) { Report(indexer->Schedule(MC_INDEXER_SCAN_LOCAL)); return 0; }
    LRESULT OnCancelScan(WORD, WORD, HWND, BOOL&) { Report(indexer->Cancel()); return 0; }
    LRESULT OnShuffle(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_TOGGLE_SHUFFLE)); return 0; }
    LRESULT OnRepeat(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_TOGGLE_REPEAT)); return 0; }
    LRESULT OnMute(WORD, WORD, HWND, BOOL&) { Report(playback->Control(MC_PLAYBACK_TOGGLE_MUTE)); return 0; }

    LRESULT OnTransportDraw(int, LPNMHDR header, BOOL&) {
        return DrawTransportBar(*reinterpret_cast<NMCUSTOMDRAW*>(header));
    }
    LRESULT OnScroll(UINT, WPARAM event, LPARAM control, BOOL&) {
        if (control) ::InvalidateRect((HWND)control,nullptr,FALSE);
        if (!playback) return 0;
        if ((HWND) control == position.m_hWnd) {
            auto snapshot = playback->Snapshot();
            if (snapshot && snapshot->duration > 0) {
                double target = snapshot->duration * position.GetPos() / 1000.0;
                if (LOWORD(event) == TB_THUMBTRACK) elapsed.SetWindowText(Time(target).c_str());
                else Report(playback->Control(MC_PLAYBACK_SET_POSITION, target));
            }
        } else if ((HWND) control == volume.m_hWnd) {
            Report(playback->Control(MC_PLAYBACK_SET_VOLUME, (100 - volume.GetPos()) / 100.0));
        }
        return 0;
    }

    LRESULT OnContextMenu(UINT, WPARAM control, LPARAM coordinates, BOOL&) {
        POINT point {GET_X_LPARAM(coordinates),GET_Y_LPARAM(coordinates)};
        bool keyboard = point.x==-1 && point.y==-1;
        if ((HWND)control==sidebar) {
            int row=sidebar.GetCurSel();
            if(keyboard) {
                RECT r{}; sidebar.GetItemRect(row,&r); point={r.left+12,r.bottom}; sidebar.ClientToScreen(&point);
            } else {
                POINT local=point; sidebar.ScreenToClient(&local);
                auto hit=sidebar.SendMessage(LB_ITEMFROMPOINT,0,MAKELPARAM(local.x,local.y));
                row=HIWORD(hit)?-1:LOWORD(hit);
                RECT r{};
                if(row>=0 && (sidebar.GetItemRect(row,&r)==LB_ERR || !PtInRect(&r,local))) row=-1;
            }
            int index=row-PlaylistStart();
            int64_t target=index>=0 && (size_t)index<playlists.size()?playlists[index].id:0;
            HMENU popup=CreatePopupMenu();
            AppendMenuW(popup,MF_STRING,IDM_CREATE_PLAYLIST,L"New playlist...");
            if(target) {
                AppendMenuW(popup,MF_STRING,IDM_RENAME_PLAYLIST,L"Rename playlist...");
                AppendMenuW(popup,MF_STRING,IDM_DELETE_PLAYLIST,L"Delete playlist...");
            }
            auto ticket=collectionTicket;
            int command=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,m_hWnd,nullptr);
            DestroyMenu(popup);
            if(command && ticket==collectionTicket) PlaylistCommand(command,target);
            return 0;
        }
        if ((HWND) control != tracks.m_hWnd || !window || !playback) return 0;
        int row = tracks.GetNextItem(-1, LVNI_SELECTED);
        if (!keyboard) {
            LVHITTESTINFO hit{}; hit.pt=point; tracks.ScreenToClient(&hit.pt);
            row=tracks.HitTest(&hit);
        }
        if(row<0 || (size_t)row>=window->Result().Size()) return 0;
        if(keyboard) { RECT r{}; tracks.GetItemRect(row,&r,LVIR_BOUNDS); point={r.left+12,r.bottom}; tracks.ClientToScreen(&point); }
        auto revision=generation;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"Play");
        {
            AppendMenuW(menu, MF_STRING, 2, L"Play next");
            AppendMenuW(menu, MF_STRING, 3, L"Add to queue");
        }
        if(showQueue || selectedPlaylist) {
            AppendMenuW(menu,MF_STRING,4,showQueue?L"Remove from queue":L"Remove from playlist");
            if(row>0) AppendMenuW(menu,MF_STRING,5,L"Move up");
            if((size_t)(row+1)<window->Result().Size()) AppendMenuW(menu,MF_STRING,6,L"Move down");
        }
        auto targets = playlists;
        if (!showQueue && !targets.empty()) {
            auto submenu = CreatePopupMenu();
            for (size_t i = 0; i < targets.size(); ++i) {
                AppendMenuW(submenu,MF_STRING | (Compatible(row,targets[i])?MF_ENABLED:MF_GRAYED),1000+i,Wide(targets[i].name).c_str());
            }
            AppendMenuW(menu,MF_POPUP,(UINT_PTR)submenu,L"Add to playlist");
        }
        auto action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, m_hWnd, nullptr);
        DestroyMenu(menu);
        if(revision!=generation || !window) return 0;
        try {
            if (action >= 1000 && (size_t)(action - 1000) < targets.size()) {
                AppendRow(row, targets[action - 1000]);
            }
            if(action==1) { if(showQueue && visibleQueue) Report(playback->PlayQueueRow(*visibleQueue,SourceRow(row))); else Report(playback->Play(window->Result(),SourceRow(row))); }
            if (action == 2 || action == 3) {
                auto track = window->Result().Track(SourceRow(row));
                Report(playback->UseTrack(track, action == 2 ? MC_PLAYBACK_TRACK_PLAY_NEXT : MC_PLAYBACK_TRACK_APPEND));
            }
            if(action==4) EditRow(row,-1);
            if(action==5) EditRow(row,row-1);
            if(action==6) EditRow(row,row+1);
        } catch (const api::Error& error) { Report(error.Result()); }
        return 0;
    }

    LRESULT OnFolders(WORD, WORD, HWND, BOOL&) {
        ManageFolders(m_hWnd,*indexer);
        return 0;
    }
    LRESULT OnStripe(int,LPNMHDR hdr,BOOL&) {
        auto* draw=reinterpret_cast<NMLVCUSTOMDRAW*>(hdr);
        if(draw->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT) {
            CListViewCtrl list(hdr->hwndFrom);
            int row=(int)draw->nmcd.dwItemSpec;
            RECT line{},client{};
            if(!list.GetItemRect(row,&line,LVIR_BOUNDS)) return CDRF_DODEFAULT;
            list.GetClientRect(&client); line.left=0; line.right=client.right;
            bool selected=(list.GetItemState(row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
            bool playing=false;
            if(hdr->idFrom==Tracks) playing=playingId && window && (size_t)row<window->Result().Size() && window->Result().Id(SourceRow(row))==playingId;
            else if(row>0) {
                auto& values=hdr->idFrom==Artists?artistValues:hdr->idFrom==Albums?albumValues:genreValues;
                auto& name=hdr->idFrom==Artists?playingArtist:hdr->idFrom==Albums?playingAlbum:playingGenre;
                playing=!name.empty() && (size_t)row<=values.size() && values[row-1].value==name;
            }
            HDC dc=draw->nmcd.hdc;
            auto bg = selected ? RGB(210,207,199) : row % 2 ? RGB(244,244,244) : RGB(255,255,255);
            SetDCBrushColor(dc,bg);
            FillRect(dc,&line,(HBRUSH)GetStockObject(DC_BRUSH));
            SetBkMode(dc,TRANSPARENT); SetTextColor(dc, RGB(22,22,22));
            auto savedFont = SelectObject(dc, playing ? boldFont : regularFont);
            auto header=list.GetHeader();
            for(int column=0;column<header.GetItemCount();++column) {
                RECT cell{}; header.GetItemRect(column,&cell);
                ::MapWindowPoints(header,list,(POINT*)&cell,2);
                cell.top=line.top; cell.bottom=line.bottom; cell.left+=4; cell.right-=3;
                wchar_t label[1024]{};
                list.GetItemText(row,column,label,1024);
                DrawTextW(dc,label,-1,&cell,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            }
            if(selected && ::GetFocus()==list && list.GetItemState(row,LVIS_FOCUSED) && !(list.SendMessage(WM_QUERYUISTATE) & UISF_HIDEFOCUS)) DrawFocusRect(dc,&line);
            if (hdr->idFrom == Tracks && row == dropTrackRow) {
                RECT marker = line;
                if (dropAfter) marker.top = marker.bottom - Scale(2);
                else marker.bottom = marker.top + Scale(2);
                SetDCBrushColor(dc, RGB(20,40,84));
                FillRect(dc, &marker, (HBRUSH)GetStockObject(DC_BRUSH));
            }
            SelectObject(dc,savedFont);
            return CDRF_SKIPDEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    LRESULT OnDisplayInfo(int, LPNMHDR header, BOOL&) {
        auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);
        if (!(info->item.mask & LVIF_TEXT) || !window) return 0;
        auto row = DisplayRow(info->item.iItem);
        std::wstring text;
        if (row) {
            switch (info->item.iSubItem) {
                case 0: if (auto number = row->TrackNumber()) text = std::to_wstring(*number); break;
                case 1: text = Wide(row->Title()); break;
                case 2: text = Wide(row->Artist()); break;
                case 3: text = Wide(row->Album()); break;
                case 4: text = Wide(row->Genre()); break;
                case 5: if (auto duration = row->Duration()) {
                    auto seconds = duration->count();
                    wchar_t buffer[32];
                    swprintf_s(buffer, L"%lld:%02lld", seconds / 60, seconds % 60);
                    text = buffer;
                } break;
                case 6: if (auto rating = row->Rating()) {
                    for (int star = 0; star < 5; ++star) {
                        if (star) text += L' ';
                        text += star < *rating ? L'\u2605' : L'\u00b7';
                    }
                } break;
            }
        } else {
            static constexpr size_t lengths[] = {8, 5, 11, 7, 4};
            const auto index = size_t(info->item.iItem) + size_t(info->item.iSubItem);
            text.assign(lengths[index % std::size(lengths)], L'-');
            RequestVisible();
        }
        wcsncpy_s(info->item.pszText, info->item.cchTextMax, text.c_str(), _TRUNCATE);
        return 0;
    }

    LRESULT OnCacheHint(int, LPNMHDR, BOOL&) { RequestVisible(); return 0; }
    void RequestVisible() {
        if (!visibleQueued) visibleQueued = PostMessage(LoadVisible) != FALSE;
    }
    LRESULT OnLoadVisible(UINT, WPARAM, LPARAM, BOOL&) {
        visibleQueued = false;
        if (window && sortedRows.empty() && window->Result().Size()) {
            auto first = (size_t) std::max(0, tracks.GetTopIndex());
            auto last = first + (size_t) std::max(1, tracks.GetCountPerPage());
            window->SetViewport(first, last, 128);
            auto result = window->Load();
            if (result != MC_OK && result != MC_ERROR_BUSY && result != MC_ERROR_QUEUE_FULL) Report(result);
        }
        return 0;
    }

    LRESULT OnActivate(int, LPNMHDR, BOOL&) { PlaySelection(); return 0; }
    LRESULT OnKeyDown(int, LPNMHDR header, BOOL&) {
        if (reinterpret_cast<NMLVKEYDOWN*>(header)->wVKey == VK_RETURN) PlaySelection();
        return 0;
    }

    LRESULT OnColumnClick(int, LPNMHDR header, BOOL&) {
        int column = reinterpret_cast<NMLISTVIEW*>(header)->iSubItem;
        static const mc_track_search_order orders[] = {
            MC_TRACK_SEARCH_ALBUM, MC_TRACK_SEARCH_TITLE, MC_TRACK_SEARCH_ARTIST, MC_TRACK_SEARCH_ALBUM,
            MC_TRACK_SEARCH_GENRE, MC_TRACK_SEARCH_DURATION, MC_TRACK_SEARCH_RATING_ASC
        };
        if (column >= 0 && column < 7) {
            if (showQueue || selectedPlaylist) {
                manualDescending = manualColumn == column && !manualDescending;
                manualColumn = column;
                if (showQueue) {
                    visibleQueue.reset();
                    RefreshQueue();
                } else {
                    OpenSelectedPlaylist();
                }
                return 0;
            }
            reverseOrder = sortColumn == column && !reverseOrder;
            sortColumn = column;
            order = orders[column];
            Refresh();
        }
        return 0;
    }

    LRESULT OnCategoryChanged(int, LPNMHDR header, BOOL&) {
        if (updatingCategories || showQueue || selectedPlaylist) return 0;
        auto* change = reinterpret_cast<NMLISTVIEW*>(header);
        if (!(change->uChanged & LVIF_STATE) || (change->uOldState & LVIS_SELECTED) || !(change->uNewState & LVIS_SELECTED)) return 0;
        mc_facet_field field = header->idFrom == Genres ? MC_FACET_GENRE :
            header->idFrom == Artists ? MC_FACET_ARTIST : MC_FACET_ALBUM;
        const auto& values = field == MC_FACET_GENRE ? genreValues : field == MC_FACET_ARTIST ? artistValues : albumValues;
        if (change->iItem == 0) {
            constraints.clear();
            search.SetWindowText(L"");
        } else {
            if (change->iItem < 1 || (size_t)change->iItem > values.size()) return 0;
            auto prior = std::find_if(constraints.begin(),constraints.end(),[field](auto& c){return c.field == field;});
            constraints.erase(prior,constraints.end());
            constraints.push_back({field,values[change->iItem - 1].id});
        }
        sortColumn = -1;
        reverseOrder = false;
        order = MC_TRACK_SEARCH_ALBUM;
        UpdateSortHeader(-1, false);
        RefreshCategories();
        Refresh();
        return 0;
    }

private:
    void RefreshCategories() {
        if (!musikcore) return;
        auto version = ++categoryGeneration;
        int length = search.GetWindowTextLength();
        std::wstring input(length + 1, L'\0');
        search.GetWindowText(input.data(), length + 1);
        input.resize(length);
        auto filter = Utf8(input);
        for (mc_facet_field field : {MC_FACET_ARTIST, MC_FACET_ALBUM, MC_FACET_GENRE}) {
            auto current = std::find_if(constraints.begin(),constraints.end(),[field](auto& c){return c.field == field;});
            std::vector<mc_facet_selection> earlier(constraints.begin(), current);
            auto selected = current != constraints.end() ? current->id : -1;
            try {
                ListScopedCategories(*musikcore, *catalog, field, filter, earlier,
                    [this, version, field, selected](mc_result result, std::vector<api::CategoryEntry> values, std::string_view) {
                        if (version != categoryGeneration) return;
                        if (result != MC_OK) { Report(result); return; }
                        auto& list = field == MC_FACET_GENRE ? genres : field == MC_FACET_ARTIST ? artists : albums;
                        auto& storage = field == MC_FACET_GENRE ? genreValues : field == MC_FACET_ARTIST ? artistValues : albumValues;
                        if (selected >= 0 && std::none_of(values.begin(), values.end(),
                            [selected](const auto& entry) { return entry.id == selected; })) {
                            auto prior = std::find_if(storage.begin(), storage.end(),
                                [selected](const auto& entry) { return entry.id == selected; });
                            if (prior != storage.end()) values.insert(values.begin(), *prior);
                        }
                        const auto title = field == MC_FACET_GENRE ? L"Genres" : field == MC_FACET_ARTIST ? L"Artists" : L"Albums";
                        updatingCategories = true;
                        const bool rebuild = list.GetItemCount() == 0 ||
                            !std::equal(storage.begin(), storage.end(), values.begin(), values.end(),
                                [](const auto& a, const auto& b) { return a.id == b.id && a.value == b.value; });
                        const bool suppressPaint = rebuild && list.IsWindowVisible();
                        const int oldTop = list.GetTopIndex();
                        int newTop = oldTop;
                        if (rebuild) {
                            if (oldTop > 0 && size_t(oldTop) <= storage.size()) {
                                const auto anchor = storage[oldTop - 1].id;
                                auto it = std::find_if(values.begin(), values.end(), [anchor](const auto& v) { return v.id == anchor; });
                                newTop = it == values.end() ? 0 : int(it - values.begin()) + 1;
                            }
                            if (suppressPaint) list.SetRedraw(FALSE);
                            list.DeleteAllItems();
                            list.InsertItem(0, (std::wstring(L"All ") + title).c_str());
                            storage = std::move(values);
                            for (size_t i = 0; i < storage.size(); ++i)
                                list.InsertItem(int(i) + 1, Wide(storage[i].value).c_str());
                        }
                        int selectedRow = -1;
                        if (selected >= 0) {
                            auto it = std::find_if(storage.begin(), storage.end(), [selected](const auto& v) { return v.id == selected; });
                            if (it != storage.end()) selectedRow = int(it - storage.begin()) + 1;
                        }
                        if (list.GetNextItem(-1, LVNI_SELECTED) != selectedRow) {
                            list.SetItemState(selectedRow, selectedRow < 0 ? 0 : LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                            list.SetSelectionMark(selectedRow);
                        }
                        RECT row{};
                        if (newTop != list.GetTopIndex() && list.GetItemRect(0, &row, LVIR_BOUNDS)) {
                            SIZE distance{0, (newTop - list.GetTopIndex()) * (row.bottom - row.top)};
                            list.Scroll(distance);
                        }
                        if (suppressPaint) {
                            list.SetRedraw(TRUE);
                            list.Invalidate(FALSE);
                        }
                        auto heading = L" " + std::wstring(title) + L" (" +
                            std::to_wstring(storage.size()) + L" visible)";
                        (field == MC_FACET_GENRE ? genreHeading : field == MC_FACET_ARTIST ? artistHeading : albumHeading).SetWindowText(heading.c_str());
                        updatingCategories = false;
                    });
            } catch (const api::Error& error) { Report(error.Result()); }
        }
    }

    void Relayout() {
        RECT rect{};
        GetClientRect(&rect);
        SendMessage(WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    }
    LRESULT OnCoverReady(UINT,WPARAM,LPARAM,BOOL&) {
        const bool hadCover = cover.Available();
        cover.Complete(coverView);
        if (hadCover != cover.Available()) Relayout();
        return 0;
    }
    void ReadCover() {
        const bool hadCover = cover.Available();
        try { cover.Read(*musikcore,*playback,coverView,remote ? Utf8(server.host)+":"+std::to_string(server.metadata) : "local"); if (hadCover) Relayout(); }
        catch (const api::Error& error) { Report(error.Result()); }
    }

    static std::wstring Time(double seconds) {
        int total=(int)std::clamp(seconds,0.,2147483646.);
        wchar_t text[32]; swprintf_s(text,L"%d:%02d",total/60,total%60);
        return text;
    }

    void DisplayTime(const mc_playback_snapshot& snapshot) {
            if (GetCapture() != position.m_hWnd) elapsed.SetWindowText(Time(snapshot.position).c_str());
            durationLabel.SetWindowText(Time(snapshot.duration).c_str());
            if (GetCapture() != position.m_hWnd) {
                position.SetPos(snapshot.duration > 0 ? (int) (1000 * snapshot.position / snapshot.duration) : 0);
            }
    }

    void UpdatePlayback() {
        if (!playback) return;
        try {
            auto snapshot = playback->Snapshot();
            if (!snapshot) return;
            auto labelText = snapshot->state==MC_PLAYBACK_PLAYING ? L"Pause" : L"Play";
            if (labelText != playbackLabel) { playbackLabel=labelText; playPause.SetWindowText(labelText); }
            bool playing = snapshot->state == MC_PLAYBACK_PLAYING;
            if (playing != isPlaying) {
                isPlaying = playing;
                status.Invalidate(FALSE);
                if (playing) SetTimer(3,200); else KillTimer(3);
            }
            if (playing != spectrumActive && mc_visualizer_set_spectrum_enabled(playing) == MC_OK) {
                spectrumActive = playing;
                SetTimer(2,67);
            }
            DisplayTime(*snapshot);
            if (GetCapture() != volume.m_hWnd) volume.SetPos(100 - (int)std::lround(snapshot->volume * 100));
            toolIcons.PlaybackState(playing,snapshot->muted,snapshot->repeat==MC_PLAYBACK_REPEAT_TRACK);
            shuffle.SetCheck(snapshot->shuffled);
            mute.SetCheck(snapshot->muted);
            repeat.SetCheck(snapshot->repeat==MC_PLAYBACK_REPEAT_TRACK || snapshot->repeat==MC_PLAYBACK_REPEAT_LIST);
            mute.SetWindowText(snapshot->muted ? L"Unmute" : L"Mute");
            shuffle.SetWindowText(snapshot->shuffled ? L"Shuffle on" : L"Shuffle");
            repeat.SetWindowText(snapshot->repeat == MC_PLAYBACK_REPEAT_TRACK ? L"Repeat 1" :
                snapshot->repeat == MC_PLAYBACK_REPEAT_LIST ? L"Repeat all" : L"Repeat");
            auto metadata = playback->CurrentTrackMetadata();
            auto label = metadata ? Wide(metadata->Title()) : L"Nothing playing";
            std::wstring credit;
            if (metadata && !metadata->Artist().empty()) credit = L"by " + Wide(metadata->Artist());
            if (metadata && !metadata->Album().empty()) {
                if (!credit.empty()) credit += L"  ";
                credit += L"from the album " + Wide(metadata->Album());
            }
            if(metadata && playingId!=metadata->Id()) {
                playingId=metadata->Id();
                playingArtist=metadata->Artist(); playingAlbum=metadata->Album(); playingGenre=metadata->Genre();
                tracks.Invalidate(FALSE); artists.Invalidate(FALSE); albums.Invalidate(FALSE); genres.Invalidate(FALSE);
            } else if(!metadata && playingId) {
                playingId=0; playingArtist.clear();playingAlbum.clear();playingGenre.clear();
                tracks.Invalidate(FALSE); artists.Invalidate(FALSE); albums.Invalidate(FALSE); genres.Invalidate(FALSE);
            }
            if(label!=songLabel || credit!=creditLabel) {
                creditLabel=credit;
                credits.SetWindowText(credit.c_str());
                songLabel=label;
                nowPlaying.SetWindowText(label.c_str());
                SetWindowText(metadata ? (L"["+Wide(metadata->Title())+L" - "+Wide(metadata->Artist())+L"] musikCube").c_str() : L"musikCube");
            }
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void PlaySelection() {
        int row = tracks.GetNextItem(-1, LVNI_SELECTED);
        if (row < 0 || !window) return;
        if (showQueue) {
            if (visibleQueue) Report(playback->PlayQueueRow(*visibleQueue, SourceRow(row)));
        } else {
            Report(playback->Play(window->Result(), SourceRow(row)));
        }
    }

    void Refresh() {
        if (!musikcore || showQueue || selectedPlaylist) return;
        int length = search.GetWindowTextLength();
        std::wstring input(length + 1, L'\0');
        search.GetWindowText(input.data(), length + 1);
        input.resize(length);
        auto text = Utf8(input);
        auto version = ++generation;
        try {
            api::TrackSearch query;
            query.text = text;
            query.order = order;
            api::OpenTrackSearch(*musikcore, *catalog, query, [this, version](mc_result result, api::TrackResult found, std::string_view) {
                if (version != generation) return;
                if (result != MC_OK) { Report(result); return; }
                const bool reverseSearch = reverseOrder && sortColumn != 0;
                if (constraints.empty() && !reverseSearch) { SetResult(std::move(found)); return; }
                std::vector<int64_t> ids;
                ids.reserve(found.Size());
                for (size_t i = 0; i < found.Size(); ++i) ids.push_back(found.Id(i));
                if (reverseSearch) std::reverse(ids.begin(),ids.end());
                FilterTracks(version,0,std::move(ids));
            });
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void FilterTracks(size_t version,size_t index,std::vector<int64_t> ids) {
        if (closing || version != generation) return;
        try {
            if (index == constraints.size() || ids.empty()) {
                SetResult(api::MakeTrackResult(*catalog,ids.data(),ids.size()));
                return;
            }
            auto facet = constraints[index];
            auto name = facet.field == MC_FACET_GENRE ? MC_TRACK_FIELD_GENRE :
                facet.field == MC_FACET_ARTIST ? MC_TRACK_FIELD_ARTIST : MC_TRACK_FIELD_ALBUM;
            api::OpenCategory(*musikcore,*catalog,name,facet.id,order,
                [this,version,index,ids=std::move(ids)](mc_result result,api::TrackResult found,std::string_view) mutable {
                    if (version != generation) return;
                    if (result != MC_OK) { Report(result); return; }
                    std::unordered_set<int64_t> allowed;
                    for (size_t i=0;i<found.Size();++i) allowed.insert(found.Id(i));
                    ids.erase(std::remove_if(ids.begin(),ids.end(),[&](auto id){ return !allowed.count(id); }),ids.end());
                    FilterTracks(version,index+1,std::move(ids));
                });
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void RefreshPlaylists() {
        if (!musikcore) return;
        try {
            auto ticket = ++playlistTicket;
            api::ListPlaylists(*musikcore, *catalog, [this, ticket](mc_result result, std::vector<api::PlaylistEntry> entries, std::string_view) {
                if (closing || ticket != playlistTicket) return;
                if (result != MC_OK) { Report(result); return; }
                playlists=std::move(entries);
                if(selectedPlaylist && std::none_of(playlists.begin(),playlists.end(),[this](auto& p){ return p.id==selectedPlaylist; })) {
                    selectedPlaylist=0;
                    search.EnableWindow(TRUE);
                    Refresh(); LayoutBrowse();
                }
                RebuildSidebar();
            });
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void OpenSelectedPlaylist() {
        auto version = ++generation;
        try {
            api::OpenPlaylist(*musikcore, *catalog, selectedPlaylist,
                [this, version](mc_result result, api::TrackResult found, std::string_view) {
                    if (version != generation) return;
                    if (result != MC_OK) { Report(result); return; }
                    SetResult(std::move(found));
                });
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void RefreshQueue() {
        try {
            auto queue = playback->Queue();
            if (queue) {
                if (visibleQueue && window && visibleQueue->SameRows(*queue)) { visibleQueue = std::move(queue); return; }
                ++generation;
                visibleQueue = std::move(queue);
                SetResult(visibleQueue->Tracks());
            }
            else {
                ++generation;
                ResetSummary();
                window.reset();
                sortedRows.clear();
                UpdateSortHeader(manualColumn, manualDescending);
                tracks.SetItemCountEx(0, 0);
                status.SetWindowText(L"Queue is empty");
            }
        } catch (const api::Error& error) { Report(error.Result()); }
    }

    void ResetSummary() {
        KillTimer(4);
        if (musikcore) summary.Reset(*musikcore);
    }
    struct SortRow {
        size_t source;
        api::TrackView track;
        std::wstring text;
        int64_t number;
    };

    size_t SourceRow(size_t row) const {
        return row < sortedRows.size() ? sortedRows[row].source : row;
    }

    std::optional<api::TrackView> DisplayRow(size_t row) const {
        if (row < sortedRows.size()) return sortedRows[row].track;
        return window->CachedRow(row);
    }

    void UpdateSortHeader(int column, bool descending) {
        auto header = tracks.GetHeader();
        for (int i = 0; i < header.GetItemCount(); ++i) {
            HDITEM item{};
            item.mask = HDI_FORMAT;
            if (!header.GetItem(i, &item)) continue;
            item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (i == column) item.fmt |= descending ? HDF_SORTDOWN : HDF_SORTUP;
            header.SetItem(i, &item);
        }
    }

    void ReadSortPage(size_t version, int column, bool descending, std::vector<SortRow> rows) {
        if (rows.size() == window->Result().Size()) {
            std::stable_sort(rows.begin(), rows.end(), [=](const SortRow& a, const SortRow& b) {
                if (column >= 1 && column <= 4) {
                    int cmp = StrCmpLogicalW(a.text.c_str(), b.text.c_str());
                    return descending ? cmp > 0 : cmp < 0;
                }
                return descending ? a.number > b.number : a.number < b.number;
            });
            if (!showQueue && !selectedPlaylist) {
                std::vector<int64_t> ids;
                ids.reserve(rows.size());
                for (const auto& row : rows) ids.push_back(row.track.Id());
                InstallResult(api::MakeTrackResult(*catalog, ids.data(), ids.size()));
            } else {
                sortedRows = std::move(rows);
            }
            ++generation;
            tracks.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            tracks.Invalidate(FALSE);
            UpdateSortHeader(column, descending);
            return;
        }
        api::TrackRange range{rows.size(), std::min<size_t>(512, window->Result().Size() - rows.size()),
            {MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST, MC_TRACK_FIELD_ALBUM,
             MC_TRACK_FIELD_GENRE, MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING, MC_TRACK_FIELD_SOURCE_ID}};
        if (!showQueue && !selectedPlaylist) range.fields = {MC_TRACK_FIELD_TRACK};
        api::ReadTracks(*musikcore, window->Result(), range,
            [this, version, column, descending, rows = std::move(rows)]
            (mc_result result, api::TrackPage page, std::string_view) mutable {
                if (closing || version != generation) return;
                if (result != MC_OK || !page.Size()) { Report(result); return; }
                for (size_t i = 0; i < page.Size(); ++i) {
                    auto track = page.Track(i);
                    SortRow row{rows.size(), track, {}, -1};
                    switch (column) {
                        case 0: row.number = track.TrackNumber().value_or(-1); break;
                        case 1: row.text = Wide(track.Title()); break;
                        case 2: row.text = Wide(track.Artist()); break;
                        case 3: row.text = Wide(track.Album()); break;
                        case 4: row.text = Wide(track.Genre()); break;
                        case 5: if (auto time = track.Duration()) row.number = time->count(); break;
                        case 6: row.number = track.Rating().value_or(-1); break;
                    }
                    rows.push_back(std::move(row));
                }
                try { ReadSortPage(version, column, descending, std::move(rows)); }
                catch (const api::Error& e) { Report(e.Result()); }
            });
    }

    void SetResult(api::TrackResult found) {
        InstallResult(std::move(found));
        const bool manual = showQueue || selectedPlaylist;
        int column = manual ? manualColumn : sortColumn;
        bool descending = manual ? manualDescending : reverseOrder;
        if (column >= 0 && (manual || column == 0) && window->Result().Size()) {
            UpdateSortHeader(-1, false);
            ReadSortPage(generation, column, descending, {});
        } else {
            UpdateSortHeader(column, descending);
        }
    }

    void InstallResult(api::TrackResult found) {
        sortedRows.clear();
        ResetSummary();
        auto count = found.Size();
        window = std::make_unique<api::TrackResultWindow>(*musikcore, std::move(found),
            std::vector<std::string> { MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE, MC_TRACK_FIELD_ARTIST,
                MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_GENRE, MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING, MC_TRACK_FIELD_SOURCE_ID },
            [this](size_t offset, size_t count, mc_result statusCode) {
                if (count) tracks.RedrawItems((int) offset, (int) (offset + count - 1));
                if (statusCode != MC_OK && statusCode != MC_ERROR_CANCELLED) Report(statusCode);
            });
        tracks.SetItemCountEx((int) std::min<size_t>(count, INT_MAX), LVSICF_NOSCROLL);
        auto message = summary.Caption(count);
        if (count) SetTimer(4, 350);
        status.SetWindowText(message.c_str());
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
    int draggingDivider = 0, sideWidth = 0, facetHeight = 0, sidebarEdge = 0, facetEdge = 0, dragRow = -1;
    size_t dragVersion = 0;
    std::wstring playbackLabel,songLabel,creditLabel;
    bool visibleQueued = false, resizing = false, applyingLayout = false, layoutQueued = false;
    int previousTableWidth=0;
    int zoomPercent=100;
    bool showGenres=true;
    HFONT regularFont=nullptr,boldFont=nullptr;
    ResultSummary summary;
    Artwork cover;
    CStatic coverView, elapsed, durationLabel;
    int64_t playingId=0;
    std::string playingArtist,playingAlbum,playingGenre;
    Spectrum spectrum;
    bool isPlaying = false;
    bool spectrumActive = false;
    bool closing = false;
    size_t playlistTicket = 0;
    std::optional<api::Library> catalog;
    SidebarIcons sidebarIcons;
    int dropPlaylistRow = -1, dropTrackRow = -1;
    bool dropAfter = false;
    int hoverSidebarRow = -1;
    CListBox sidebar;
    std::vector<std::pair<int32_t,std::wstring>> sourceEntries;
    ButtonIcons toolIcons;
    CButton settingsButton, eqButton, visualsButton;
    CButton localChoice, remoteChoice, newPlaylist;
    bool connecting = false;
    CEdit search;
    CListViewCtrl tracks, artists, albums;
    CButton previous, playPause, stop, next, folders, scan, cancelScan, shuffle, repeat, mute;
    CTrackBarCtrl position, volume;
    CStatic dividerGuide, credits, status, nowPlaying, artistHeading, albumHeading;
    std::unique_ptr<api::Context> musikcore;
    std::unique_ptr<api::Playback> playback;
    std::unique_ptr<api::Indexer> indexer;
    std::unique_ptr<api::TrackResultWindow> window;
    size_t generation = 0;
    bool showQueue = false;
    int64_t selectedPlaylist = 0;
    mc_track_search_order order = MC_TRACK_SEARCH_ALBUM;
    std::vector<api::PlaylistEntry> playlists;
    std::vector<api::CategoryEntry> artistValues, albumValues;
    size_t categoryGeneration = 0;
    CListViewCtrl genres;
    CStatic genreHeading;
    std::vector<api::CategoryEntry> genreValues;
    std::vector<mc_facet_selection> constraints;
    bool reverseOrder = false;
    int sortColumn = -1;
    int manualColumn = -1;
    bool manualDescending = false;
    std::vector<SortRow> sortedRows;
    bool updatingCategories = false;
};

int RunMainWindow(int show,bool indexer,std::wstring remoteHost) {
    MainWindow window;
    if (!window.Create(nullptr, CWindow::rcDefault, L"musikcube", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN)) {
        return 1;
    }
    window.ResizeClient(1000, 650);
    window.ShowWindow(show);
    if(indexer) window.PostMessage(WM_COMMAND,MainWindow::Folders);
    if(!remoteHost.empty()) window.ConnectHost(std::move(remoteHost));
    MSG message {};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE && window.CancelDrag()) continue;
        if (message.message==WM_KEYDOWN && GetKeyState(VK_CONTROL)<0) {
            if(message.wParam==VK_ADD || message.wParam==VK_OEM_PLUS) { window.Zoom(10); continue; }
            if(message.wParam==VK_SUBTRACT || message.wParam==VK_OEM_MINUS) { window.Zoom(-10); continue; }
            if(message.wParam=='0') { window.Zoom(0); continue; }
        }
        if (message.message == WM_KEYDOWN && message.wParam == 'F' && (GetKeyState(VK_CONTROL) < 0)) {
            auto input = window.GetDlgItem(MainWindow::Search);
            input.SetFocus();
            input.SendMessage(EM_SETSEL,0,-1);
            continue;
        }
        TranslateMessage(&message);
        DispatchMessage(&message);
    }
    return (int) message.wParam;
}


