#include <windows.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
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
#include <unordered_map>
#include <unordered_set>

extern CAppModule _Module;
namespace api = musik::core::api;

#include "text.h"
#include "localization.h"
#include "sidebar.h"
#include "button-icons.h"
#include "app-icons.h"
#include "activity-log.h"
#include "caption-theme.h"
#include "window-placement.h"
#include "theme.h"
#include "theme-menu.h"
#include "buffered-paint.h"
#include "result-summary.h"
#include "summary-bar.h"
#include "spectrum.h"
#include "category-browser.h"
#include "playback-panel.h"
#include "track-list.h"
#include "frame-layout.h"
#include "source-pane.h"
#include "track-sort.h"
#include "transport-bar.h"
#include "dialogs.h"
#include "resources.h"
#include "server.h"
#include "artwork.h"
#include <shlwapi.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>

class MainWindow : public CWindowImpl<MainWindow> {
public:
    DECLARE_WND_CLASS_EX(L"MusikcubeWtl", CS_DBLCLKS, -1)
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
        LoadCategoryPages,
        ApplyCategorySelection
    };

    // clang-format off
    BEGIN_MSG_MAP(MainWindow)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(ApplyCategorySelection, OnApplyCategorySelection)
        MESSAGE_HANDLER(WM_APP + 60, OnFloatingMove)
        MESSAGE_HANDLER(WM_APP + 61, OnFloatingMoveEnd)
        COMMAND_ID_HANDLER(2422, OnLog)
        COMMAND_RANGE_HANDLER(2850, 2879, OnLanguage)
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
        NOTIFY_HANDLER(Genres, LVN_BEGINDRAG, OnCategoryDrag)
        NOTIFY_HANDLER(Genres, NM_DBLCLK, OnCategoryActivate)
        NOTIFY_HANDLER(Artists, LVN_BEGINDRAG, OnCategoryDrag)
        NOTIFY_HANDLER(Artists, NM_DBLCLK, OnCategoryActivate)
        NOTIFY_HANDLER(Albums, LVN_BEGINDRAG, OnCategoryDrag)
        NOTIFY_HANDLER(Albums, NM_DBLCLK, OnCategoryActivate)
        NOTIFY_HANDLER(Tracks, LVN_BEGINDRAG, OnTrackDrag)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_HSCROLL, OnScroll)
        MESSAGE_HANDLER(WM_VSCROLL, OnScroll)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
        MESSAGE_HANDLER(WM_MEASUREITEM, OnMeasureItem)
        MESSAGE_HANDLER(WM_MENUCHAR, OnMenuChar)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnBackground)
        MESSAGE_HANDLER(WM_CTLCOLORLISTBOX, OnStaticColor)
        MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnStaticColor)
        MESSAGE_HANDLER(Artwork::Ready, OnCoverReady)
        MESSAGE_HANDLER(Wake, OnWake)
        MESSAGE_HANDLER(LoadVisible, OnLoadVisible)
        MESSAGE_HANDLER(LoadCategoryPages, OnLoadCategoryPages)
        NOTIFY_HANDLER(2600, TCN_SELCHANGE, OnLibraryChoice)
        COMMAND_HANDLER(Search, EN_CHANGE, OnSearchChanged)
        COMMAND_HANDLER(Sidebar, LBN_SELCHANGE, OnSidebar)
        COMMAND_RANGE_HANDLER(2250,2251, OnCollection)
        COMMAND_RANGE_HANDLER(2620,2622, OnTools)
        COMMAND_ID_HANDLER(2500, OnSettings)
        COMMAND_RANGE_HANDLER(2420,2421, OnView)
        COMMAND_RANGE_HANDLER(2700,2702, OnPaneView)
        COMMAND_RANGE_HANDLER(IDM_DOCK_SOURCES, IDM_DOCK_PLAYBACK, OnDockCommand)
        COMMAND_ID_HANDLER(IDM_RESET_LAYOUT, OnResetLayout)
        COMMAND_RANGE_HANDLER(IDM_THEME_SYSTEM, IDM_THEME_GRUVBOX, OnAppearance)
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
        NOTIFY_HANDLER(Tracks, NM_CLICK, OnTrackClick)
        NOTIFY_HANDLER(Tracks, NM_DBLCLK, OnActivate)
        NOTIFY_HANDLER(Artists, LVN_ODSTATECHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Genres, LVN_ODSTATECHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Albums, LVN_ODSTATECHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Tracks, LVN_KEYDOWN, OnKeyDown)
        NOTIFY_HANDLER(Tracks, LVN_COLUMNCLICK, OnColumnClick)
        NOTIFY_HANDLER(Artists, NM_CLICK, OnCategoryClick)
        NOTIFY_HANDLER(Genres, NM_CLICK, OnCategoryClick)
        NOTIFY_HANDLER(Albums, NM_CLICK, OnCategoryClick)
        NOTIFY_HANDLER(Artists, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Albums, LVN_ITEMCHANGED, OnCategoryChanged)
        NOTIFY_HANDLER(Genres, LVN_ITEMCHANGED, OnCategoryChanged)
    END_MSG_MAP()
    // clang-format on

    void ApplyCaptionTheme() { ::ApplyCaptionTheme(m_hWnd); }

    void ApplyTheme() {
        this->ApplyCaptionTheme();
        const auto& palette = Theme::Current();
        Theme::ApplyNativeControls(this->m_hWnd);
        for (HWND list : { categories.genres.m_hWnd, categories.artists.m_hWnd,
                 categories.albums.m_hWnd, trackList.control.m_hWnd }) {
            if (!::IsWindow(list)) {
                continue;
            }
            ListView_SetBkColor(list, palette.surface);
            ListView_SetTextBkColor(list, palette.surface);
            ListView_SetTextColor(list, palette.foreground);
        }
        if (libraryChoice.IsWindow()) {
            this->transport.toolIcons.Refresh();
        }
        if (::IsWindow(equalizer)) {
            Theme::ApplyCaption(equalizer);
        }
        this->activityLog.ApplyTheme();
        for (auto& pane : this->floating) {
            if (pane && ::IsWindow(pane->window)) {
                Theme::ApplyCaption(pane->window);
                Theme::ApplyNativeControls(pane->window);
                ::RedrawWindow(pane->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            }
        }
        ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    LRESULT OnTheme(UINT, WPARAM, LPARAM, BOOL& handled) {
        Theme::Refresh();
        this->ApplyTheme();
        handled = FALSE;
        return 0;
    }

    LRESULT OnAppearance(WORD, WORD id, HWND, BOOL&) {
        const bool saved = Theme::SetMode(static_cast<Theme::Mode>(id - IDM_THEME_SYSTEM));
        this->ApplyTheme();
        if (!saved) {
            ::MessageBoxW(this->m_hWnd, Localize(L"theme_save_failed").c_str(), L"musikcube", MB_OK | MB_ICONWARNING);
        }
        return 0;
    }

    LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
        ApplyCaptionTheme();
        frameLayout.LoadDocking();
        if (!sourcePane.Create(m_hWnd)) {
            return -1;
        }
        sidebar.Create(sourcePane.Window(), CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | WS_CLIPCHILDREN | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
            0, Sidebar);
        SetWindowSubclass(sidebar, SidebarInput, 1, (DWORD_PTR) this);
        RebuildSidebar();
        SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED)), FALSE);
        SetIcon(static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_MUSIKCUBE),
            IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED)), TRUE);
        DWORD toolbarStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_ICON | BS_OWNERDRAW;
        settingsButton.Create(m_hWnd, rcDefault, L"Settings", toolbarStyle, 0, 2620);
        eqButton.Create(m_hWnd, rcDefault, L"Equalizer", toolbarStyle, 0, 2621);
        visualsButton.Create(m_hWnd, rcDefault, L"Visualizers", toolbarStyle, 0, 2622);
        libraryChoice.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_FIXEDWIDTH, 0, 2600);
        SetWindowSubclass(libraryChoice, LibraryTabsInput, 1, reinterpret_cast<DWORD_PTR>(this));
        libraryChoice.InsertItem(0, Localize(L"local").c_str());
        libraryChoice.InsertItem(1, Localize(L"remote").c_str());
        UpdateLibraryToggle();
        search.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | ES_MULTILINE | ES_AUTOHSCROLL, 0, Search);
        search.SetParent(sidebar);
        SetWindowSubclass(search, SearchInput, 1, reinterpret_cast<DWORD_PTR>(this));
        sourcePane.SetControls(sidebar);
        PositionSearch();
        categories.artistHeading.Create(m_hWnd, CWindow::rcDefault, L"Artists",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        categories.albumHeading.Create(m_hWnd, CWindow::rcDefault, L"Albums",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        categories.artists.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER |
                LVS_SHOWSELALWAYS,
            0, Artists);
        categories.albums.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER |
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
        for (HWND list : { categories.genres.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd }) {
            SetWindowSubclass(list, CategoryTyping, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        categories.genres.InsertColumn(0, L"Genre", LVCFMT_LEFT, 150);
        categories.artists.InsertColumn(0, L"Artist", LVCFMT_LEFT, 300);
        categories.albums.InsertColumn(0, L"Album", LVCFMT_LEFT, 300);
        equalizerHeading.Create(
            m_hWnd, CWindow::rcDefault, L"Equalizer", WS_CHILD | SS_CENTERIMAGE | SS_NOPREFIX | SS_NOTIFY);
        SetWindowSubclass(equalizerHeading, CategoryDockInput, 1, reinterpret_cast<DWORD_PTR>(this));
        trackList.control.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS, 0, Tracks);
        trackList.control.SetExtendedListViewStyle(
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
        trackList.InsertColumns();
        int columnOrder[] = { 0, 1, 3, 2, 4, 6, 5 };
        trackList.control.SetColumnOrderArray(7, columnOrder);
        transport.previous.Create(m_hWnd, CWindow::rcDefault, L"Prev", toolbarStyle, 0, Previous);
        transport.playPause.Create(m_hWnd, CWindow::rcDefault, L"Play", toolbarStyle, 0, PlayPause);
        transport.stop.Create(m_hWnd, CWindow::rcDefault, L"Stop", toolbarStyle, 0, Stop);
        transport.next.Create(m_hWnd, CWindow::rcDefault, L"Next", toolbarStyle, 0, Next);
        folders.Create(m_hWnd, CWindow::rcDefault, L"Folders", toolbarStyle, 0, Folders);
        for (HWND button : { settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd, folders.m_hWnd,
                 transport.previous.m_hWnd, transport.playPause.m_hWnd, transport.stop.m_hWnd, transport.next.m_hWnd }) {
            SetWindowSubclass(button, ToolbarButtonInput, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        scan.Create(m_hWnd, CWindow::rcDefault, L"Scan", WS_CHILD, 0, Scan);
        cancelScan.Create(m_hWnd, CWindow::rcDefault, L"Stop scan", WS_CHILD, 0, CancelScan);
        transport.shuffle.Create(m_hWnd, CWindow::rcDefault, L"Shuffle", toolbarStyle, 0, Shuffle);
        transport.repeat.Create(m_hWnd, CWindow::rcDefault, L"Repeat", toolbarStyle, 0, Repeat);
        transport.mute.Create(m_hWnd, CWindow::rcDefault, L"Mute", toolbarStyle, 0, Mute);
        for (HWND button : { transport.shuffle.m_hWnd, transport.repeat.m_hWnd, transport.mute.m_hWnd }) {
            SetWindowSubclass(button, ToolbarButtonInput, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        transport.position.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Position);
        transport.volume.Create(m_hWnd, CWindow::rcDefault, nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, 0, Volume);
        transport.volumeLabel.Create(m_hWnd, CWindow::rcDefault, Localize(L"volume_label").c_str(),
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE);
        transport.volumePercent.Create(m_hWnd, CWindow::rcDefault, L"",
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE);
        coverView.Create(m_hWnd, CWindow::rcDefault, nullptr, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 2401);
        transport.elapsed.Create(m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_LEFT | SS_CENTERIMAGE);
        transport.durationLabel.Create(
            m_hWnd, CWindow::rcDefault, L"0:00", WS_VISIBLE | WS_CHILD | SS_RIGHT | SS_CENTERIMAGE);
        transport.position.SetRange(0, 1000);
        transport.volume.SetRange(0, 100);
        ConfigureTransportBar(transport.position);
        ConfigureTransportBar(transport.volume);
        transport.nowPlaying.Create(m_hWnd, CWindow::rcDefault, L"Nothing playing",
            WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY, 0, 2404);
        transport.credits.Create(m_hWnd, CWindow::rcDefault, L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 2403);
        for (HWND child : { coverView.m_hWnd, transport.nowPlaying.m_hWnd, transport.credits.m_hWnd }) {
            SetWindowSubclass(child, BufferedStaticInput, 2, 0);
        }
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
        // Let Windows composite the drag visuals above the owner-drawn lists.
        for (auto* overlay : { &this->dividerGuide, &this->dockDragLabel }) {
            ConfigureDockOverlay(*overlay);
        }
        for (auto& target : this->dockTargets) {
            ConfigureDockOverlay(target);
        }
        for (HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
            CWindow(child).ModifyStyle(0, WS_CLIPSIBLINGS);
        }
        transport.toolIcons.Attach(m_hWnd,
            { settingsButton, eqButton, visualsButton, transport.shuffle, transport.repeat, transport.mute,
                transport.previous, transport.playPause, transport.stop, transport.next, folders });
        SetFonts();
        ApplyTheme();

        try {
            mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
            options.flags = MC_CONTEXT_START_LOCAL | MC_CONTEXT_ENABLE_LOGGING;
            wchar_t dllPath[32768];
            auto module = GetModuleHandleW(L"musikcore.dll");
            auto length = module ? GetModuleFileNameW(module, dllPath, 32768) : 0;
            if (!length || length == 32768) {
                throw std::runtime_error("Unable to locate musikcore.dll");
            }
            auto pluginPath = (std::filesystem::path(dllPath).parent_path() / L"plugins").u8string();
            options.plugin_directory = pluginPath.c_str();
            options.wakeup = [](void* user) {
                ::PostMessage(static_cast<MainWindow*>(user)->m_hWnd, Wake, 0, 0);
            };
            options.wakeup_user_data = this;
            options.log = [](void* user, mc_log_level level, mc_string_view tag, mc_string_view message) {
                if (level >= MC_LOG_WARNING) {
                    auto* self = static_cast<MainWindow*>(user);
                    std::wstring text;
                    if (tag.length) {
                        text = Wide({ tag.data, tag.length }) + L" ? ";
                    }
                    if (message.length) {
                        text += Wide({ message.data, message.length });
                    }
                    self->activityLog.Append(text);
                }
            };
            options.log_user_data = this;
            server = LoadServer();
            musikcore = std::make_unique<api::Context>(options);
            playback = std::make_unique<api::Playback>(musikcore->GetPlayback());
            playbackListener = playback->RegisterListener(
                [this](const mc_playback_event& notification) {
                    this->UpdatePlayback();
                    if (notification.type == MC_PLAYBACK_CHANGED_TRACK || notification.type == MC_PLAYBACK_CHANGED_TARGET) {
                        this->ReadCover();
                    }
                });
            queueListener = playback->RegisterQueueListener(
                [this](const mc_play_queue_event&) {
                    if (this->showQueue) {
                        this->RefreshQueue();
                    }
                });
            indexer = std::make_unique<api::Indexer>(*musikcore);
            indexerListener = indexer->RegisterListener(
                [this](const mc_indexer_event& notification) {
                    if (notification.type > MC_INDEXER_CANCELLED) {
                        return;
                    }
                    auto text = L"Indexing: " + std::to_wstring(notification.payload.updates) + L" tracks processed";
                    this->status.SetWindowText(text.c_str());
                    if (notification.type == MC_INDEXER_FINISHED || notification.type == MC_INDEXER_CANCELLED) {
                        this->RefreshCategories();
                        if (this->selectedPlaylist && !this->browsingRemote) {
                            this->OpenSelectedPlaylist();
                        }
                        else {
                            this->Refresh();
                        }
                    }
                });
            playlistListener = musikcore->RegisterPlaylistListener([this](const mc_playlist_event&) {
                this->RefreshPlaylists();
            });
            LoadCollection();
            UpdatePlayback();
            ReadCover();
            if (frameLayout.flexible && frameLayout.tree.Contains(DockItem::Equalizer)) {
                equalizer = CreateDockedEqualizer(*musikcore, m_hWnd);
                if (!equalizer) {
                    frameLayout.tree.Remove(DockItem::Equalizer);
                }
            }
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
        sourcePane.SetZoom(frameLayout.zoomPercent);
        LOGFONTW face {};
        face.lfHeight = -MulDiv(8, GetDpiForWindow(m_hWnd) * frameLayout.zoomPercent, 7200);
        wcscpy_s(face.lfFaceName, L"Tahoma");
        HFONT oldRegular = regularFont, oldBold = boldFont;
        regularFont = CreateFontIndirectW(&face);
        face.lfWeight = FW_BOLD;
        boldFont = CreateFontIndirectW(&face);
        for (HWND control : { settingsButton.m_hWnd, eqButton.m_hWnd, visualsButton.m_hWnd, libraryChoice.m_hWnd,
                 transport.elapsed.m_hWnd, transport.durationLabel.m_hWnd, transport.volumeLabel.m_hWnd, transport.volumePercent.m_hWnd, sidebar.m_hWnd, search.m_hWnd,
                 trackList.control.m_hWnd, transport.previous.m_hWnd, transport.playPause.m_hWnd, transport.stop.m_hWnd,
                 transport.next.m_hWnd, folders.m_hWnd, scan.m_hWnd, cancelScan.m_hWnd, transport.shuffle.m_hWnd,
                 transport.repeat.m_hWnd, transport.mute.m_hWnd, transport.nowPlaying.m_hWnd, transport.credits.m_hWnd,
                 status.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd, categories.artistHeading.m_hWnd,
                 categories.albumHeading.m_hWnd })
        {
            ::SendMessage(control, WM_SETFONT, (WPARAM) regularFont, TRUE);
        }
        status.SetFont(boldFont);
        categories.genres.SetFont(regularFont);
        categories.genreHeading.SetFont(regularFont);
        equalizerHeading.SetFont(regularFont);
        TabCtrl_SetItemSize(libraryChoice, Scale(88), Scale(27));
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
        frameLayout.EndResize();
        Relayout();
        return 0;
    }
    LRESULT OnSize(UINT, WPARAM, LPARAM value, BOOL&) {
        ArrangeChildren();
        return 0;
    }

    int TabPaneEdge() const {
        return Scale(FrameLayout::ToolbarHeight) - Scale(4);
    }

    void ArrangeChildren() {
        RECT client {};
        GetClientRect(&client);
        int topHeight = Scale(FrameLayout::ToolbarHeight);
        int margin = Scale(3);
        auto place = [this](HWND child, HWND after, const RECT& bounds) {
            RECT current {};
            ::GetWindowRect(child, &current);
            ::MapWindowPoints(nullptr, this->m_hWnd, reinterpret_cast<POINT*>(&current), 2);
            if (!EqualRect(&current, &bounds)) {
                ::SetWindowPos(child, after, bounds.left, bounds.top, bounds.right - bounds.left,
                    bounds.bottom - bounds.top, SWP_NOACTIVATE);
            }
        };
        place(libraryChoice, HWND_BOTTOM, { 0, 0, client.right, topHeight });
        int buttonWidth = Scale(23);
        // Match the gutter's parity so the toolbar has equal space above and below.
        buttonWidth += (TabPaneEdge() - buttonWidth) & 1;
        int buttonTop = (TabPaneEdge() - buttonWidth) / 2;
        const bool foldersEnabled = !this->browsingRemote && !this->connecting;
        if (bool(this->folders.IsWindowEnabled()) != foldersEnabled) {
            this->folders.EnableWindow(foldersEnabled);
        }
        HWND tools[] { settingsButton, eqButton, folders };
        for (int i = 0; i < 3; ++i) {
            int x = client.right - margin - buttonWidth * (i + 1) - margin * i;
            place(tools[i], HWND_TOP, { x, buttonTop, x + buttonWidth, buttonTop + buttonWidth });
        }
        frameLayout.Arrange(m_hWnd, { sourcePane.Window(), status, coverView, equalizer, equalizerHeading, visualsButton }, categories,
            trackList, transport, BrowseVisible(), showGenres, cover.Reveal());
        RequestVisible();
    }

    LRESULT OnDividerCursor(UINT, WPARAM child, LPARAM, BOOL& handled) {
        POINT p {};
        GetCursorPos(&p);
        ScreenToClient(&p);
        if (frameLayout.flexible && (HWND) child == m_hWnd) {
            POINT logical { frameLayout.Logical(m_hWnd, p.x), frameLayout.Logical(m_hWnd, p.y) };
            int direction = treeResizing ? treeResizeDirection : frameLayout.tree.ResizeDirectionAt(logical);
            if (direction) {
                SetCursor(LoadCursor(nullptr, direction == 1 ? IDC_SIZEWE : IDC_SIZENS));
                return TRUE;
            }
            handled = FALSE;
            return 0;
        }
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
        if (!frameLayout.playbackFloating && !frameLayout.tree.Contains(DockItem::Playback) &&
            (frameLayout.playbackTop ? pointer.y < Scale(62) : pointer.y >= bounds.bottom - Scale(62)))
        {
            BeginDockGesture(DockPane::None, 5, pointer);
            return 0;
        }
        if (frameLayout.flexible) {
            POINT logical { frameLayout.Logical(m_hWnd, pointer.x), frameLayout.Logical(m_hWnd, pointer.y) };
            if (frameLayout.tree.ResizeAt(logical, {})) {
                treeResizing = true;
                frameLayout.BeginResize();
                treeResizeDirection = frameLayout.tree.ResizeDirectionAt(logical);
                treeResizePoint = logical;
                SetCapture();
            }
            return 0;
        }
        draggingDivider = frameLayout.DividerAt(m_hWnd, pointer, BrowseVisible());
        if (draggingDivider) {
            frameLayout.BeginResize();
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
            if (index >= 0 && size_t(index) < playlists.size() && (categoryTrackDrag ? CategoryDropCompatible(playlists[index]) : dragSelection.Accepts(playlists[index]))) {
                target.playlistRow = row;
            }
        }
        else if (child == trackList.control && !categoryTrackDrag && (selectedPlaylist || (showQueue && dragSelection.ids.size() == 1))) {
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
        if (treeResizing) {
            POINT logical { frameLayout.Logical(m_hWnd, pointer.x), frameLayout.Logical(m_hWnd, pointer.y) };
            POINT delta { logical.x - treeResizePoint.x, logical.y - treeResizePoint.y };
            if (frameLayout.tree.ResizeAt(treeResizePoint, delta)) {
                treeResizePoint = logical;
                ArrangeChildren();
            }
            return 0;
        }
        if (pendingDock != DockPane::None || pendingCategory >= 0) {
            int x = std::max(1, GetSystemMetricsForDpi(SM_CXDRAG, GetDpiForWindow(m_hWnd)) / 2);
            int y = std::max(1, GetSystemMetricsForDpi(SM_CYDRAG, GetDpiForWindow(m_hWnd)) / 2);
            if (std::abs(pointer.x - dragOrigin.x) < x && std::abs(pointer.y - dragOrigin.y) < y) {
                return 0;
            }
            if (pendingCategory >= 0) {
                if (!frameLayout.flexible) {
                    this->frameLayout.PrepareDocking(m_hWnd, this->showGenres, this->BrowseVisible());
                }
                categoryDrag = pendingCategory;
                pendingCategory = -1;
                const wchar_t* labels[] { L"Genres", L"Artists", L"Albums", L"Equalizer", L"Sources", L"Playback" };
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
            UpdatePaneDrop(point);
            dockDragLabel.SetWindowPos(HWND_TOP, point.x + Scale(12), point.y + Scale(16), Scale(90), Scale(26),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
            SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            return 0;
        }
        if (docking != DockPane::None) {
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            const auto previousHover = this->dockHover;
            dockHover = frameLayout.DockTarget(m_hWnd, dividerGuide, docking, pointer);
            dockDragLabel.SetWindowPos(HWND_TOP, pointer.x + Scale(12), pointer.y + Scale(16), Scale(90), Scale(26),
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
            if (previousHover != this->dockHover) {
                for (int i = 0; i < 2; ++i) {
                    this->dockTargets[i].Invalidate(FALSE);
                }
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
    struct PlaylistSelection {
        std::vector<int64_t> ids;
        std::string commonSource;

        bool Accepts(const api::PlaylistEntry& target) const {
            return !ids.empty() && (!target.sourceId || commonSource == std::to_string(*target.sourceId));
        }
    };

    std::vector<int> SelectedTrackRows(int anchor) const {
        if (!trackList.window || anchor < 0 || size_t(anchor) >= trackList.window->Result().Size()) {
            return {};
        }
        if (!trackList.control.GetItemState(anchor, LVIS_SELECTED)) {
            return { anchor };
        }
        std::vector<int> rows;
        rows.reserve(trackList.control.GetSelectedCount());
        for (int row = -1; (row = trackList.control.GetNextItem(row, LVNI_SELECTED)) >= 0;) {
            rows.push_back(row);
        }
        return rows;
    }

    PlaylistSelection CollectSelection(int anchor) const {
        PlaylistSelection selection;
        const auto scope = selectedSources[browsingRemote ? 1 : 0];
        const bool scopedSearch = scope.has_value() && !selectedPlaylist && !showQueue;
        if (scopedSearch) {
            selection.commonSource = std::to_string(*scope);
        }
        // Preserve the displayed order even for sorted views and nonadjacent selections.
        for (int row : SelectedTrackRows(anchor)) {
            if (!scopedSearch && (selection.ids.empty() || !selection.commonSource.empty())) {
                auto view = trackList.DisplayRow(row);
                auto source = view ? view->Value(MC_TRACK_FIELD_SOURCE_ID) : std::string();
                if (selection.ids.empty()) {
                    selection.commonSource = source;
                }
                else if (source != selection.commonSource) {
                    selection.commonSource.clear();
                }
            }
            selection.ids.push_back(trackList.window->Result().Id(trackList.SourceRow(row)));
        }
        return selection;
    }

    bool CategoryDropCompatible(const api::PlaylistEntry& target) const {
        auto source = selectedSources[browsingRemote ? 1 : 0];
        return !target.sourceId || (source && *target.sourceId == *source);
    }

    bool PrepareCategoryAction(LPNMHDR header, int row) {
        if (!library || !musikcore || showQueue || selectedPlaylist || row < 0 || writePending) {
            return false;
        }
        auto field = CategoryFor(header->idFrom);
        if (row > 0 && !categories.Select(field, row)) {
            return false;
        }
        categorySelectionChanges = {};
        trackList.ResetLibrarySort();
        RefreshCategories(true);
        Refresh();
        return true;
    }

    void QueryCategoryTracks(std::function<void(api::TrackList)> complete) {
        int length = search.GetWindowTextLength();
        std::wstring value(length + 1, L'\0');
        search.GetWindowText(value.data(), length + 1);
        value.resize(length);
        auto text = Utf8(value);
        api::TrackSearch query;
        query.filter.trackFilter = text;
        query.filter.selections = categories.EffectiveSelections(categories.constraints);
        query.order = trackList.order;
        auto version = trackList.generation;
        library->OpenTrackSearch(*musikcore, query,
            [this, version, complete = std::move(complete)](mc_result result, api::TrackList tracks, std::string_view) {
                if (closing || version != trackList.generation) return;
                if (result != MC_OK) {
                    Report(result);
                    return;
                }
                complete(std::move(tracks));
            });
    }

    void AppendCategoryTracks(const api::PlaylistEntry& playlist) {
        if (!CategoryDropCompatible(playlist)) return;
        QueryCategoryTracks([this, id = playlist.id](api::TrackList tracks) {
            if (writePending || tracks.Size() == 0) return;
            std::vector<int64_t> ids;
            ids.reserve(tracks.Size());
            for (size_t row = 0; row < tracks.Size(); ++row) ids.push_back(tracks.Id(row));
            try {
                library->AppendPlaylistByIds(*musikcore, id, ids,
                    [this](mc_result result, int64_t, std::string_view) {
                        writePending = false;
                        PlaylistWritten(result);
                    });
                writePending = true;
            }
            catch (const api::Error& error) {
                Report(error.Result());
            }
        });
    }

    LRESULT OnCategoryDrag(int, LPNMHDR header, BOOL&) {
        int row = reinterpret_cast<NMLISTVIEW*>(header)->iItem;
        try {
            if (PrepareCategoryAction(header, row)) {
                categoryTrackDrag = true;
                dragRow = row;
                dragVersion = trackList.generation;
                SetCapture();
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    LRESULT OnCategoryActivate(int, LPNMHDR header, BOOL&) {
        int row = reinterpret_cast<NMITEMACTIVATE*>(header)->iItem;
        try {
            if (PrepareCategoryAction(header, row)) {
                QueryCategoryTracks([this](api::TrackList tracks) {
                    if (tracks.Size() && playback) {
                        PlayLibraryTracks(tracks, 0);
                    }
                });
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    LRESULT OnTrackDrag(int, LPNMHDR header, BOOL&) {
        const int row = reinterpret_cast<NMLISTVIEW*>(header)->iItem;
        dragSelection = CollectSelection(row);
        draggedPlaylistRows.clear();
        if (selectedPlaylist) {
            for (int selected : SelectedTrackRows(row)) draggedPlaylistRows.push_back(trackList.SourceRow(selected));
        }
        if (!dragSelection.ids.empty()) {
            dragRow = row;
            dragVersion = trackList.generation;
            SetCapture();
        }
        return 0;
    }
    LRESULT OnLostCapture(UINT, WPARAM, LPARAM, BOOL&) {

        if (draggingDivider && pendingDividerExtent) {
            ApplyDividerExtent();
        }
        KillTimer(DividerTimer);
        dividerTimerPending = false;
        pendingDividerExtent.reset();
        ShowDropTarget({});
        dragRow = -1;
        dragSelection = {};
        draggedPlaylistRows.clear();
        categoryTrackDrag = false;
        if (draggingDivider || docking != DockPane::None) {
            dividerGuide.ShowWindow(SW_HIDE);
        }
        docking = DockPane::None;
        pendingDock = DockPane::None;
        pendingCategory = -1;
        categoryDrag = -1;
        categoryHover = -1;
        bool finishResize = treeResizing || draggingDivider;
        if (finishResize) {
            frameLayout.EndResize();
        }
        treeResizing = false;
        dockItemHover.reset();
        dockEdgeHover.reset();
        dockRootHover = false;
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
        if (finishResize && !closing) {
            Relayout();
        }
        return 0;
    }
    void RemovePlaylistRows(int anchor) {
        if (!selectedPlaylist || writePending) return;
        std::vector<size_t> rows;
        for (int row : SelectedTrackRows(anchor)) rows.push_back(trackList.SourceRow(row));
        if (rows.empty()) return;
        const auto playlist = selectedPlaylist;
        const auto ticket = collectionTicket;
        library->RemovePlaylistRows(*musikcore, playlist, rows,
            [this, playlist, ticket](mc_result result, int64_t, std::string_view) {
                writePending = false;
                if (result == MC_OK && ticket == collectionTicket && selectedPlaylist == playlist) {
                    pendingPlaylistSelection = std::vector<int64_t> {};
                    pendingSelectionPlaylist = playlist;
                }
                PlaylistWritten(result);
            });
        writePending = true;
    }

    void MovePlaylistRows(const std::vector<size_t>& rows, size_t destination) {
        if (!selectedPlaylist || writePending || rows.empty()) return;
        std::vector<int64_t> entryIds;
        entryIds.reserve(rows.size());
        for (auto row : rows) {
            entryIds.push_back(trackList.window->Result().PlaylistTrackId(row));
        }
        const auto playlist = selectedPlaylist;
        const auto ticket = collectionTicket;
        library->MovePlaylistRows(*musikcore, playlist, rows, destination,
            [this, playlist, ticket, entryIds = std::move(entryIds)](mc_result result, int64_t, std::string_view) mutable {
                writePending = false;
                if (result == MC_OK && ticket == collectionTicket && selectedPlaylist == playlist) {
                    pendingPlaylistSelection = std::move(entryIds);
                    pendingSelectionPlaylist = playlist;
                }
                PlaylistWritten(result);
            });
        writePending = true;
    }

    void MoveRow(int from, int to) {
        if (!trackList.window || writePending || from < 0 || to < 0 ||
            size_t(from) >= trackList.window->Result().Size() ||
            size_t(to) >= trackList.window->Result().Size() || from == to) return;
        auto source = trackList.SourceRow(from);
        auto target = trackList.SourceRow(to);
        if (showQueue && visibleQueue) {
            Report(playback->Move(*visibleQueue, source, target));
        }
        else if (selectedPlaylist) {
            MovePlaylistRows({ source }, target + (target > source ? 1 : 0));
        }
    }

    void AppendSelection(const PlaylistSelection& selection, const api::PlaylistEntry& playlist) {
        if (writePending || !trackList.window || !selection.Accepts(playlist)) {
            return;
        }
        library->AppendPlaylistByIds(*musikcore, playlist.id, selection.ids,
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
    struct FloatingPane {
        MainWindow* owner = nullptr;
        int index = 0;
        HWND window = nullptr;
        HWND heading = nullptr;
        bool moving = false;
        SIZE initial {};
        std::vector<std::pair<HWND, RECT>> children;
    };

    static LRESULT CALLBACK FloatingProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
        auto* pane = reinterpret_cast<FloatingPane*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            pane = static_cast<FloatingPane*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            pane->window = hwnd;
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pane));
        }
        if (!pane) {
            return ::DefWindowProcW(hwnd, message, w, l);
        }
        if (message == WM_ERASEBKGND || message == WM_PRINTCLIENT) {
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            SetDCBrushColor((HDC) w, Theme::Current().background);
            FillRect((HDC) w, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
            return TRUE;
        }
        if (message == WM_SIZE && pane->initial.cx && pane->initial.cy) {
            if (pane->index == 5 && pane->heading && !pane->children.empty()) {
                auto& owner = *pane->owner;
                const int header = owner.Scale(20);
                ::SetWindowPos(pane->heading, nullptr, 0, 0, LOWORD(l), header, SWP_NOZORDER | SWP_NOACTIVATE);
                owner.frameLayout.ArrangeFloatingPlayback(hwnd, header, owner.coverView, owner.visualsButton,
                    owner.transport, owner.cover.Reveal());
                return 0;
            }
            struct Placement {
                HWND child;
                int x, y, width, height;
            };
            std::vector<Placement> pending;
            HDWP positions = BeginDeferWindowPos(static_cast<int>(pane->children.size()) + 1);
            auto move = [&](HWND child, int x, int y, int width, int height) {
                pending.push_back({ child, x, y, width, height });
                if (positions) {
                    positions =
                        ::DeferWindowPos(positions, child, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
                    if (!positions) {
                        for (const auto& item : pending) {
                            ::SetWindowPos(item.child, nullptr, item.x, item.y, item.width, item.height,
                                SWP_NOZORDER | SWP_NOACTIVATE);
                        }
                    }
                }
                else {
                    ::SetWindowPos(child, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
                }
            };
            if (pane->heading) {
                move(pane->heading, 0, 0, LOWORD(l), pane->owner->Scale(20));
            }
            for (size_t i = 0; i < pane->children.size(); ++i) {
                const auto& entry = pane->children[i];
                if (pane->index < 4 && pane->children.size() == 2) {
                    int headingHeight = std::min<int>(HIWORD(l), pane->owner->Scale(17));
                    int top = i == 0 ? 0 : headingHeight;
                    int height = i == 0 ? headingHeight : std::max(0, int(HIWORD(l)) - headingHeight);
                    move(entry.first, 0, top, LOWORD(l), height);
                }
                else {
                    auto r = entry.second;
                    int x = MulDiv(r.left, LOWORD(l), pane->initial.cx);
                    int y = MulDiv(r.top, HIWORD(l), pane->initial.cy);
                    int right = MulDiv(r.right, LOWORD(l), pane->initial.cx);
                    int bottom = MulDiv(r.bottom, HIWORD(l), pane->initial.cy);
                    move(entry.first, x, y, right - x, bottom - y);
                }
            }
            if (positions && !EndDeferWindowPos(positions)) {
                for (const auto& item : pending) {
                    ::SetWindowPos(
                        item.child, nullptr, item.x, item.y, item.width, item.height, SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
            return 0;
        }
        if (message == WM_MOVING) {
            pane->moving = true;
            POINT point {};
            GetCursorPos(&point);
            ::ScreenToClient(pane->owner->m_hWnd, &point);
            SendMessageW(pane->owner->m_hWnd, WM_APP + 60, pane->index, MAKELPARAM(point.x, point.y));
        }
        if (message == WM_EXITSIZEMOVE && pane->moving) {
            pane->moving = false;
            ::PostMessageW(pane->owner->m_hWnd, WM_APP + 61, pane->index, 0);
        }
        if (message == WM_CLOSE) {
            pane->owner->DockFloating(pane->index);
            return 0;
        }
        switch (message) {
            case WM_COMMAND:
            case WM_NOTIFY:
            case WM_DRAWITEM:
            case WM_MEASUREITEM:
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORLISTBOX:
            case WM_CTLCOLOREDIT:
            case WM_HSCROLL:
            case WM_VSCROLL:
            case WM_CONTEXTMENU:
                return SendMessageW(pane->owner->m_hWnd, message, w, l);
        }
        return ::DefWindowProcW(hwnd, message, w, l);
    }

    static LRESULT CALLBACK FloatingHeadingInput(
        HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto* pane = reinterpret_cast<FloatingPane*>(data);
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        if (message == WM_SIZE) {
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return result;
        }
        if (message == WM_PAINT) {
            PAINTSTRUCT paint {};
            HDC output = ::BeginPaint(hwnd, &paint);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                SetDCBrushColor(dc, Theme::Current().heading);
                FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, Theme::Current().headingText);
                SelectObject(dc, pane->owner->regularFont);
                wchar_t title[80] {};
                ::GetWindowTextW(hwnd, title, 80);
                RECT text = bounds;
                text.left += pane->owner->Scale(6);
                DrawTextW(dc, title, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            });
            ::EndPaint(hwnd, &paint);
            return 0;
        }
        if (message == WM_LBUTTONDOWN) {
            ReleaseCapture();
            POINT point {};
            GetCursorPos(&point);
            ::SendMessageW(pane->window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(point.x, point.y));
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    std::vector<HWND> PaneChildren(int index) {
        switch (index) {
            case 0:
                return { categories.genreHeading, categories.genres };
            case 1:
                return { categories.artistHeading, categories.artists };
            case 2:
                return { categories.albumHeading, categories.albums };
            case 3:
                return { equalizerHeading, equalizer };
            case 4:
                return { sourcePane.Window() };
            default:
                return { transport.shuffle, transport.repeat, transport.mute, visualsButton, transport.previous, transport.playPause,
                    transport.stop, transport.next, transport.nowPlaying, transport.credits, transport.elapsed,
                    transport.position, transport.durationLabel, transport.volumeLabel, transport.volume, transport.volumePercent, coverView };
        }
    }

    static DockItem PaneItem(int index) {
        const DockItem items[] { DockItem::Genres, DockItem::Artists, DockItem::Albums, DockItem::Equalizer,
            DockItem::Sources, DockItem::Playback };
        return items[index];
    }

    void UnhostPane(int index) {
        if (!floating[index]) {
            return;
        }
        auto pane = std::move(floating[index]);
        for (auto& child : pane->children) {
            ::SetParent(child.first, m_hWnd);
        }
        ::DestroyWindow(pane->window);
        if (index == 5) {
            frameLayout.playbackFloating = false;
        }
    }

    void DockFloating(int index) {
        if (!floating[index]) {
            return;
        }
        const SIZE originalSize = this->DockPaneSize(index);
        UnhostPane(index);
        frameLayout.tree.Move(PaneItem(index), DockItem::Tracks,
            index == 5 ? DockEdge::Bottom : DockEdge::Left, originalSize);
        CommitDocking();
    }

    RECT DockPaneBounds(int index) {
        RECT bounds {};
        for (HWND child : this->PaneChildren(index)) {
            if (!child || !::IsWindowVisible(child)) {
                continue;
            }
            RECT r {};
            ::GetWindowRect(child, &r);
            UnionRect(&bounds, &bounds, &r);
        }
        return bounds;
    }

    SIZE DockPaneSize(int index) {
        if (!this->floating[index] && this->frameLayout.flexible) {
            const RECT bounds = this->frameLayout.tree.Bounds(PaneItem(index));
            if (!IsRectEmpty(&bounds)) {
                return { bounds.right - bounds.left, bounds.bottom - bounds.top };
            }
        }
        RECT bounds = this->DockPaneBounds(index);
        if (const auto& pane = this->floating[index]) {
            ::GetClientRect(pane->window, &bounds);
            if (pane->heading) {
                bounds.bottom = std::max(bounds.top, bounds.bottom - this->Scale(20));
            }
        }
        return { this->frameLayout.Logical(m_hWnd, bounds.right - bounds.left),
            this->frameLayout.Logical(m_hWnd, bounds.bottom - bounds.top) };
    }

    void FloatPane(int index, POINT point) {
        if (floating[index]) {
            return;
        }
        auto children = PaneChildren(index);
        const RECT bounds = this->DockPaneBounds(index);
        if (IsRectEmpty(&bounds)) {
            return;
        }
        auto pane = std::make_unique<FloatingPane>();
        pane->owner = this;
        pane->index = index;
        pane->initial = { std::max(180L, bounds.right - bounds.left), std::max(70L, bounds.bottom - bounds.top) };
        int extraHeader = index >= 4 ? Scale(20) : 0;
        pane->initial.cy += extraHeader;
        static const wchar_t* titles[] { L"Genres", L"Artists", L"Albums", L"Equalizer", L"Sources", L"Playback" };
        WNDCLASSW wc {};
        wc.lpfnWndProc = FloatingProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"MusikcubeFloatingPane";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassW(&wc);
        POINT screen = point;
        ClientToScreen(&screen);
        DWORD style = WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN;
        RECT outer { 0, 0, pane->initial.cx, pane->initial.cy };
        AdjustWindowRectEx(&outer, style, FALSE, WS_EX_TOOLWINDOW);
        HWND host =
            CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, titles[index], style, screen.x - 40, screen.y - 20,
                outer.right - outer.left, outer.bottom - outer.top, m_hWnd, nullptr, wc.hInstance, pane.get());
        if (!host) {
            return;
        }
        ::ApplyCaptionTheme(host);
        if (extraHeader) {
            pane->heading = CreateWindowExW(0, L"STATIC", titles[index], WS_CHILD | WS_VISIBLE | SS_NOTIFY, 0, 0,
                pane->initial.cx, extraHeader, host, nullptr, wc.hInstance, nullptr);
            SetWindowSubclass(pane->heading, FloatingHeadingInput, 1, reinterpret_cast<DWORD_PTR>(pane.get()));
        }
        for (HWND child : children) {
            if (!child) {
                continue;
            }
            RECT r {};
            ::GetWindowRect(child, &r);
            OffsetRect(&r, -bounds.left, -bounds.top + extraHeader);
            pane->children.emplace_back(child, r);
            ::SetParent(child, host);
            ::SetWindowPos(
                child, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        floating[index] = std::move(pane);
        frameLayout.flexible = true;
        frameLayout.tree.Remove(PaneItem(index));
        if (index == 5) {
            frameLayout.playbackFloating = true;
        }
        ::ShowWindow(host, SW_SHOWNOACTIVATE);
        Relayout();
    }

    LRESULT OnFloatingMove(UINT, WPARAM index, LPARAM l, BOOL&) {
        categoryDrag = static_cast<int>(index);
        UpdatePaneDrop({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
        return 0;
    }

    LRESULT OnFloatingMoveEnd(UINT, WPARAM index, LPARAM, BOOL&) {
        auto target = dockItemHover;
        auto edge = dockEdgeHover;
        bool root = dockRootHover;
        BOOL handled = FALSE;
        OnLostCapture(0, 0, 0, handled);
        if (index < floating.size() && floating[index] && edge && (target || root)) {
            const SIZE originalSize = this->DockPaneSize(static_cast<int>(index));
            UnhostPane(static_cast<int>(index));
            if (root) {
                frameLayout.tree.MoveToRoot(PaneItem(static_cast<int>(index)), *edge, originalSize);
            }
            else {
                frameLayout.tree.Move(PaneItem(static_cast<int>(index)), *target, *edge, originalSize);
            }
            CommitDocking();
        }
        return 0;
    }

    LRESULT OnRelease(UINT, WPARAM, LPARAM l, BOOL&) {

        if (treeResizing) {
            ReleaseCapture();
            CommitDocking();
            return 0;
        }
        if (pendingDock != DockPane::None || pendingCategory >= 0) {
            ReleaseCapture();
            return 0;
        }
        if (categoryDrag >= 0) {
            int from = categoryDrag;
            UpdatePaneDrop({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            auto target = dockItemHover;
            auto edge = dockEdgeHover;
            bool root = dockRootHover;
            ReleaseCapture();
            if (edge && (target || root)) {
                const SIZE originalSize = this->DockPaneSize(from);
                UnhostPane(from);
                const auto item = PaneItem(from);
                frameLayout.flexible = true;
                if (root) {
                    frameLayout.tree.MoveToRoot(item, *edge, originalSize);
                }
                else {
                    frameLayout.tree.Move(item, *target, *edge, originalSize);
                }
                CommitDocking();
            }
            else {
                RECT client {};
                GetClientRect(&client);
                POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
                if (!PtInRect(&client, point)) {
                    FloatPane(from, point);
                }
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
                    if (frameLayout.flexible) {
                        frameLayout.tree.Move(
                            DockItem::Sources, DockItem::Tracks, *target ? DockEdge::Right : DockEdge::Left,
                            this->DockPaneSize(4));
                    }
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
        auto selection = std::move(dragSelection);
        auto movedRows = std::move(draggedPlaylistRows);
        bool wasCategoryDrag = categoryTrackDrag;
        if (GetCapture() == m_hWnd) {
            ReleaseCapture();
        }
        try {
            if (target.trackRow >= 0) {
                int insert = target.trackRow + int(target.after);
                if (selectedPlaylist) {
                    size_t gap = trackList.SourceRow(target.trackRow) + int(target.after);
                    MovePlaylistRows(movedRows, gap);
                }
                else {
                    MoveRow(from, insert - int(insert > from));
                }
            }
            else if (target.playlistRow >= 0) {
                int index = PlaylistIndex(target.playlistRow);
                if (index >= 0) {
                    if (wasCategoryDrag) {
                        AppendCategoryTracks(playlists[index]);
                    }
                    else {
                        AppendSelection(selection, playlists[index]);
                    }
                }
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        return 0;
    }

    LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&) {
        this->ShowWindow(SW_HIDE);
        this->DestroyWindow();
        return 0;
    }

    LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&) {
        closing = true;
        for (int i = 0; i < 6; ++i) {
            if (floating[i]) {
                DockFloating(i);
            }
        }
        KillTimer(CategoryRetryTimer);
        KillTimer(ArtworkTimer);
        if (musikcore) {
            transport.StopTimers(*musikcore, m_hWnd);
        }
        cover.Clear();
        ++categories.categoryGeneration;
        ++trackList.generation;
        ResetSummary();
        trackList.window.reset();
        playbackListener.UnregisterListener();
        queueListener.UnregisterListener();
        indexerListener.UnregisterListener();
        playlistListener.UnregisterListener();
        indexer.reset();
        playback.reset();
        musikcore.reset();
        DeleteObject(regularFont);
        DeleteObject(boldFont);
        PostQuitMessage(0);
        return 0;
    }

    LRESULT OnMenuChar(UINT, WPARAM key, LPARAM menu, BOOL& handled) {
        LRESULT result = 0;
        if (Theme::MenuChar(reinterpret_cast<HMENU>(menu), LOWORD(key), result)) {
            return result;
        }
        handled = FALSE;
        return 0;
    }

    LRESULT OnMeasureItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        if (Theme::MeasureMenu(*reinterpret_cast<MEASUREITEMSTRUCT*>(value))) {
            return TRUE;
        }
        if (id != Sidebar) {
            handled = FALSE;
            return 0;
        }
        reinterpret_cast<MEASUREITEMSTRUCT*>(value)->itemHeight = Scale(26);
        return TRUE;
    }

    static LRESULT CALLBACK LibraryTabsInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        if (message == TCM_GETITEMRECT) {
            return DefSubclassProc(hwnd, message, w, l);
        }
        RECT firstTab {};
        int offset = TabCtrl_GetItemRect(hwnd, 0, &firstTab)
            ? self.TabPaneEdge() + 1 - firstTab.bottom : 0;
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK ||
            message == WM_MOUSEMOVE) {
            l = MAKELPARAM(GET_X_LPARAM(l), GET_Y_LPARAM(l) - offset);
        }
        if (message == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (message == WM_MOUSELEAVE || message == WM_SIZE || message == WM_THEMECHANGED ||
            message == WM_SETFONT || message == WM_ENABLE || message == WM_SETFOCUS ||
            message == WM_KILLFOCUS || message == TCM_SETCURSEL) {
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return result;
        }
        if (message == WM_PAINT || message == WM_PRINTCLIENT) {
            PAINTSTRUCT ps {};
            HDC output = message == WM_PAINT ? ::BeginPaint(hwnd, &ps) : reinterpret_cast<HDC>(w);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                const auto& palette = Theme::Current();
                const COLORREF strip = palette.tabStrip;
                const COLORREF page = palette.tabSurface;
                const COLORREF edge = palette.tabEdge;
                const COLORREF hover = palette.tabHover;
                HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                SelectObject(dc, brush);
                SetDCBrushColor(dc, strip);
                FillRect(dc, &bounds, brush);
                RECT surface = bounds;
                surface.top = self.TabPaneEdge();
                RECT seam = surface;
                seam.top--;
                seam.bottom = surface.top;
                SetDCBrushColor(dc, edge);
                FillRect(dc, &seam, brush);
                SetDCBrushColor(dc, page);
                FillRect(dc, &surface, brush);
                SelectObject(dc, GetStockObject(DC_PEN));
                SetDCPenColor(dc, palette.tabOutline);
                POINT cursor {};
                GetCursorPos(&cursor);
                ::ScreenToClient(hwnd, &cursor);
                SetBkMode(dc, TRANSPARENT);
                SelectObject(dc, self.regularFont);
                int selected = TabCtrl_GetCurSel(hwnd);
                int count = TabCtrl_GetItemCount(hwnd);
                for (int order = 0; order < count; ++order) {
                    int i = selected >= 0 && order >= selected
                        ? (order == count - 1 ? selected : order + 1) : order;
                    RECT rect {};
                    if (!TabCtrl_GetItemRect(hwnd, i, &rect)) {
                        continue;
                    }
                    OffsetRect(&rect, 0, offset);
                    const bool active = i == selected;
                    const bool hot = cursor.y < seam.top && PtInRect(&rect, cursor) != FALSE;
                    if (active || hot) {
                        SetDCBrushColor(dc, active ? page : hover);
                        RECT body = rect;
                        InflateRect(&body, -self.Scale(1), 0);
                        const int radius = self.Scale(10);
                        const int foot = self.Scale(4);
                        const int base = active ? surface.top : seam.top;
                        // Draw the filled outline with antialiasing, including the outward lower corners.
                        {
                            Gdiplus::Graphics graphics(dc);
                            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                            if (!active) {
                                // Keep the antialiased hover edge above the track.
                                graphics.SetClip(Gdiplus::Rect(bounds.left, bounds.top,
                                    bounds.right - bounds.left, seam.top - bounds.top));
                            }
                            Gdiplus::GraphicsPath path;
                            path.StartFigure();
                            path.AddBezier(body.left - foot, base, body.left, base,
                                body.left, base - foot, body.left, base - foot);
                            path.AddLine(body.left, base - foot, body.left, body.top + radius);
                            path.AddBezier(body.left, body.top + radius, body.left, body.top + radius / 2,
                                body.left + radius / 2, body.top, body.left + radius, body.top);
                            path.AddLine(body.left + radius, body.top, body.right - radius, body.top);
                            path.AddBezier(body.right - radius, body.top, body.right - radius / 2, body.top,
                                body.right, body.top + radius / 2, body.right, body.top + radius);
                            path.AddLine(body.right, body.top + radius, body.right, base - foot);
                            path.AddBezier(body.right, base - foot, body.right, base - foot,
                                body.right, base, body.right + foot, base);
                            path.CloseFigure();
                            auto color = [](COLORREF value) {
                                return Gdiplus::Color(255, GetRValue(value), GetGValue(value), GetBValue(value));
                            };
                            Gdiplus::SolidBrush fill(color(active ? page : hover));
                            graphics.FillPath(&fill, &path);
                            if (active) {
                                Gdiplus::Pen outline(color(palette.tabOutline), 1.0f);
                                graphics.DrawPath(&outline, &path);
                            }
                        }
                        if (active) {
                            // Open the bottom border into the identically colored content strip.
                            RECT join { body.left - foot, base, body.right + foot + 1, base + 1 };
                            SetDCBrushColor(dc, page);
                            FillRect(dc, &join, brush);
                            RECT highlight { body.left + radius, body.top, body.right - radius, body.top + 1 };
                            SetDCBrushColor(dc, palette.tabHighlight);
                            FillRect(dc, &highlight, brush);
                        }
                        else {
                            SetDCBrushColor(dc, edge);
                            FillRect(dc, &seam, brush);
                        }
                    }
                    SetTextColor(dc, ::IsWindowEnabled(hwnd) ? palette.foreground : GetSysColor(COLOR_GRAYTEXT));
                    wchar_t label[80] {};
                    TCITEMW item {};
                    item.mask = TCIF_TEXT;
                    item.pszText = label;
                    item.cchTextMax = _countof(label);
                    TabCtrl_GetItem(hwnd, i, &item);
                    UINT textFlags = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
                    RECT textRect = rect;
                    const int size = self.Scale(16);
                    if (HICON icon = AppIcon(i == 0 ? L"computer" : L"network-server", size, active)) {
                        SIZE textSize {};
                        GetTextExtentPoint32W(dc, label, lstrlenW(label), &textSize);
                        const int gap = self.Scale(4);
                        const int x = (rect.left + rect.right - size - gap - textSize.cx) / 2;
                        DrawIconEx(dc, x, (rect.top + rect.bottom - size) / 2, icon,
                            size, size, 0, nullptr, DI_NORMAL);
                        textRect.left = x + size + gap;
                        textFlags = (textFlags & ~DT_CENTER) | DT_LEFT;
                    }
                    DrawTextW(dc, label, -1, &textRect, textFlags);
                    if (i == selected && GetFocus() == hwnd &&
                        !(SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
                        RECT focus = rect;
                        InflateRect(&focus, -3, -3);
                        DrawFocusRect(dc, &focus);
                    }
                }
            });
            if (message == WM_PAINT) {
                ::EndPaint(hwnd, &ps);
            }
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK ToolbarButtonInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        if (message == WM_PAINT || message == WM_PRINTCLIENT) {
            auto& self = *reinterpret_cast<MainWindow*>(data);
            PAINTSTRUCT paint {};
            const HDC dc = message == WM_PAINT ? ::BeginPaint(hwnd, &paint) : reinterpret_cast<HDC>(w);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            UINT state = (::SendMessageW(hwnd, BM_GETSTATE, 0, 0) & BST_PUSHED) ? ODS_SELECTED : 0;
            if (::GetFocus() == hwnd) {
                state |= ODS_FOCUS;
            }
            if (::SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) {
                state |= ODS_NOFOCUSRECT;
            }
            self.DrawToolbarButton(hwnd, dc, bounds, state);
            if (message == WM_PAINT) {
                ::EndPaint(hwnd, &paint);
            }
            return 0;
        }
        if (message == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        else if (message == WM_MOUSELEAVE || message == WM_ENABLE || message == WM_SETFOCUS || message == WM_KILLFOCUS) {
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    void DrawToolbarButton(HWND button, HDC dc, const RECT& bounds, UINT state) {
        const auto id = ::GetDlgCtrlID(button);
        POINT cursor {};
        GetCursorPos(&cursor);
        ::ScreenToClient(button, &cursor);
        bool hover = PtInRect(&bounds, cursor);
        bool pressed = (state & ODS_SELECTED) != 0 ||
            (id == Shuffle && transport.shuffleActive) || (id == Repeat && transport.repeatActive) ||
            (id == Mute && transport.muteActive);
        const auto& palette = Theme::Current();
        COLORREF fill = pressed ? palette.controlPressed : hover ? palette.controlHover : palette.control;
        SetDCBrushColor(dc, fill);
        FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, palette.border);
        FrameRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        if (pressed) {
            RECT inner = bounds;
            InflateRect(&inner, -1, -1);
            SetDCBrushColor(dc, palette.controlHover);
            FrameRect(dc, &inner, (HBRUSH) GetStockObject(DC_BRUSH));
        }
        HICON icon = (HICON) SendMessageW(button, BM_GETIMAGE, IMAGE_ICON, 0);
        int size = Scale(16);
        if (id == Folders || id == 2620 || id == 2621) {
            size += (bounds.right - bounds.left - size) & 1;
        }
        DrawIconEx(dc, (bounds.left + bounds.right - size) / 2 + (pressed ? 1 : 0),
            (bounds.top + bounds.bottom - size) / 2 + (pressed ? 1 : 0), icon, size, size, 0, nullptr, DI_NORMAL);
        if ((state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT)) {
            SetDCBrushColor(dc, palette.accent);
            FrameRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }

    LRESULT OnDrawItem(UINT, WPARAM id, LPARAM value, BOOL& handled) {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(value);
        if (Theme::DrawMenu(*item)) {
            return TRUE;
        }
        if (id == Folders || (id >= 2620 && id <= 2622) || (id >= Previous && id <= Next) ||
            id == Shuffle || id == Repeat || id == Mute) {
            this->DrawToolbarButton(item->hwndItem, item->hDC, item->rcItem, item->itemState);
            return TRUE;
        }
        if (id == 2403 || item->hwndItem == this->transport.nowPlaying.m_hWnd) {
            this->transport.DrawTrackInfo(*item, this->regularFont, this->boldFont);
            return TRUE;
        }
        if (id == 2401) {
            PaintBuffered(item->hDC, item->rcItem, [&](HDC dc) {
                cover.Draw(dc, item->rcItem);
            });
            return TRUE;
        }
        if (id == 2402) {
            wchar_t caption[512] {};
            status.GetWindowText(caption, 512);
            bool showSpectrum = trackList.window && trackList.window->Result().Size();
            DrawSummaryBar(item->hDC, item->rcItem, boldFont, caption, showSpectrum ? &transport.spectrum : nullptr);
            return TRUE;
        }
        if (id != Sidebar) {
            handled = FALSE;
            return 0;
        }
        // Native size handling can draw rows before their siblings have finished moving.
        if (this->sidebarSizing && !this->sidebarPrinting) {
            return TRUE;
        }
        const int row = static_cast<int>(item->itemID);
        const bool heading = IsSidebarHeading(row);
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
        else if (row >= 0 && size_t(row) < sidebarRows.size() && sidebarRows[row].source >= 0) {
            const auto& label = sourceEntries[sidebarRows[row].source].second;
            kind = label == L"Audio CDs" || label == L"Audio CD" ? L"media-optical-audio" : L"folder";
        }
        const int size = Scale(16);
        return DrawSidebarItem(*item, heading, boldFont, heading ? nullptr : AppIcon(kind, size), size,
            row == dropPlaylistRow, row == hoverSidebarRow, CanAddPlaylist(row),
            row == pressedAddRow && row == hoverAddRow ? 2
                : row == hoverAddRow                   ? 1
                                                       : 0,
            playlistEditor && row == playlistEditRow, row == 3 && search.GetWindowTextLength() > 0, !sidebarPrinting);
    }

    LRESULT OnBackground(UINT, WPARAM dc, LPARAM, BOOL&) {
        RECT bounds;
        GetClientRect(&bounds);
        SetDCBrushColor((HDC) dc, Theme::Current().background);
        FillRect((HDC) dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
        return TRUE;
    }

    LRESULT OnStaticColor(UINT, WPARAM dc, LPARAM control, BOOL&) {
        if ((HWND) control == dockDragLabel.m_hWnd) {
            SetTextColor((HDC) dc, Theme::Current().dockText);
            SetBkColor((HDC) dc, Theme::Current().dockActive);
            SetDCBrushColor((HDC) dc, Theme::Current().dockActive);
            return (LRESULT) GetStockObject(DC_BRUSH);
        }
        for (int i = 0; i < 8; ++i) {
            if ((HWND) control == dockTargets[i].m_hWnd) {
                bool selected = categoryDrag >= 0
                    ? dockEdgeHover && static_cast<int>(*dockEdgeHover) == i % 4 && dockRootHover == (i >= 4)
                    : i < 2 && dockHover && *dockHover == (docking == DockPane::Playback ? i == 0 : i == 1);
                SetTextColor((HDC) dc, Theme::Current().dockText);
                SetBkColor((HDC) dc, selected ? Theme::Current().dockActive : Theme::Current().dockTarget);
                SetDCBrushColor((HDC) dc, selected ? Theme::Current().dockActive : Theme::Current().dockTarget);
                return (LRESULT) GetStockObject(DC_BRUSH);
            }
        }
        HWND headings[] { categories.genreHeading, categories.artistHeading, categories.albumHeading };
        if (categoryDrag >= 0 && categoryHover >= 0 && categoryHover != categoryDrag &&
            (HWND) control == headings[categoryHover])
        {
            SetTextColor((HDC) dc, Theme::Current().dockText);
            SetBkColor((HDC) dc, Theme::Current().dockActive);
            SetDCBrushColor((HDC) dc, Theme::Current().dockActive);
            return (LRESULT) GetStockObject(DC_BRUSH);
        }
        bool caption = (HWND) control == categories.artistHeading || (HWND) control == categories.albumHeading ||
            (HWND) control == categories.genreHeading || (HWND) control == equalizerHeading;
        auto color = caption ? Theme::Current().heading : Theme::Current().background;
        SetTextColor((HDC) dc, caption ? Theme::Current().headingText : Theme::Current().foreground);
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
        if (id == ArtworkTimer) {
            this->UpdateArtworkAnimation();
            return 0;
        }
        if (id == CategoryRetryTimer) {
            KillTimer(CategoryRetryTimer);
            categories.RetryPages();
        }
        if (id == DividerTimer) {
            KillTimer(DividerTimer);
            dividerTimerPending = false;
            ApplyDividerExtent();
        }
        if (id == PlaybackPanel::ClockTimer && playback) {
            try {
                if (auto s = playback->State()) {
                    transport.DisplayTime(*s);
                }
            }
            catch (const api::Error& e) {
                Report(e.Result());
            }
        }
        if (id == PlaybackPanel::SpectrumTimer) {
            transport.TickSpectrum(*musikcore, m_hWnd, status);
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
            searchRefreshPending = false;
            RefreshCategories();
            Refresh();
        }
        return 0;
    }

    bool ResetTrackSearch() {
        const bool hadSearch = this->search.GetWindowTextLength() > 0;
        if (hadSearch) {
            this->search.SetWindowText(L"");
        }
        this->KillTimer(1);
        searchRefreshPending = false;
        return hadSearch;
    }

    LRESULT OnSearchChanged(WORD, WORD, HWND, BOOL&) {
        RECT row {};
        if (this->sidebar.GetItemRect(3, &row) != LB_ERR) {
            this->sidebar.InvalidateRect(&row, FALSE);
        }
        if ((showQueue || selectedPlaylist) && search.GetWindowTextLength() > 0) {
            sidebar.SetCurSel(1);
            this->SelectSidebar(false);
        }
        SetTimer(1, 300);
        searchRefreshPending = true;
        return 0;
    }
    void UpdateLibraryToggle() { libraryChoice.SetCurSel(browsingRemote ? 1 : 0); }
    LRESULT OnLibraryChoice(int, LPNMHDR, BOOL&) {
        int choice = libraryChoice.GetCurSel();
        if (choice == 0) {
            if (browsingRemote || connecting) {
                SendMessage(WM_COMMAND, 2250);
            }
        }
        else if (choice == 1 && !browsingRemote && !connecting) {
            if ((!server.connectLocal && server.host.empty()) || connectionDraft) {
                SendMessage(WM_COMMAND, 2251);
            }
            else {
                StartRemote(server);
            }
        }
        UpdateLibraryToggle();
        return 0;
    }
    LRESULT OnCollection(WORD, WORD command, HWND, BOOL&) {
        try {
            if (command == 2250) {
                ++connectionTicket;
                connecting = false;
                UpdateLibraryToggle();
                const auto result = musikcore->SelectLibrary(MC_LIBRARY_LOCAL);
                if (result != MC_OK) {
                    Report(result);
                    return 0;
                }
                LoadCollection();
                SaveLibrarySelection();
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
        Server endpoint = settings;
        if (settings.connectLocal) {
            const auto fields = api::ReadPluginSettings(*musikcore, "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9");
            if (!fields) {
                status.SetWindowText(L"The local server plugin is unavailable.");
                return;
            }
            endpoint = Server{};
            endpoint.host = L"127.0.0.1";
            for (const auto& field : *fields) {
                if (field.key == "use_ipv6" && std::get<bool>(field.value)) {
                    endpoint.host = L"localhost";
                }
                else if (field.key == "password") {
                    endpoint.password = Wide(std::get<std::string>(field.value));
                }
                else if (field.key == "websocket_server_port") {
                    const auto port = std::get<int32_t>(field.value);
                    if (port > 0 && port <= UINT16_MAX) endpoint.metadata = port;
                }
                else if (field.key == "http_server_port") {
                    const auto port = std::get<int32_t>(field.value);
                    if (port > 0 && port <= UINT16_MAX) endpoint.audio = port;
                }
            }
        }
        const auto ticket = ++connectionTicket;
        if (remote && connectedEndpoint && connectedEndpoint->MatchesEndpoint(endpoint) &&
            remote->State() == MC_REMOTE_CONNECTED) {
            try {
                SelectRemote(remote, settings, endpoint);
            }
            catch (const api::Error& error) {
                ConnectionFailed(endpoint, error.Result(), error.what());
            }
            return;
        }
        connecting = true;
        UpdateLibraryToggle();
        auto notice = L"Connecting to " + endpoint.host + L"...";
        status.SetWindowText(notice.c_str());
        try {
            auto host = Utf8(endpoint.host), password = Utf8(endpoint.password);
            mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
            options.host = host.c_str();
            options.password = password.c_str();
            options.websocket_port = (uint16_t) endpoint.metadata;
            options.http_port = (uint16_t) endpoint.audio;
            options.websocket_tls = options.http_tls = endpoint.tls;
            options.http_tls_allow_untrusted_certificate = endpoint.allowUntrusted;
            auto candidate = std::make_shared<api::RemoteSession>(options);
            candidate->Connect(
                *musikcore, [this, candidate, ticket, settings, endpoint](mc_result r, mc_remote_state, std::string_view detail) {
                    if (closing || ticket != connectionTicket) {
                        return;
                    }
                    if (r != MC_OK) {
                        ConnectionFailed(endpoint, r, detail);
                        return;
                    }
                    try {
                        SelectRemote(candidate, settings, endpoint);
                    }
                    catch (const api::Error& error) {
                        ConnectionFailed(endpoint, error.Result(), error.what());
                    }
                });
        }
        catch (const api::Error& error) {
            ConnectionFailed(endpoint, error.Result(), error.what());
        }
    }
    void SelectRemote(const std::shared_ptr<api::RemoteSession>& session, const Server& settings, const Server& endpoint) {
        auto selected = session->OpenLibrary();
        const auto destination = settings.controlPlaybackOnServer
            ? musikcore->ConfigurePlaybackDestination(selected)
            : musikcore->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
        if (destination != MC_OK) {
            throw api::Error(destination);
        }
        musikcore->SetLibrary(selected);
        remote = session;
        connectedEndpoint = endpoint;
        server = settings;
        connectionDraft.reset();
        LoadCollection();
        try {
            SaveServer(server);
            SaveLibrarySelection();
        }
        catch (const std::exception& error) {
            status.SetWindowText(Wide(error.what()).c_str());
        }
    }

    static constexpr auto RemoteLibrarySelected = "WtlRemoteLibrarySelected";

    void SaveLibrarySelection() {
        api::Settings settings(MC_SETTINGS_APPLICATION);
        settings.SetBool(RemoteLibrarySelected, this->browsingRemote);
        Report(settings.Save());
    }

    void RestoreLibrarySelection() {
        if (!musikcore || (!server.connectLocal && server.host.empty())) {
            return;
        }
        try {
            if (api::Settings(MC_SETTINGS_APPLICATION).GetBool(RemoteLibrarySelected)) {
                StartRemote(server);
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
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
        library = musikcore->GetLibrary();
        if (!library) {
            throw std::runtime_error("Library unavailable");
        }
        this->browsingRemote = library->GetStatus().kind == MC_LIBRARY_REMOTE;
        UpdateLibraryToggle();
        this->ResetTrackSearch();
        categories.constraints.clear();
        categories.ClearFilters();
        categorySelectionChanges = {};
        ++categories.categoryGeneration;
        auto desired = selectedSources[browsingRemote ? 1 : 0];
        if (desired) {
            library->SelectSources({ *desired });
        }
        else {
            library->ClearScope();
        }
        ResetSummary();
        ++trackList.generation;
        trackList.window.reset();
        visibleQueue.reset();
        trackResultReady = false;
        trackList.control.SetItemCountEx(0, 0);
        selectedPlaylist = 0;
        showQueue = false;
        sidebar.SetCurSel(1);
        search.EnableWindow(TRUE);
        sourceEntries.clear();
        playlists.clear();
        sourcePlaylistCache.clear();
        RebuildSidebar();
        const auto ticket = ++collectionTicket;
        library->ListSources(*musikcore, [this, ticket](mc_result result, std::vector<api::SourceEntry> entries, std::string_view) {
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
            sidebar.SetTopIndex(0);
            searchVisible = true;
            PositionSearch();
            search.SetFocus();
            sidebar.SetCurSel(-1);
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
    LRESULT OnPaneView(WORD, WORD id, HWND, BOOL&) {
        int pane = id - 2700;
        if (!frameLayout.flexible) {
            frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
            frameLayout.flexible = true;
        }
        if (pane == 0) {
            showGenres = true;
        }
        if (!frameLayout.tree.Contains(PaneItem(pane))) {
            frameLayout.tree.Move(PaneItem(pane), DockItem::Tracks, DockEdge::Top);
        }
        CommitDocking();
        return 0;
    }

    LRESULT OnResetLayout(WORD, WORD, HWND, BOOL&) {
        for (int i = 0; i < static_cast<int>(floating.size()); ++i) {
            UnhostPane(i);
        }
        if (equalizer) {
            ::DestroyWindow(equalizer);
            equalizer = nullptr;
        }
        equalizerHeading.ShowWindow(SW_HIDE);
        showGenres = true;
        hoverDockMenu = pressedDockMenu = -1;
        frameLayout.ResetDocking();
        CommitDocking();
        for (HWND heading :
            { categories.genreHeading.m_hWnd, categories.artistHeading.m_hWnd, categories.albumHeading.m_hWnd })
        {
            ::InvalidateRect(heading, nullptr, FALSE);
        }
        return 0;
    }

    void HidePane(int pane) {
        if (floating[pane]) {
            UnhostPane(pane);
        }
        if (!frameLayout.flexible) {
            frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
            frameLayout.flexible = true;
        }
        frameLayout.tree.Remove(PaneItem(pane));
        if (pane == 3 && equalizer) {
            ::DestroyWindow(equalizer);
            equalizer = nullptr;
        }
        CommitDocking();
    }
    LRESULT OnTools(WORD, WORD id, HWND, BOOL&) {
        if (id == 2621) {
            if (!frameLayout.flexible) {
                frameLayout.tree.Reset(frameLayout.sourcesRight, frameLayout.categoryOrder);
                frameLayout.flexible = true;
            }
            if (floating[3]) {
                DockFloating(3);
            }
            if (frameLayout.tree.Contains(DockItem::Equalizer)) {
                frameLayout.tree.Remove(DockItem::Equalizer);
                if (equalizer) {
                    ::DestroyWindow(equalizer);
                }
                equalizer = nullptr;
            }
            else {
                equalizer = CreateDockedEqualizer(*musikcore, m_hWnd);
                if (equalizer) {
                    frameLayout.tree.Move(DockItem::Equalizer, DockItem::Tracks, DockEdge::Bottom);
                }
            }
            CommitDocking();
            return 0;
        }
        HMENU menu = CreatePopupMenu();
        auto button = id == 2620 ? settingsButton.m_hWnd : visualsButton.m_hWnd;
        try {
            if (id == 2620) {
                AppendMenuW(menu, MF_STRING, IDM_AUDIO_SETTINGS, Localize(L"audio_settings_action").c_str());
                AppendMenuW(menu, MF_STRING, 2500, Localize(L"plugins_action").c_str());
                AppendMenuW(menu, MF_STRING, 2251, Localize(L"configure_remote_library_action").c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                UINT flags = MF_STRING | (browsingRemote ? MF_GRAYED : MF_ENABLED);
                AppendMenuW(menu, flags, Folders, Localize(L"music_folders_action").c_str());
                AppendMenuW(menu, flags, Scan, Localize(L"scan_library").c_str());
                AppendMenuW(menu, flags, CancelScan, Localize(L"stop_scan").c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                HMENU layout = CreatePopupMenu();
                AppendMenuW(layout, MF_STRING | (showGenres ? MF_CHECKED : 0), 2420, Localize(L"genre_pane").c_str());
                const wchar_t* paneNames[] { L"show_genres", L"show_artists", L"show_albums" };
                for (int i = 0; i < 3; ++i) {
                    if (frameLayout.flexible && !frameLayout.tree.Contains(PaneItem(i)) && !floating[i]) {
                        AppendMenuW(layout, MF_STRING, 2700 + i, Localize(paneNames[i]).c_str());
                    }
                }
                AppendMenuW(layout, MF_STRING | (frameLayout.sourcesRight ? MF_CHECKED : 0), IDM_DOCK_SOURCES,
                    Localize(L"dock_sources_on_right").c_str());
                AppendMenuW(layout, MF_STRING | (frameLayout.playbackTop ? MF_CHECKED : 0), IDM_DOCK_PLAYBACK,
                    Localize(L"dock_playback_at_top").c_str());
                AppendMenuW(layout, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(layout, MF_STRING, IDM_RESET_LAYOUT, Localize(L"reset_layout").c_str());
                AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(layout), Localize(L"layout").c_str());
                HMENU appearance = CreatePopupMenu();
                const auto mode = Theme::GetMode();
                AppendMenuW(appearance, MF_STRING | (mode == Theme::Mode::System ? MF_CHECKED : 0),
                    IDM_THEME_SYSTEM, Localize(L"use_windows_setting").c_str());
                AppendMenuW(appearance, MF_STRING | (mode == Theme::Mode::Light ? MF_CHECKED : 0),
                    IDM_THEME_LIGHT, Localize(L"light").c_str());
                AppendMenuW(appearance, MF_STRING | (mode == Theme::Mode::Dark ? MF_CHECKED : 0),
                    IDM_THEME_DARK, Localize(L"dark").c_str());
                AppendMenuW(appearance, MF_STRING | (mode == Theme::Mode::GruvboxDarkMedium ? MF_CHECKED : 0),
                    IDM_THEME_GRUVBOX, Localize(L"gruvbox_dark_medium").c_str());
                AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(appearance), Localize(L"appearance").c_str());
                HMENU languages = CreatePopupMenu();
                this->availableLocales = api::ReadLocales();
                std::sort(this->availableLocales.begin(), this->availableLocales.end());
                const auto selectedLocale = api::ReadSelectedLocale();
                for (size_t i = 0; i < this->availableLocales.size() && i < 30; ++i) {
                    auto localeName = Wide(this->availableLocales[i]);
                    std::replace(localeName.begin(), localeName.end(), L'_', L'-');
                    wchar_t nativeName[LOCALE_NAME_MAX_LENGTH * 4] {};
                    if (!GetLocaleInfoEx(localeName.c_str(), LOCALE_SNATIVEDISPLAYNAME, nativeName, std::size(nativeName))) {
                        wcsncpy_s(nativeName, localeName.c_str(), _TRUNCATE);
                    }
                    AppendMenuW(languages, MF_STRING | (this->availableLocales[i] == selectedLocale ? MF_CHECKED : 0),
                        2850 + i, nativeName);
                }
                AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(languages), Localize(L"language").c_str());
                AppendMenuW(menu, MF_STRING, 2422, Localize(L"activity_log").c_str());
            }
            else {
                const auto visualizers = api::ListVisualizers(*musikcore);
                if (visualizers.size() == 1) {
                    Report(api::ShowVisualizer(*musikcore, 0));
                    DestroyMenu(menu);
                    return 0;
                }
                int index = 0;
                for (const auto& name : visualizers) {
                    AppendMenuW(menu, MF_STRING, ++index, Wide(name).c_str());
                }
            }
            RECT rect {};
            ::GetWindowRect(button, &rect);
            const int command = id == 2620
                ? Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, rect.right, rect.bottom, m_hWnd)
                : Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN, rect.left, rect.top, m_hWnd);
            if (command && id == 2620) {
                PostMessage(WM_COMMAND, command);
            }
            else if (command) {
                Report(api::ShowVisualizer(*musikcore, command - 1));
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
        DestroyMenu(menu);
        return 0;
    }
    LRESULT OnLanguage(WORD, WORD id, HWND, BOOL&) {
        const size_t index = id - 2850;
        if (index >= this->availableLocales.size()) return 0;
        auto result = api::SelectLocale(this->availableLocales[index]);
        if (result != MC_OK) {
            this->Report(result);
            return 0;
        }
        ::MessageBoxW(this->m_hWnd, Localize(L"restart_to_apply_language").c_str(),
            L"musikcube", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    LRESULT OnSettings(WORD, WORD id, HWND, BOOL&) {
        if (id == 2500) {
            ConfigurePlugins(*musikcore, m_hWnd);
        }
        else {
            AudioSettings(*musikcore, m_hWnd);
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
        if (!library) {
            return 0;
        }
        try {
            auto complete = [this](mc_result r, int64_t, std::string_view) {
                PlaylistWritten(r);
            };
            if (command == IDM_CREATE_PLAYLIST) {
                BeginPlaylistEdit(-1, 0, selectedSources[browsingRemote ? 1 : 0]);
            }
            else if (target) {
                if (command == IDM_RENAME_PLAYLIST) {
                    auto entry = std::find_if(playlists.begin(), playlists.end(), [target](auto& p) {
                        return p.id == target;
                    });
                    if (entry == playlists.end()) {
                        return 0;
                    }
                    for (size_t i = 0; i < sidebarRows.size(); ++i) {
                        if (PlaylistIndex(static_cast<int>(i)) >= 0 &&
                            playlists[PlaylistIndex(static_cast<int>(i))].id == target)
                        {
                            BeginPlaylistEdit(static_cast<int>(i), target, {});
                            break;
                        }
                    }
                }
                else if (MessageBox(L"Delete this playlist?", L"musikcube", MB_YESNO | MB_DEFBUTTON2) == IDYES) {
                    library->DeletePlaylist(*musikcore, target, complete);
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
            if (frameLayout.flexible) {
                frameLayout.tree.Move(
                    DockItem::Sources, DockItem::Tracks, frameLayout.sourcesRight ? DockEdge::Right : DockEdge::Left);
            }
        }
        else {
            frameLayout.playbackTop = !frameLayout.playbackTop;
            if (frameLayout.flexible && frameLayout.tree.Contains(DockItem::Playback)) {
                frameLayout.tree.MoveToRoot(
                    DockItem::Playback, frameLayout.playbackTop ? DockEdge::Top : DockEdge::Bottom);
            }
        }
        CommitDocking();
        return 0;
    }

    void CommitDocking() {
        Relayout();
        if (std::any_of(floating.begin(), floating.end(),
                [](const auto& pane) {
                    return bool(pane);
                }))
        {
            return;
        }
        if (!frameLayout.SaveDocking()) {
            activityLog.Append(L"Could not save the docking layout.");
        }
    }

    static void ConfigureDockOverlay(CWindow overlay) {
        overlay.ModifyStyleEx(0, WS_EX_LAYERED);
        if (!SetLayeredWindowAttributes(overlay, 0, 255, LWA_ALPHA)) {
            overlay.ModifyStyleEx(WS_EX_LAYERED, 0);
        }
    }

    void PlaceDockOverlay(CWindow overlay, int x, int y, int width, int height) {
        if (overlay.IsWindowVisible()) {
            RECT bounds {};
            overlay.GetWindowRect(&bounds);
            ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);
            const RECT next { x, y, x + width, y + height };
            if (EqualRect(&bounds, &next)) {
                return;
            }
        }
        overlay.SetWindowPos(HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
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

    void UpdatePaneDrop(POINT point) {
        const auto dragged = PaneItem(this->categoryDrag);
        this->frameLayout.ArrangeDockTree(this->frameLayout.tree, m_hWnd, this->showGenres, this->BrowseVisible());
        std::optional<DockEdge> edge;
        bool root = false;
        for (int i = 7; i >= 0; --i) {
            if (!dockTargets[i].IsWindowVisible()) {
                continue;
            }
            RECT bounds {};
            dockTargets[i].GetWindowRect(&bounds);
            ::MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);
            if (PtInRect(&bounds, point)) {
                edge = static_cast<DockEdge>(i % 4);
                root = i >= 4;
                break;
            }
        }
        if (!edge) {
            POINT logical { frameLayout.Logical(m_hWnd, point.x), frameLayout.Logical(m_hWnd, point.y) };
            dockItemHover = frameLayout.tree.Hit(logical);
            if (dockItemHover == dragged) {
                dockItemHover.reset();
            }
            if (dockItemHover) {
                edge = DockTree::EdgeAt(this->frameLayout.tree.Bounds(*dockItemHover), logical);
            }
        }
        const bool highlightChanged = this->dockEdgeHover != edge || this->dockRootHover != root;
        dockEdgeHover = edge;
        dockRootHover = root;
        RECT client {};
        GetClientRect(&client);
        int size = Scale(27), gap = Scale(2), margin = Scale(8);
        const wchar_t* labels[] { L"\x25C0", L"\x25B6", L"\x25B2", L"\x25BC" };
        const POINT outer[] { { margin, (client.bottom - size) / 2 },
            { client.right - size - margin, (client.bottom - size) / 2 }, { (client.right - size) / 2, margin },
            { (client.right - size) / 2, client.bottom - size - margin } };
        for (int i = 0; i < 4; ++i) {
            auto& target = this->dockTargets[i + 4];
            if (!target.IsWindowVisible()) {
                target.SetWindowText(labels[i]);
                target.SetFont(boldFont);
            }
            this->PlaceDockOverlay(target, outer[i].x, outer[i].y, size, size);
            if (highlightChanged) {
                target.Invalidate(FALSE);
            }
        }
        if (!dockItemHover && !root) {
            for (int i = 0; i < 4; ++i) {
                dockTargets[i].ShowWindow(SW_HIDE);
            }
            dividerGuide.ShowWindow(SW_HIDE);
            return;
        }
        RECT target = root ? frameLayout.tree.RootBounds() : frameLayout.tree.Bounds(*dockItemHover);
        int centerX = Scale((target.left + target.right) / 2);
        int centerY = Scale((target.top + target.bottom) / 2);
        const int paneExtent = Scale(std::min(target.right - target.left, target.bottom - target.top));
        const int innerSize = std::min(size, std::max(0, (paneExtent - 2 * gap) / 3));
        const POINT positions[] { { centerX - 3 * innerSize / 2 - gap, centerY - innerSize / 2 },
            { centerX + innerSize / 2 + gap, centerY - innerSize / 2 },
            { centerX - innerSize / 2, centerY - 3 * innerSize / 2 - gap },
            { centerX - innerSize / 2, centerY + innerSize / 2 + gap } };
        for (int i = 0; i < 4 && !root; ++i) {
            auto& target = this->dockTargets[i];
            if (innerSize < Scale(16)) {
                target.ShowWindow(SW_HIDE);
                continue;
            }
            if (!target.IsWindowVisible()) {
                target.SetWindowText(labels[i]);
                target.SetFont(boldFont);
            }
            this->PlaceDockOverlay(target, positions[i].x, positions[i].y, innerSize, innerSize);
            if (highlightChanged) {
                target.Invalidate(FALSE);
            }
        }
        if (root) {
            for (int i = 0; i < 4; ++i) {
                dockTargets[i].ShowWindow(SW_HIDE);
            }
        }
        if (edge) {
            this->PreviewDockSplit(*edge, root);
        }
        else {
            dividerGuide.ShowWindow(SW_HIDE);
        }
    }

    void PreviewDockSplit(DockEdge edge, bool root) {
        DockTree preview;
        const auto item = PaneItem(this->categoryDrag);
        const auto size = this->DockPaneSize(this->categoryDrag);
        if (!preview.Deserialize(this->frameLayout.tree.Serialize())) {
            this->dividerGuide.ShowWindow(SW_HIDE);
            return;
        }
        this->frameLayout.ArrangeDockTree(preview, m_hWnd, this->showGenres, this->BrowseVisible());
        if (!(root ? preview.MoveToRoot(item, edge, size) : preview.Move(item, *this->dockItemHover, edge, size))) {
            this->dividerGuide.ShowWindow(SW_HIDE);
            return;
        }
        this->frameLayout.ArrangeDockTree(preview, m_hWnd, this->showGenres, this->BrowseVisible());
        const RECT bounds = preview.Bounds(item);
        const int thickness = this->Scale(DockTree::SplitterGap);
        const bool horizontal = edge == DockEdge::Left || edge == DockEdge::Right;
        const int x = this->Scale(edge == DockEdge::Left ? bounds.right : bounds.left) -
            (edge == DockEdge::Right ? thickness : 0);
        const int y = this->Scale(edge == DockEdge::Top ? bounds.bottom : bounds.top) -
            (edge == DockEdge::Bottom ? thickness : 0);
        const int width = horizontal ? thickness : this->Scale(bounds.right) - this->Scale(bounds.left);
        const int height = horizontal ? this->Scale(bounds.bottom) - this->Scale(bounds.top) : thickness;
        this->PlaceDockOverlay(this->dividerGuide, x, y, width, height);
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
        auto& self = *reinterpret_cast<MainWindow*>(data);
        int category = hwnd == self.categories.genreHeading ? 0
            : hwnd == self.categories.artistHeading         ? 1
            : hwnd == self.categories.albumHeading          ? 2
                                                            : 3;
        if (message == WM_SIZE || message == WM_WINDOWPOSCHANGED || message == WM_SETTEXT || message == WM_SETFONT ||
            message == WM_SHOWWINDOW)
        {
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return result;
        }
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        if (message == WM_PAINT) {
            PAINTSTRUCT paint {};
            HDC output = ::BeginPaint(hwnd, &paint);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                const auto& palette = Theme::Current();
                const bool categoryHeading = category < 3;
                SetDCBrushColor(dc, categoryHeading ? palette.categoryHeading : palette.heading);
                FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
                SetBkMode(dc, TRANSPARENT);
                const bool filtered = categoryHeading &&
                    self.categories.HasNameFilter(static_cast<CategoryField>(category));
                SetTextColor(dc, filtered ? palette.categoryFilterText : palette.headingText);
                SelectObject(dc, (HFONT)::SendMessageW(hwnd, WM_GETFONT, 0, 0));
                wchar_t title[80] {};
                ::GetWindowTextW(hwnd, title, 80);
                RECT text = bounds;
                text.left += self.Scale(6);
                text.right -= self.Scale(22);
                DrawTextW(dc, title, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                RECT button = bounds;
                button.left = std::max(button.left, button.right - self.Scale(19));
                if (self.hoverDockMenu == category) {
                    RECT highlight = button;
                    InflateRect(&highlight, -self.Scale(2), -self.Scale(2));
                    SetDCBrushColor(dc, self.pressedDockMenu == category ? Theme::Current().dockPressed : Theme::Current().dockHover);
                    FillRect(dc, &highlight, (HBRUSH) GetStockObject(DC_BRUSH));
                }
                int cx = (button.left + button.right) / 2;
                int cy = (button.top + button.bottom) / 2;
                const int size = self.Scale(12);
                DrawIconEx(dc, cx - size / 2, cy - size / 2, AppIcon(L"pan-down", size),
                    size, size, 0, nullptr, DI_NORMAL);
            });
            ::EndPaint(hwnd, &paint);
            return 0;
        }
        if (message == WM_MOUSEMOVE) {
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            bool over = PtInRect(&bounds, point) && point.x >= bounds.right - self.Scale(22);
            int next = over ? category : -1;
            if (self.hoverDockMenu != next) {
                self.hoverDockMenu = next;
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track { sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
        }
        if (message == WM_MOUSELEAVE && self.hoverDockMenu == category) {
            self.hoverDockMenu = -1;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (message == WM_CAPTURECHANGED && self.pressedDockMenu == category) {
            self.pressedDockMenu = -1;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (message == WM_LBUTTONUP && self.pressedDockMenu == category) {
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            bool activate = PtInRect(&bounds, pointer) && pointer.x >= bounds.right - self.Scale(22);
            self.pressedDockMenu = -1;
            ReleaseCapture();
            ::InvalidateRect(hwnd, nullptr, FALSE);
            if (activate) {
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, 1, Localize(L"hide").c_str());
                POINT point { bounds.right, bounds.bottom };
                ::ClientToScreen(hwnd, &point);
                int command = Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, point.x, point.y, self);
                DestroyMenu(menu);
                if (command == 1) {
                    self.HidePane(category);
                }
            }
            return 0;
        }
        if (message == WM_LBUTTONDOWN) {
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            if (GET_X_LPARAM(l) >= bounds.right - self.Scale(22)) {
                self.hoverDockMenu = self.pressedDockMenu = category;
                ::SetCapture(hwnd);
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (self.floating[category]) {
                ReleaseCapture();
                POINT screen {};
                GetCursorPos(&screen);
                ::SendMessageW(
                    self.floating[category]->window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(screen.x, screen.y));
                return 0;
            }
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
            self.BeginDockGesture(DockPane::None, category, pointer);
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK BufferedStaticInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
        if (message == WM_ERASEBKGND) {
            return 1;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK PlaybackDockInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        if (message == WM_LBUTTONDOWN) {
            auto& self = *reinterpret_cast<MainWindow*>(data);
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            ::MapWindowPoints(hwnd, self.m_hWnd, &point, 1);
            self.BeginDockGesture(DockPane::None, 5, point);
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    static LRESULT CALLBACK SidebarInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        if (message == WM_PAINT && !self.sidebarPrinting) {
            PAINTSTRUCT paint {};
            HDC output = ::BeginPaint(hwnd, &paint);
            RECT bounds {};
            ::GetClientRect(hwnd, &bounds);
            PaintBuffered(output, bounds, [&](HDC dc) {
                SetDCBrushColor(dc, Theme::Current().background);
                FillRect(dc, &bounds, (HBRUSH) GetStockObject(DC_BRUSH));
                self.sidebarPrinting = true;
                DefSubclassProc(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                self.sidebarPrinting = false;
            });
            ::EndPaint(hwnd, &paint);
            return 0;
        }
        if (message == WM_COMMAND && (HWND) l == self.search.m_hWnd) {
            return self.SendMessage(message, w, l);
        }
        if (message == WM_CTLCOLOREDIT && ((HWND) l == self.playlistEditor || (HWND) l == self.search.m_hWnd)) {
            auto dc = (HDC) w;
            bool selected = (HWND) l == self.playlistEditor && self.playlistEditRow == self.sidebar.GetCurSel();
            COLORREF background = selected ? Theme::Current().surface
                : (HWND) l == self.playlistEditor && self.playlistEditRow == self.hoverSidebarRow
                    ? Theme::Current().hover : Theme::Current().background;
            SetBkColor(dc, background);
            SetTextColor(dc, Theme::Current().foreground);
            SetDCBrushColor(dc, background);
            return (LRESULT) GetStockObject(DC_BRUSH);
        }
        if (message == WM_SIZE || message == WM_VSCROLL || message == WM_MOUSEWHEEL) {
            const bool wasSizing = self.sidebarSizing;
            self.sidebarSizing = wasSizing || message == WM_SIZE;
            LRESULT result = DefSubclassProc(hwnd, message, w, l);
            self.PositionSearch();
            self.PositionPlaylistEditor();
            self.sidebarSizing = wasSizing;
            if (message == WM_SIZE) {
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return result;
        }
        if (message == WM_ERASEBKGND) {
            if (self.sidebarSizing) {
                return 1;
            }
            RECT area {}, last {};
            ::GetClientRect(hwnd, &area);
            int count = self.sidebar.GetCount();
            if (count > 0 && self.sidebar.GetItemRect(count - 1, &last) != LB_ERR) {
                area.top = std::clamp<LONG>(last.bottom, 0, area.bottom);
            }
            SetDCBrushColor((HDC) w, Theme::Current().background);
            FillRect((HDC) w, &area, (HBRUSH) GetStockObject(DC_BRUSH));
            return 1;
        }
        auto heading = [&](int row) {
            return self.IsSidebarHeading(row);
        };
        if (message == WM_MOUSEMOVE) {
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            int row = self.SidebarRowAt(point);
            self.ChangeSidebarHighlight(self.hoverSidebarRow, heading(row) ? -1 : row);
            RECT bounds {};
            bool overAdd = self.CanAddPlaylist(row) && self.sidebar.GetItemRect(row, &bounds) != LB_ERR &&
                point.x >= bounds.right - self.Scale(32);
            self.ChangeSidebarHighlight(self.hoverAddRow, overAdd ? row : -1);
            TRACKMOUSEEVENT tracking { sizeof(tracking), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
        }
        else if (message == WM_MOUSELEAVE) {
            self.ChangeSidebarHighlight(self.hoverSidebarRow, -1);
            self.ChangeSidebarHighlight(self.hoverAddRow, -1);
        }
        else if (message == WM_CAPTURECHANGED && self.pressedAddRow >= 0) {
            self.ChangeSidebarHighlight(self.pressedAddRow, -1);
        }
        else if (message == WM_LBUTTONUP && self.pressedAddRow >= 0) {
            int pressed = self.pressedAddRow;
            POINT point { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            int row = self.SidebarRowAt(point);
            RECT bounds {};
            bool activate = row == pressed && self.CanAddPlaylist(row) &&
                self.sidebar.GetItemRect(row, &bounds) != LB_ERR && point.x >= bounds.right - self.Scale(32);
            self.ChangeSidebarHighlight(self.pressedAddRow, -1);
            ReleaseCapture();
            if (activate) {
                auto source = row == self.globalPlaylistRow ? std::optional<int32_t> {}
                                                            : self.selectedSources[self.browsingRemote ? 1 : 0];
                self.BeginPlaylistEdit(-1, 0, source);
            }
            return 0;
        }
        if (message == WM_CONTEXTMENU) {
            return self.SendMessage(WM_CONTEXTMENU, (WPARAM) hwnd, l);
        }
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
            RECT bounds {};
            POINT pointer { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            const int row = self.SidebarRowAt(pointer);
            if (row == 3) {
                self.searchVisible = true;
                self.PositionSearch();
                self.search.SetFocus();
                self.sidebar.SetCurSel(-1);
                return 0;
            }
            if (row >= 0 && self.CanAddPlaylist(row) && self.sidebar.GetItemRect(row, &bounds) != LB_ERR &&
                PtInRect(&bounds, pointer) && pointer.x >= bounds.right - self.Scale(32))
            {
                self.ChangeSidebarHighlight(self.hoverAddRow, row);
                self.ChangeSidebarHighlight(self.pressedAddRow, row);
                ::SetCapture(hwnd);
                return 0;
            }
            if (row == 1 && self.sidebar.GetCurSel() == row && self.search.GetWindowTextLength() > 0) {
                self.sidebar.SetFocus();
                self.SelectSidebar();
                return 0;
            }
            if (row < 0 || heading(row)) {
                ::MapWindowPoints(hwnd, self.m_hWnd, &pointer, 1);
                self.BeginDockGesture(DockPane::None, 4, pointer);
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
            while (next >= 0 && next < count && (heading(next) || next == 3)) {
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
        int64_t playlistId = 0;
    };
    bool IsSidebarHeading(int row) const {
        return row >= 0 && size_t(row) < sidebarRows.size() && sidebarRows[row].heading;
    }
    int PlaylistIndex(int row) const {
        if (row < 0 || size_t(row) >= sidebarRows.size() || !sidebarRows[row].playlistId) {
            return -1;
        }
        auto found = std::find_if(playlists.begin(), playlists.end(), [&](const auto& playlist) {
            return playlist.id == sidebarRows[row].playlistId;
        });
        return found == playlists.end() ? -1 : static_cast<int>(found - playlists.begin());
    }

    void PositionSearch() {
        if (!search.IsWindow() || !sidebar.IsWindow()) {
            return;
        }
        RECT row {}, client {};
        sidebar.GetClientRect(&client);
        bool visible =
            searchVisible && sidebar.GetItemRect(3, &row) != LB_ERR && row.top >= 0 && row.bottom <= client.bottom;
        if (visible) {
            RECT edit = InlineEditBounds(row);
            const int inset = std::max(1, Scale(1));
            edit.top += inset;
            edit.bottom = std::max(edit.top, edit.bottom - inset);
            RECT current {};
            search.GetWindowRect(&current);
            ::MapWindowPoints(nullptr, sidebar, reinterpret_cast<POINT*>(&current), 2);
            bool wasVisible = (search.GetStyle() & WS_VISIBLE) != 0;
            if (!EqualRect(&current, &edit) || !wasVisible) {
                search.SetWindowPos(nullptr, edit.left, edit.top, edit.right - edit.left, edit.bottom - edit.top,
                    SWP_NOZORDER | SWP_NOACTIVATE | (wasVisible ? 0 : SWP_SHOWWINDOW));
                AlignInlineEdit(search, edit);
            }
        }
        else if (search.GetStyle() & WS_VISIBLE) {
            search.ShowWindow(SW_HIDE);
        }
    }

    RECT InlineEditBounds(RECT row) const {
        const int iconSize = Scale(16);
        row.left += iconSize / 2 + iconSize + iconSize / 4;
        row.right = std::max(row.left, row.right - Scale(4));
        return row;
    }

    void AlignInlineEdit(HWND edit, RECT bounds) const {
        HDC dc = ::GetDC(edit);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(edit, WM_GETFONT, 0, 0));
        auto previous = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        TEXTMETRICW metrics {};
        GetTextMetricsW(dc, &metrics);
        SelectObject(dc, previous);
        ::ReleaseDC(edit, dc);
        int height = bounds.bottom - bounds.top;
        RECT format { 0, std::max(0, (height - int(metrics.tmHeight)) / 2), std::max(0L, bounds.right - bounds.left),
            height };
        ::SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        ::SendMessageW(edit, EM_SETRECTNP, 0, reinterpret_cast<LPARAM>(&format));
    }

    void PositionPlaylistEditor() {
        if (!playlistEditor || playlistEditRow < 0) {
            return;
        }
        RECT bounds {};
        if (sidebar.GetItemRect(playlistEditRow, &bounds) == LB_ERR) {
            return;
        }
        bounds = InlineEditBounds(bounds);
        InflateRect(&bounds, 0, -Scale(2));
        if (playlistEditRow < globalPlaylistRow) {
            HDC dc = ::GetDC(sidebar);
            auto previous = SelectObject(dc, playlistEditRow == sidebar.GetCurSel() ? boldFont : regularFont);
            SIZE indentation {};
            GetTextExtentPoint32W(dc, L"  ", 2, &indentation);
            SelectObject(dc, previous);
            ::ReleaseDC(sidebar, dc);
            bounds.left = std::min(bounds.right, bounds.left + indentation.cx);
        }
        RECT current {};
        ::GetWindowRect(playlistEditor, &current);
        ::MapWindowPoints(nullptr, sidebar, reinterpret_cast<POINT*>(&current), 2);
        POINT textPosition {};
        if (::SendMessageW(playlistEditor, EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&textPosition), 0) != -1) {
            bounds.left -= textPosition.x;
        }
        if (!EqualRect(&bounds, &current)) {
            ::SetWindowPos(playlistEditor, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
            AlignInlineEdit(playlistEditor, bounds);
        }
    }

    static bool HandleInlineWordDelete(HWND edit, UINT message, WPARAM key) {
        const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (message == WM_CHAR) {
            // TranslateMessage can queue DEL for Ctrl+Backspace even when keydown was handled.
            return key == 0x7f || (control && key == VK_BACK);
        }
        if (message != WM_KEYDOWN || !control || (GetKeyState(VK_MENU) & 0x8000) ||
            (key != VK_BACK && key != VK_DELETE))
        {
            return false;
        }
        DWORD start = 0, end = 0;
        ::SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
        if (start == end) {
            // Let Windows find the word boundary using the edit control's own navigation rules.
            DefSubclassProc(edit, WM_KEYDOWN, key == VK_BACK ? VK_LEFT : VK_RIGHT, 0);
            DWORD movedStart = 0, movedEnd = 0;
            ::SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&movedStart),
                reinterpret_cast<LPARAM>(&movedEnd));
            start = std::min(start, movedStart);
            end = std::max(end, movedEnd);
            ::SendMessageW(edit, EM_SETSEL, start, end);
        }
        if (start != end) {
            ::SendMessageW(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
        }
        return true;
    }

    static LRESULT CALLBACK SearchInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        if (HandleInlineWordDelete(hwnd, message, w)) {
            return 0;
        }
        // TranslateMessage queues this even when the keydown commits the search.
        if (message == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) {
            return 0;
        }
        if (message == WM_KEYDOWN && (w == VK_ESCAPE || w == VK_RETURN)) {
            if (w == VK_ESCAPE) {
                self.search.SetWindowText(L"");
            }
            self.sidebar.SetFocus();
            return 0;
        }
        if (message == WM_KILLFOCUS) {
            self.searchVisible = false;
            ::ShowWindow(hwnd, SW_HIDE);
            self.RebuildSidebar();
            self.sidebar.Invalidate(FALSE);
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    bool CanAddPlaylist(int row) const {
        if (row == globalPlaylistRow) {
            return true;
        }
        if (row < 0 || size_t(row) >= sidebarRows.size() || sidebarRows[row].source < 0) {
            return false;
        }
        auto selected = selectedSources[browsingRemote ? 1 : 0];
        return selected && sourceEntries[sidebarRows[row].source].first == *selected;
    }

    static LRESULT CALLBACK PlaylistEditInput(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        if (HandleInlineWordDelete(hwnd, message, w)) {
            return 0;
        }
        if (message == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
            self.FinishPlaylistEdit(w == VK_RETURN);
            return 0;
        }
        if (message == WM_KILLFOCUS) {
            self.FinishPlaylistEdit(false);
            return 0;
        }
        return DefSubclassProc(hwnd, message, w, l);
    }

    void BeginPlaylistEdit(int row, int64_t target, std::optional<int32_t> source) {
        if (!library) {
            return;
        }
        if (playlistEditor) {
            FinishPlaylistEdit(false);
        }
        if (!target) {
            row = globalPlaylistRow;
            if (source) {
                for (size_t i = 0; i < sidebarRows.size(); ++i) {
                    int index = sidebarRows[i].source;
                    if (index >= 0 && sourceEntries[index].first == *source) {
                        row = static_cast<int>(i);
                        break;
                    }
                }
            }
            if (row < 0) {
                return;
            }
            ++row;
            sidebar.InsertString(row, L"");
            sidebarRows.insert(sidebarRows.begin() + row, SidebarRow {});
            if (row <= globalPlaylistRow) {
                ++globalPlaylistRow;
            }
        }
        RECT bounds {};
        if (sidebar.GetItemRect(row, &bounds) == LB_ERR) {
            return;
        }
        RECT client {};
        sidebar.GetClientRect(&client);
        if (bounds.top < 0 || bounds.bottom > client.bottom) {
            sidebar.SetTopIndex(row);
        }
        PositionSearch();
        sidebar.GetItemRect(row, &bounds);
        bounds = InlineEditBounds(bounds);
        InflateRect(&bounds, 0, -Scale(2));
        if (row < globalPlaylistRow) {
            HDC dc = ::GetDC(sidebar);
            auto previous = SelectObject(dc, row == sidebar.GetCurSel() ? boldFont : regularFont);
            SIZE indentation {};
            GetTextExtentPoint32W(dc, L"  ", 2, &indentation);
            SelectObject(dc, previous);
            ::ReleaseDC(sidebar, dc);
            bounds.left = std::min(bounds.right, bounds.left + indentation.cx);
        }
        std::wstring text = target ? L"" : L"New Playlist";
        if (target) {
            auto entry = std::find_if(playlists.begin(), playlists.end(), [target](const auto& item) {
                return item.id == target;
            });
            if (entry == playlists.end()) {
                return;
            }
            text = Wide(entry->name);
        }
        playlistEditRow = row;
        playlistEditTarget = target;
        playlistEditSource = source;
        playlistEditor =
            CreateWindowExW(0, L"EDIT", text.c_str(), WS_CHILD | ES_MULTILINE | ES_AUTOHSCROLL,
                bounds.left, bounds.top, std::max(0L, bounds.right - bounds.left),
                std::max(0L, bounds.bottom - bounds.top), sidebar, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!playlistEditor) {
            FinishPlaylistEdit(false);
            return;
        }
        RECT rowBounds {};
        if (sidebar.GetItemRect(row, &rowBounds) != LB_ERR) {
            ::InvalidateRect(sidebar, &rowBounds, FALSE);
        }
        Theme::ApplyNativeControl(this->playlistEditor);
        HFONT editFont = row == sidebar.GetCurSel() ? boldFont : regularFont;
        ::SendMessageW(playlistEditor, WM_SETFONT, (WPARAM) editFont, TRUE);
        AlignInlineEdit(playlistEditor, bounds);
        PositionPlaylistEditor();
        SetWindowSubclass(playlistEditor, PlaylistEditInput, 1, reinterpret_cast<DWORD_PTR>(this));
        ::ShowWindow(playlistEditor, SW_SHOWNA);
        ::SetFocus(playlistEditor);
        ::SendMessageW(playlistEditor, EM_SETSEL, 0, -1);
    }

    void FinishPlaylistEdit(bool accept) {
        HWND editor = playlistEditor;
        playlistEditor = nullptr;
        int row = playlistEditRow;
        auto target = playlistEditTarget;
        auto source = playlistEditSource;
        playlistEditRow = -1;
        std::wstring name;
        if (editor) {
            int length = ::GetWindowTextLengthW(editor);
            name.resize(length + 1);
            ::GetWindowTextW(editor, name.data(), length + 1);
            name.resize(length);
            ::DestroyWindow(editor);
        }
        if (!target && row >= 0 && row < sidebar.GetCount()) {
            sidebar.DeleteString(row);
            sidebarRows.erase(sidebarRows.begin() + row);
        }
        RebuildSidebar();
        if (!closing) {
            RefreshPlaylists();
        }
        if (!accept || name.empty() || !library || !musikcore) {
            return;
        }
        try {
            auto utf8 = Utf8(name);
            if (target) {
                library->RenamePlaylist(*musikcore, target, utf8, [this](mc_result result, int64_t, std::string_view) {
                        PlaylistWritten(result);
                    });
            }
            else {
                mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
                options.name = utf8.c_str();
                if (source) {
                    options.ownership = MC_PLAYLIST_SOURCE;
                    options.source_id = *source;
                }
                library->CreatePlaylist(
                    *musikcore, options, {},
                    [](mc_result result, int64_t, const mc_error*, void* user) {
                        static_cast<MainWindow*>(user)->PlaylistWritten(result);
                    },
                    this);
            }
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }


    int ActiveRow() const {
        if (showQueue) {
            return 2;
        }
        for (size_t i = 0; i < sidebarRows.size(); ++i) {
            int playlist = PlaylistIndex(static_cast<int>(i));
            if (playlist >= 0 && selectedPlaylist == playlists[playlist].id) {
                return (int) i;
            }
        }
        auto source = selectedSources[browsingRemote ? 1 : 0];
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
        auto selected = selectedSources[browsingRemote ? 1 : 0];
        for (auto& entry : sourceEntries) {
            if (selected == entry.first && (entry.second == L"Audio CDs" || entry.second == L"Audio CD")) {
                return false;
            }
        }
        return true;
    }

    void LayoutBrowse() { Relayout(); }

    void RebuildSidebar() {
        if (playlistEditor) {
            return;
        }
        int top = sidebar.GetTopIndex();
        std::vector<SidebarRow> nextRows;
        std::vector<std::wstring> labels;
        auto add = [&](const std::wstring& label, SidebarRow row) {
            if (row.playlist >= 0 && size_t(row.playlist) < playlists.size()) {
                row.playlistId = playlists[row.playlist].id;
            }
            nextRows.push_back(row);
            labels.push_back(label);
        };
        add(Localize(L"library"), { -1, -1, true });
        add(Localize(L"all_tracks"), {});
        add(Localize(L"now_playing"), {});
        int searchLength = search.GetWindowTextLength();
        std::wstring searchText(searchLength + 1, L'\0');
        search.GetWindowText(searchText.data(), searchLength + 1);
        searchText.resize(searchLength);
        add(searchText.empty() ? Localize(L"search_prompt") : Localize(L"active_search_prefix") + searchText, {});
        add(Localize(L"browse_by_source"), { -1, -1, true });
        auto selectedSource = selectedSources[browsingRemote ? 1 : 0];
        for (size_t i = 0; i < sourceEntries.size(); ++i) {
            const auto& sourceLabel = sourceEntries[i].second;
            const wchar_t* sourceKey = sourceLabel == L"Music files" ? L"music_files"
                : sourceLabel == L"Audio CDs" ? L"audio_cds"
                : sourceLabel == L"Audio CD" ? L"audio_cd"
                : sourceLabel == L"Tracker modules" ? L"tracker_modules"
                : sourceLabel == L"Game music" ? L"game_music" : nullptr;
            add(sourceKey ? Localize(sourceKey) : sourceLabel, { (int) i, -1, false });
            if (selectedSource && *selectedSource == sourceEntries[i].first) {
                for (size_t j = 0; j < playlists.size(); ++j) {
                    if (playlists[j].sourceId == selectedSource) {
                        add(L"  " + Wide(playlists[j].name), { -1, (int) j, false });
                    }
                }
            }
        }
        globalPlaylistRow = static_cast<int>(nextRows.size());
        add(Localize(L"playlists"), { -1, -1, true });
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
            return before.source == after.source && before.playlistId == after.playlistId &&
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
        hoverSidebarRow = hoverAddRow = pressedAddRow = dropPlaylistRow = -1;
        while (sidebar.GetCount() > static_cast<int>(prefix + suffix)) {
            sidebar.DeleteString(static_cast<int>(prefix));
        }
        sidebarRows = std::move(nextRows);
        for (size_t i = prefix; i < labels.size() - suffix; ++i) {
            sidebar.InsertString(static_cast<int>(i), labels[i].c_str());
        }
        sidebar.SetCurSel(searchVisible && ::GetFocus() == search ? -1 : ActiveRow());
        if (top >= 0 && top < sidebar.GetCount()) {
            sidebar.SetTopIndex(top);
        }
        PositionSearch();
        RECT changed {};
        sidebar.GetClientRect(&changed);
        RECT first {};
        if (sidebar.GetItemRect(static_cast<int>(prefix), &first) != LB_ERR) {
            changed.top = std::max(changed.top, first.top);
        }
        sidebar.InvalidateRect(&changed, FALSE);
    }

    LRESULT OnSidebar(WORD, WORD, HWND, BOOL&) { return this->SelectSidebar(); }

    void RevealPlayingTrack() {
        CancelStartupReveal();
        const auto id = transport.hasActiveTrack ? transport.playingId : 0;
        if (!showQueue && !selectedPlaylist && !selectedSources[browsingRemote ? 1 : 0] &&
            !searchRefreshPending && !search.GetWindowTextLength() && categories.constraints.empty() &&
            !categories.HasNameFilter(CategoryField::Genre) && !categories.HasNameFilter(CategoryField::Artist) &&
            !categories.HasNameFilter(CategoryField::Album) && trackResultReady && trackList.window &&
            (!id || RevealTrackRow(id))) {
            KillTimer(1);
            if (id) {
                categories.RevealCategories({ transport.playingGenre, transport.playingArtist, transport.playingAlbum });
            }
            return;
        }
        sidebar.SetCurSel(1);
        SelectSidebar(true, id);
    }

    void CancelStartupReveal() { revealStartupTrack = false; }

    LRESULT SelectSidebar(bool resetSearch = true, int64_t revealTrack = 0) {
        int row = sidebar.GetCurSel();
        if (row == 3) {
            searchVisible = true;
            PositionSearch();
            search.SetFocus();
            sidebar.SetCurSel(-1);
            return 0;
        }
        if (!library || row < 0 || size_t(row) >= sidebarRows.size() || IsSidebarHeading(row)) {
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
                selectCurrentQueueRow = true;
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
                    library->SelectSources({ *source });
                }
                else {
                    library->ClearScope();
                }
                const bool sourceChanged = selectedSources[browsingRemote ? 1 : 0] != source;
                selectedSources[browsingRemote ? 1 : 0] = source;
                selectedPlaylist = 0;
                showQueue = false;
                categories.constraints.clear();
                categories.ClearFilters();
                categorySelectionChanges = {};
                const bool searchCleared = row == 1 && resetSearch && this->ResetTrackSearch();
                KillTimer(1);
                ++categories.categoryGeneration;
                ++playlistTicket;
                if (sourceChanged) {
                    // Reuse the last list for this source while its refreshed list is loading.
                    playlists.erase(std::remove_if(playlists.begin(), playlists.end(),
                                        [](const auto& playlist) {
                                            return playlist.sourceId.has_value();
                                        }),
                        playlists.end());
                    if (source) {
                        auto cached = sourcePlaylistCache.find(*source);
                        if (cached != sourcePlaylistCache.end()) {
                            playlists.insert(playlists.end(), cached->second.begin(), cached->second.end());
                        }
                    }
                }
                if (sourceChanged || searchCleared) {
                    RebuildSidebar();
                }
                pendingSourceRefresh = true;
                Refresh(revealTrack);
                if (revealTrack) {
                    FinishSourceRefresh(revealTrack);
                }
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
        const auto result = playback->Control(MC_PLAYBACK_STOP);
        if (result == MC_OK) {
            this->cover.Dismiss(this->coverView);
        }
        Report(result);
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
            auto playbackState = playback->State();
            if (playbackState && playbackState->duration > 0) {
                double target = playbackState->duration * transport.position.GetPos() / 1000.0;
                if (LOWORD(event) == TB_THUMBTRACK) {
                    transport.elapsed.SetWindowText(PlaybackPanel::Time(target).c_str());
                }
                else {
                    Report(playback->Seek(target));
                }
            }
        }
        else if ((HWND) control == transport.volume.m_hWnd) {
            const int percent = this->transport.volume.GetPos();
            this->transport.DisplayVolume(percent);
            this->Report(this->playback->SetVolume(percent / 100.0));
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
            AppendMenuW(popup, MF_STRING, IDM_CREATE_PLAYLIST, Localize(L"new_playlist_action").c_str());
            if (target) {
                AppendMenuW(popup, MF_STRING, IDM_RENAME_PLAYLIST, Localize(L"rename_playlist_action").c_str());
                AppendMenuW(popup, MF_STRING, IDM_DELETE_PLAYLIST, Localize(L"delete_playlist_action").c_str());
            }
            auto ticket = collectionTicket;
            int command = Theme::TrackMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hWnd);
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
        AppendMenuW(menu, MF_STRING, 1, Localize(L"play").c_str());
        {
            AppendMenuW(menu, MF_STRING, 2, Localize(L"play_next").c_str());
            AppendMenuW(menu, MF_STRING, 3, Localize(L"add_to_queue").c_str());
        }
        if (showQueue || selectedPlaylist) {
            AppendMenuW(menu, MF_STRING, 4, showQueue ? L"Remove from queue" : L"Remove from playlist");
            if (row > 0) {
                AppendMenuW(menu, MF_STRING, 5, Localize(L"move_up").c_str());
            }
            if ((size_t) (row + 1) < trackList.window->Result().Size()) {
                AppendMenuW(menu, MF_STRING, 6, Localize(L"move_down").c_str());
            }
        }
        auto targets = playlists;
        PlaylistSelection selection;
        if (!showQueue && !targets.empty()) {
            selection = CollectSelection(row);
            auto submenu = CreatePopupMenu();
            for (size_t i = 0; i < targets.size(); ++i) {
                AppendMenuW(submenu, MF_STRING | (selection.Accepts(targets[i]) ? MF_ENABLED : MF_GRAYED), 1000 + i,
                    Wide(targets[i].name).c_str());
            }
            AppendMenuW(menu, MF_POPUP, (UINT_PTR) submenu, Localize(L"add_to_playlist").c_str());
        }
        auto action = Theme::TrackMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hWnd);
        DestroyMenu(menu);
        if (revision != trackList.generation || !trackList.window) {
            return 0;
        }
        try {
            if (action >= 1000 && (size_t) (action - 1000) < targets.size()) {
                AppendSelection(selection, targets[action - 1000]);
            }
            if (action == 1) {
                if (showQueue && visibleQueue) {
                    Report(playback->PlayQueueEntry(*visibleQueue, trackList.SourceRow(row)));
                }
                else {
                    PlayLibraryTracks(trackList.window->Result(), trackList.SourceRow(row));
                }
            }
            if (action == 2 || action == 3) {
                auto track = trackList.window->Result().Ref(trackList.SourceRow(row));
                Report(playback->UseTrack(track, action == 2 ? MC_PLAYBACK_TRACK_PLAY_NEXT : MC_PLAYBACK_TRACK_APPEND));
            }
            if (action == 4) {
                if (showQueue) {
                    if (visibleQueue && !writePending) {
                        Report(playback->Remove(*visibleQueue, trackList.SourceRow(row)));
                    }
                }
                else {
                    RemovePlaylistRows(row);
                }
            }
            if (action == 5) {
                MoveRow(row, row - 1);
            }
            if (action == 6) {
                MoveRow(row, row + 1);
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
    bool IsActiveTrack(int row) const {
        if (!transport.hasActiveTrack || !trackList.window || row < 0 ||
            size_t(row) >= trackList.window->Result().Size()) {
            return false;
        }
        if (showQueue && visibleQueue) {
            return trackList.SourceRow(row) == visibleQueue->CurrentIndex();
        }
        return transport.playingId && trackList.window->Result().Id(trackList.SourceRow(row)) == transport.playingId;
    }

    LRESULT OnStripe(int, LPNMHDR hdr, BOOL&) {
        auto* draw = reinterpret_cast<NMLVCUSTOMDRAW*>(hdr);
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
            return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
        }
        if (draw->nmcd.dwDrawStage == CDDS_POSTPAINT) {
            if (hdr->idFrom == Tracks) {
                this->trackList.PaintGutter(draw->nmcd.hdc, this->dropTrackRow, this->dropAfter, this->Scale(2),
                    [this](int row) { return this->IsActiveTrack(row); });
            }
            else {
                PaintEmptyListArea(hdr->hwndFrom, draw->nmcd.hdc);
            }
            return CDRF_DODEFAULT;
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
                playing = IsActiveTrack(row);
            }
            else if (row > 0) {
                auto& name = hdr->idFrom == Artists ? transport.playingArtist
                    : hdr->idFrom == Albums         ? transport.playingAlbum
                                                    : transport.playingGenre;
                auto field = hdr->idFrom == Artists ? CategoryField::Artist
                    : hdr->idFrom == Albums         ? CategoryField::Album
                                                    : CategoryField::Genre;
                const auto* value = categories.Entry(field, row);
                playing = transport.hasActiveTrack && value && !name.empty() && value->value == name;
            }
            HDC dc = draw->nmcd.hdc;
            const auto& palette = Theme::Current();
            COLORREF highlight = Theme::IsDark() ? palette.selection : GetSysColor(COLOR_HIGHLIGHT);
            COLORREF playingColor = Theme::IsDark() ? palette.playing : RGB(std::min(255, GetRValue(highlight) + 40),
                std::min(255, GetGValue(highlight) + 40), std::min(255, GetBValue(highlight) + 40));
            auto bg = playing ? playingColor : selected ? highlight :
                hdr->idFrom == Tracks && row % 2 ? palette.surfaceAlt : palette.surface;
            SetDCBrushColor(dc, bg);
            FillRect(dc, &line, (HBRUSH) GetStockObject(DC_BRUSH));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, playing ? palette.playingText : selected ? palette.selectionText : palette.foreground);
            auto savedFont = SelectObject(dc, (playing || (hdr->idFrom != Tracks && row == 0)) ? boldFont : regularFont);
            auto header = list.GetHeader();
            for (int column = 0; column < header.GetItemCount(); ++column) {
                RECT cell {};
                header.GetItemRect(column, &cell);
                ::MapWindowPoints(header, list, (POINT*) &cell, 2);
                cell.top = line.top;
                cell.bottom = line.bottom;
                cell.left += 4;
                cell.right -= 3;
                if (hdr->idFrom == Tracks && column == RatingColumn && this->trackList.window) {
                    if (auto track = this->trackList.DisplayRow(row)) {
                        const auto rating = track->Rating().value_or(0);
                        const int width = this->RatingSlotPixels(cell.right - cell.left);
                        for (int star = 0; star < 5 && width > 0; ++star) {
                            RECT slot { cell.left, cell.top, cell.left + width, cell.bottom };
                            DrawTextW(dc, star < rating ? L"\u2605" : L"\u00b7", 1, &slot,
                                DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                            cell.left += width;
                        }
                        continue;
                    }
                }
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
                SetDCBrushColor(dc, Theme::Current().dropBorder);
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
            label = Localize(header->idFrom == Genres ? L"all_genres"
                : header->idFrom == Artists ? L"all_artists" : L"all_albums");
        }
        else if (const auto* entry = categories.Entry(field, info->item.iItem)) {
            label = Wide(entry->value);
            if (label.find_first_not_of(L" \t\n\r\f\v") == std::wstring::npos) {
                label = Localize(L"unknown");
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

    static constexpr int RatingColumn = 6;
    static constexpr int RatingSlotWidth = 14;

    int RatingSlotPixels(int available) const {
        return std::clamp(available / 5, 0, this->Scale(RatingSlotWidth));
    }

    LRESULT OnTrackClick(int, LPNMHDR header, BOOL&) {
        const auto& click = *reinterpret_cast<NMITEMACTIVATE*>(header);
        if (click.iItem < 0 || click.iSubItem != RatingColumn || !this->trackList.window) {
            return 0;
        }
        const auto row = this->trackList.DisplayRow(click.iItem);
        if (!row) {
            return 0;
        }
        auto columnHeader = this->trackList.control.GetHeader();
        RECT cell {};
        if (!columnHeader.GetItemRect(RatingColumn, &cell)) {
            return 0;
        }
        ::MapWindowPoints(columnHeader, this->trackList.control, reinterpret_cast<POINT*>(&cell), 2);
        const int width = this->RatingSlotPixels(cell.right - cell.left - 7);
        const int offset = click.ptAction.x - cell.left - 4;
        if (offset < 0 || offset >= width * 5) {
            return 0;
        }
        const uint32_t slot = offset / width + 1;
        const uint32_t rating = row->Rating().value_or(0) == slot ? 0 : slot;
        try {
            auto track = this->trackList.window->Result().Ref(this->trackList.SourceRow(click.iItem));
            track.SetRating(*this->musikcore, rating, [this](mc_result result, std::string_view) {
                if (this->closing) {
                    return;
                }
                if (result != MC_OK) {
                    this->Report(result);
                }
                else if (this->showQueue) {
                    this->RefreshQueue(true);
                }
                else if (this->selectedPlaylist) {
                    this->OpenSelectedPlaylist();
                }
                else {
                    this->Refresh();
                }
            });
        }
        catch (const api::Error& error) {
            this->Report(error.Result());
        }
        return 0;
    }

    LRESULT OnActivate(int, LPNMHDR header, BOOL&) {
        if (reinterpret_cast<NMITEMACTIVATE*>(header)->iSubItem == RatingColumn) {
            return 0;
        }
        PlaySelection();
        return 0;
    }
    LRESULT OnKeyDown(int, LPNMHDR header, BOOL&) {
        const auto key = reinterpret_cast<NMLVKEYDOWN*>(header)->wVKey;
        if (header->idFrom == Tracks && key == VK_DELETE && selectedPlaylist) {
            try {
                RemovePlaylistRows(trackList.control.GetNextItem(-1, LVNI_SELECTED));
            }
            catch (const api::Error& error) {
                Report(error.Result());
            }
        }
        if (header->idFrom == Tracks && key == VK_RETURN) {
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

    static CategoryField CategoryFor(UINT_PTR controlId) {
        return controlId == Genres ? CategoryField::Genre :
            controlId == Artists ? CategoryField::Artist : CategoryField::Album;
    }

    bool SelectAll(HWND target) {
        if (target == trackList.control) {
            trackList.control.SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
            return true;
        }
        if (target != categories.artists && target != categories.genres && target != categories.albums) {
            return false;
        }
        categories.updatingCategories = true;
        CListViewCtrl(target).SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
        categories.updatingCategories = false;
        QueueCategorySelection(CategoryFor(::GetDlgCtrlID(target)), -1);
        return true;
    }

    void QueueCategorySelection(CategoryField field, int row) {
        auto& pending = categorySelectionChanges[static_cast<size_t>(field)];
        if (!pending) {
            pending = row;
            PostMessage(ApplyCategorySelection, static_cast<WPARAM>(field));
        }
        else if (row >= 0) {
            pending = row;
        }
    }

    static LRESULT CALLBACK CategoryTyping(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<MainWindow*>(data);
        if (message == WM_CHAR && !(GetKeyState(VK_CONTROL) & 0x8000) &&
            self.categories.TypeFilter(CategoryFor(::GetDlgCtrlID(window)), static_cast<wchar_t>(w))) {
            self.trackList.ResetLibrarySort();
            auto field = CategoryFor(::GetDlgCtrlID(window));
            self.categories.ResolveFilter(field, [&self] {
                self.RefreshCategories();
                self.Refresh();
            });
            return 0;
        }
        return DefSubclassProc(window, message, w, l);
    }

    LRESULT OnCategoryClick(int, LPNMHDR header, BOOL&) {
        auto* click = reinterpret_cast<NMITEMACTIVATE*>(header);
        if (click->iItem == 0 && !showQueue && !selectedPlaylist) {
            QueueCategorySelection(CategoryFor(header->idFrom), 0);
        }
        return 0;
    }

    LRESULT OnCategoryChanged(int, LPNMHDR header, BOOL&) {
        if (categories.updatingCategories || showQueue || selectedPlaylist) {
            return 0;
        }
        int row = -1;
        if (header->code == LVN_ODSTATECHANGED) {
            auto* change = reinterpret_cast<NMLVODSTATECHANGE*>(header);
            if (!((change->uOldState ^ change->uNewState) & LVIS_SELECTED)) {
                return 0;
            }
        }
        else {
            auto* change = reinterpret_cast<NMLISTVIEW*>(header);
            if (!(change->uChanged & LVIF_STATE) || !((change->uOldState ^ change->uNewState) & LVIS_SELECTED)) {
                return 0;
            }
            if (change->uNewState & LVIS_SELECTED) {
                row = change->iItem;
            }
        }
        QueueCategorySelection(CategoryFor(header->idFrom), row);
        return 0;
    }

    LRESULT OnApplyCategorySelection(UINT, WPARAM value, LPARAM, BOOL&) {
        auto field = static_cast<CategoryField>(value);
        auto row = std::exchange(categorySelectionChanges[static_cast<size_t>(field)], std::nullopt);
        if (!row || closing || showQueue || selectedPlaylist) {
            return 0;
        }
        if (*row == 0) {
            categorySelectionChanges = {};
            categories.constraints.clear();
            categories.ClearFilters();
            categories.updatingCategories = true;
            for (HWND window : { categories.genres.m_hWnd, categories.artists.m_hWnd, categories.albums.m_hWnd }) {
                CListViewCtrl list(window);
                list.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
                list.SetItemState(0, LVIS_SELECTED, LVIS_SELECTED);
            }
            categories.updatingCategories = false;
            if (this->ResetTrackSearch()) {
                RebuildSidebar();
            }
            trackList.ResetLibrarySort();
            RefreshCategories();
            Refresh();
        }
        else if (categories.Select(field, *row)) {
            trackList.ResetLibrarySort();
            RefreshCategories(true);
            Refresh();
        }
        return 0;
    }

private:
    void RefreshCategories(bool selectionUpdate = false, int64_t revealTrack = 0) {
        if (!musikcore || !library) {
            return;
        }
        int length = search.GetWindowTextLength();
        std::wstring input(length + 1, L'\0');
        search.GetWindowText(input.data(), length + 1);
        input.resize(length);
        categories.Refresh(
            *musikcore, *library, Utf8(input),
            [this](mc_result error) {
                Report(error);
            },
            [this] {
                SetTimer(CategoryRetryTimer, 250);
            },
            [this](CategoryField field) { QueueCategorySelection(field, -1); }, selectionUpdate, false,
            revealTrack && revealTrack == transport.playingId
                ? std::array { transport.playingGenre, transport.playingArtist, transport.playingAlbum }
                : std::array<std::string, 3> {});
    }

    void Relayout() {
        RECT rect {};
        GetClientRect(&rect);
        SendMessage(WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
        if (this->floating[5]) {
            const auto host = this->floating[5]->window;
            ::GetClientRect(host, &rect);
            ::SendMessageW(host, WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
        }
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
    void UpdateArtworkAnimation() {
        this->cover.Tick(this->coverView);
        if (this->cover.Reveal() != this->artworkReveal) {
            this->artworkReveal = this->cover.Reveal();
            this->Relayout();
        }
        if (!this->cover.Animating()) {
            this->KillTimer(ArtworkTimer);
        }
    }

    LRESULT OnCoverReady(UINT, WPARAM, LPARAM, BOOL&) {
        this->cover.Complete(this->coverView);
        this->UpdateArtworkAnimation();
        if (this->cover.Animating()) {
            this->SetTimer(ArtworkTimer, 16);
        }
        return 0;
    }

    void ReadCover() {
        try {
            this->cover.Read(*this->musikcore, *this->playback, this->coverView);
        }
        catch (const api::Error& error) {
            this->Report(error.Result());
        }
    }

    void UpdatePlayback() {
        if (!playback) {
            return;
        }
        try {
            auto previousId = transport.playingId;
            auto hadActiveTrack = transport.hasActiveTrack;
            const bool hadTrackLine = previousId || transport.loadingTrack;
            transport.Update(*musikcore, *playback, m_hWnd, status);
            if ((transport.playingId || transport.loadingTrack) != hadTrackLine) {
                Relayout();
            }
            if (transport.playingId != previousId || transport.hasActiveTrack != hadActiveTrack) {
                for (auto* list : { &trackList.control, &categories.artists, &categories.albums, &categories.genres }) {
                    list->Invalidate(FALSE);
                }
            }
            RevealStartupTrack();
        }
        catch (const api::Error& error) {
            Report(error.Result());
        }
    }

    void PlayLibraryTracks(const api::TrackList& tracks, size_t row) {
        if (!this->browsingRemote && this->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE) {
            const auto result = this->musikcore->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
            if (result != MC_OK) {
                this->Report(result);
                return;
            }
        }
        this->Report(this->playback->Play(tracks, row));
    }

    void PlaySelection() {
        int row = trackList.control.GetNextItem(-1, LVNI_SELECTED);
        if (row < 0 || !trackList.window) {
            return;
        }
        if (showQueue) {
            if (visibleQueue) {
                Report(playback->PlayQueueEntry(*visibleQueue, trackList.SourceRow(row)));
            }
        }
        else {
            PlayLibraryTracks(trackList.window->Result(), trackList.SourceRow(row));
        }
    }

    void Refresh(int64_t revealTrack = 0) {
        if (!musikcore || showQueue || selectedPlaylist) {
            return;
        }
        trackResultReady = false;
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
            query.filter.selections = categories.EffectiveSelections(categories.constraints);

            library->OpenTrackSearch(*musikcore, query,
                [this, version, revealTrack](mc_result result, api::TrackList found, std::string_view) {
                    if (version != trackList.generation) {
                        return;
                    }
                    if (result != MC_OK) {
                        Report(result);
                        FinishSourceRefresh(revealTrack);
                        return;
                    }
                    const bool reverseSearch = trackList.reverseOrder && trackList.sortColumn != 0;
                    if (!reverseSearch) {
                        SetResult(std::move(found), revealTrack);
                        FinishSourceRefresh(revealTrack);
                        return;
                    }
                    std::vector<int64_t> ids;
                    ids.reserve(found.Size());
                    for (size_t i = 0; i < found.Size(); ++i) {
                        ids.push_back(found.Id(i));
                    }
                    std::reverse(ids.begin(), ids.end());
                    SetResult(library->MakeTrackList(ids.data(), ids.size()), revealTrack);
                    FinishSourceRefresh(revealTrack);
                });
        }
        catch (const api::Error& error) {
            Report(error.Result());
            FinishSourceRefresh(revealTrack);
        }
    }

    void RefreshPlaylists() {
        if (!musikcore) {
            return;
        }
        try {
            auto ticket = ++playlistTicket;

            library->ListPlaylists(*musikcore, [this, ticket](mc_result result, std::vector<api::PlaylistEntry> entries, std::string_view) {
                    if (closing || ticket != playlistTicket) {
                        return;
                    }
                    if (playlistEditor) {
                        return;
                    }
                    if (result != MC_OK) {
                        Report(result);
                        return;
                    }
                    auto selectedSource = selectedSources[browsingRemote ? 1 : 0];
                    if (selectedSource) {
                        sourcePlaylistCache[*selectedSource].clear();
                    }
                    else {
                        sourcePlaylistCache.clear();
                    }
                    for (const auto& entry : entries) {
                        if (entry.sourceId && (!selectedSource || *entry.sourceId == *selectedSource)) {
                            auto& cache = sourcePlaylistCache[*entry.sourceId];
                            cache.push_back(entry);
                        }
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
            library->OpenPlaylist(*musikcore, selectedPlaylist,
                [this, version](mc_result result, api::TrackList found, std::string_view) {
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

    void RefreshQueue(bool reloadMetadata = false) {
        try {
            auto queue = playback->Queue();
            if (queue) {
                if (!reloadMetadata && visibleQueue && trackList.window && visibleQueue->SameEntries(*queue)) {
                    const bool currentChanged = visibleQueue->CurrentIndex() != queue->CurrentIndex();
                    visibleQueue = std::move(queue);
                    if (currentChanged) {
                        trackList.control.Invalidate(FALSE);
                    }
                    SelectCurrentQueueRow();
                    return;
                }
                ++trackList.generation;
                visibleQueue = std::move(queue);
                SetResult(visibleQueue->Tracks());
            }
            else {
                ++trackList.generation;
                visibleQueue.reset();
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
        pendingPlaylistSelection.reset();
        pendingSelectionPlaylist = 0;
        pendingSourceRefresh = false;
        ++trackList.generation;
        ResetSummary();
        trackList.window.reset();
        trackResultReady = false;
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
    void FinishSourceRefresh(int64_t revealTrack = 0) {
        if (!pendingSourceRefresh) {
            return;
        }
        pendingSourceRefresh = false;
        RefreshCategories(false, revealTrack);
        RefreshPlaylists();
    }
    void SetResult(api::TrackList found, int64_t revealTrack = 0) {
        InstallResult(std::move(found));
        const bool manual = showQueue || selectedPlaylist;
        trackList.ApplySort(
            *musikcore, manual,
            [this](std::vector<int64_t> ids) {
                InstallResult(library->MakeTrackList(ids.data(), ids.size()));
            },
            [this](mc_result error) {
                Report(error);
            },
            [this, revealTrack] {
                trackResultReady = true;
                RestorePlaylistSelection();
                SelectCurrentQueueRow();
                if (revealTrack && transport.hasActiveTrack && revealTrack == transport.playingId) {
                    RevealTrackRow(revealTrack);
                }
                RevealStartupTrack();
            });
    }

    void RevealStartupTrack() {
        if (!revealStartupTrack || !trackResultReady || !trackList.window || showQueue || selectedPlaylist ||
            !transport.hasActiveTrack || !transport.playingId) {
            return;
        }
        CancelStartupReveal();
        if (!RevealTrackRow(transport.playingId) && selectedSources[browsingRemote ? 1 : 0]) {
            RevealPlayingTrack();
            return;
        }
        categories.RevealCategories({ transport.playingGenre, transport.playingArtist, transport.playingAlbum });
    }

    bool RevealTrackRow(int64_t id) {
        const auto& result = trackList.window->Result();
        for (int row = 0; row < trackList.control.GetItemCount(); ++row) {
            if (result.Id(row) == id) {
                trackList.control.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
                trackList.control.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                trackList.control.SetSelectionMark(row);
                trackList.control.EnsureVisible(row, FALSE);
                RequestVisible();
                return true;
            }
        }
        return false;
    }

    void SelectCurrentQueueRow() {
        if (!showQueue || !selectCurrentQueueRow || !visibleQueue || !trackList.window) {
            return;
        }
        if (trackList.control.GetSelectedCount() > 0) {
            selectCurrentQueueRow = false;
            return;
        }
        const auto current = visibleQueue->CurrentIndex();
        if (current >= visibleQueue->Size()) {
            return;
        }
        for (int row = 0; row < trackList.control.GetItemCount(); ++row) {
            if (trackList.SourceRow(row) == current) {
                selectCurrentQueueRow = false;
                trackList.control.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                trackList.control.SetSelectionMark(row);
                trackList.control.EnsureVisible(row, FALSE);
                return;
            }
        }
    }

    void RestorePlaylistSelection() {
        if (!pendingPlaylistSelection || !trackList.window || selectedPlaylist != pendingSelectionPlaylist) return;
        auto ids = std::move(*pendingPlaylistSelection);
        pendingPlaylistSelection.reset();
        pendingSelectionPlaylist = 0;
        std::unordered_set<int64_t> selected(ids.begin(), ids.end());
        trackList.control.SetItemState(-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        int first = -1;
        for (size_t row = 0; row < trackList.window->Result().Size(); ++row) {
            auto source = trackList.SourceRow(row);
            auto id = trackList.window->Result().PlaylistTrackId(source);
            if (id > 0 && selected.count(id)) {
                trackList.control.SetItemState(static_cast<int>(row), LVIS_SELECTED, LVIS_SELECTED);
                if (first < 0) first = static_cast<int>(row);
            }
        }
        if (first >= 0) {
            trackList.control.SetItemState(first, LVIS_FOCUSED, LVIS_FOCUSED);
            trackList.control.SetSelectionMark(first);
            trackList.control.EnsureVisible(first, FALSE);
        }
    }

    void InstallResult(api::TrackList found) {
        trackResultReady = false;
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
    std::optional<Server> connectedEndpoint;
    bool browsingRemote = false;
    unsigned connectionTicket = 0, collectionTicket = 0;
    std::optional<api::PlayQueue> visibleQueue;
    bool writePending = false;
    std::array<std::optional<int>, 3> categorySelectionChanges;
    bool categoryTrackDrag = false;
    std::optional<std::vector<int64_t>> pendingPlaylistSelection;
    int64_t pendingSelectionPlaylist = 0;
    PlaylistSelection dragSelection;
    std::vector<size_t> draggedPlaylistRows;
    int draggingDivider = 0, dragRow = -1;
    static constexpr UINT DividerTimer = 6;
    static constexpr UINT CategoryRetryTimer = 7;
    static constexpr UINT ArtworkTimer = 8;
    bool dividerTimerPending = false;
    std::optional<int> pendingDividerExtent;
    size_t dragVersion = 0;
    PlaybackPanel transport;
    bool visibleQueued = false, categoryPagesQueued = false;
    FrameLayout frameLayout;
    SourcePane sourcePane;
    DockPane docking = DockPane::None;
    DockPane pendingDock = DockPane::None;
    int pendingCategory = -1;
    POINT dragOrigin {};
    int categoryDrag = -1;
    int categoryHover = -1;
    int hoverDockMenu = -1, pressedDockMenu = -1;
    std::array<std::unique_ptr<FloatingPane>, 6> floating;
    CStatic dockTargets[8];
    CStatic dockDragLabel;
    std::optional<bool> dockHover;
    std::optional<DockItem> dockItemHover;
    std::optional<DockEdge> dockEdgeHover;
    bool dockRootHover = false;
    bool treeResizing = false;
    int treeResizeDirection = 0;
    POINT treeResizePoint {};
    bool showGenres = true;
    HFONT regularFont = nullptr, boldFont = nullptr;
    ResultSummary summary;
    Artwork cover;
    double artworkReveal = 0;
    CStatic coverView;
    bool closing = false;
    size_t playlistTicket = 0;
    std::optional<api::Library> library;
    int dropPlaylistRow = -1, dropTrackRow = -1;
    bool dropAfter = false;
    int hoverSidebarRow = -1, hoverAddRow = -1, pressedAddRow = -1;
    CListBox sidebar;
    bool sidebarPrinting = false;
    bool sidebarSizing = false;
    HWND playlistEditor = nullptr;
    bool searchVisible = false;
    int playlistEditRow = -1, globalPlaylistRow = -1;
    int64_t playlistEditTarget = 0;
    std::optional<int32_t> playlistEditSource;
    std::vector<std::pair<int32_t, std::wstring>> sourceEntries;
    std::vector<SidebarRow> sidebarRows;
    CButton settingsButton, eqButton, visualsButton;
    std::vector<std::string> availableLocales;
    CTabCtrl libraryChoice;
    bool connecting = false;
    CEdit search;
    TrackList trackList;
    CButton folders, scan, cancelScan;
    CStatic dividerGuide, status;
    CStatic equalizerHeading;
    HWND equalizer = nullptr;
    std::unique_ptr<api::Context> musikcore;
    std::unique_ptr<api::Playback> playback;
    std::unique_ptr<api::Indexer> indexer;
    api::Listener playbackListener;
    api::Listener queueListener;
    api::Listener indexerListener;
    api::Listener playlistListener;

    bool showQueue = false, selectCurrentQueueRow = false;
    bool revealStartupTrack = true, trackResultReady = false;
    bool pendingSourceRefresh = false;
    bool searchRefreshPending = false;
    int64_t selectedPlaylist = 0;
    std::vector<api::PlaylistEntry> playlists;
    std::unordered_map<int32_t, std::vector<api::PlaylistEntry>> sourcePlaylistCache;
    CategoryBrowser categories;
};

int RunMainWindow(int show, bool indexer, std::wstring remoteHost) {
    MainWindow window;
    if (!window.Create(nullptr, CWindow::rcDefault, L"musikcube", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN)) {
        return 1;
    }
    window.ResizeClient(1000, 650);
    CenterWindowInWorkArea(window);
    // Hold back the first composed dark frame until the native children have painted.
    BOOL cloak = TRUE;
    const bool cloaked = Theme::IsDark() && show != SW_HIDE &&
        SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak)));
    window.ShowWindow(show);
    if (cloaked) {
        window.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        cloak = FALSE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }
    if (indexer) {
        window.PostMessage(WM_COMMAND, MainWindow::Folders);
    }
    if (!remoteHost.empty()) {
        window.ConnectHost(std::move(remoteHost));
    }
    else {
        window.RestoreLibrarySelection();
    }
    MSG message {};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN || message.message == WM_LBUTTONDOWN ||
            message.message == WM_RBUTTONDOWN || message.message == WM_MBUTTONDOWN || message.message == WM_MOUSEWHEEL) {
            window.CancelStartupReveal();
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE && window.CancelDrag()) {
            continue;
        }
        if (message.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0) {
            if (message.wParam == 'K') {
                if (!(message.lParam & (1L << 30))) {
                    window.RevealPlayingTrack();
                }
                continue;
            }
            if (message.wParam == 'A' && window.SelectAll(message.hwnd)) {
                continue;
            }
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
            window.SendMessage(WM_COMMAND, 2421);
            continue;
        }
        TranslateMessage(&message);
        DispatchMessage(&message);
    }
    return (int) message.wParam;
}
