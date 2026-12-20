#import <AppKit/AppKit.h>
#include <musikcore/musikcore.hpp>
#include <musikcore/track-list-window.hpp>
#include <array>
#include <map>
#include <set>

namespace api = musik::core::api;

inline NSString *Text(std::string_view value) {
    return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding]
               ?: @"";
}
inline NSString *Time(double seconds) {
    auto n = (NSInteger)std::max(0., seconds);
    return [NSString stringWithFormat:@"%ld:%02ld", n / 60, n % 60];
}

#ifdef CARBON_TEST
bool PrepareBackgroundWindow(NSWindow *window);
#endif

inline void ShowWindow(NSWindow *window) {
#ifdef CARBON_TEST
    if (PrepareBackgroundWindow(window)) {
        [window orderBack:nil];
        return;
    }
#endif
    [window makeKeyAndOrderFront:nil];
}

void Confirm(NSWindow *window, NSAlert *alert, NSString *action, void (^accept)(void));
void CenterDialog(NSWindow *dialog, NSWindow *parent, NSSize size);
void FitSettingsPanel(NSView *view, NSWindow *parent);

NSColor *CarbonTint();
void SetCarbonTint(NSColor *color);
NSColor *ThemeColor(NSString *key);
NSImage *ThemeIcon(NSString *name);

struct SourcePaneRow {
    enum Kind { Heading, AllTracks, Queue, Search, Source, Playlist, Draft, Pending };
    Kind kind;
    size_t index = 0;
    NSString *title = @"";
    NSString *icon = nil;
    bool indented = false;
};
struct Category {
    std::string field;
    size_t count = 0;
    uint64_t generation = 0;
    std::map<size_t, api::CategoryPage> pages;
    std::map<size_t, mc_request_id> pending;
    std::set<int64_t> selection;
    std::string nameFilter;
};

@class RemoteTab;

@interface Browser : NSObject <NSApplicationDelegate, NSTableViewDelegate, NSTableViewDataSource,
                               NSSearchFieldDelegate, NSMenuDelegate> {
  @public
    NSWindow *window;
    NSSplitView *horizontal, *vertical, *categories;
    NSStackView *root, *transport;
    NSTableView *sidebar, *tracks;
    NSArray<NSTableView *> *panes;
    NSSearchField *search;
    NSTextField *status, *song, *credits, *clockLabel, *durationLabel, *volumePercent;
    NSSegmentedControl *libraryChoice;
    NSScrollView *libraryStrip;
    NSLayoutConstraint *libraryStripWidth;
    NSButton *connectionsButton;
    std::string filterText;
    mc_request_id summaryRequest;
    uint64_t summaryGeneration;
    mc_request_id sortRequest;
    uint64_t sortGeneration;
    std::vector<size_t> displayOrder;
    std::string manualColumn;
    bool manualDescending;
    NSLayoutConstraint *categoryMinimum, *buttonGridWidth;
    NSView *summaryPanel, *spectrumView;
    NSSlider *seek, *volume;
    NSButton *playButton, *shuffleButton, *repeatButton, *muteButton;
    CALayer *art;
    NSLayoutConstraint *artWidth;
    uint64_t artVersion;
    NSTextField *playlistEditor;
    std::optional<int32_t> editorSource;
    id playlistClickMonitor;
    NSMenu *trackMenu;
    NSStackView *equalizer;
    NSButton *visualizerButton, *eqEnabled, *eqButton, *globalPlaylistAdd, *sourcePlaylistAdd;
    NSPanel *settingsPanel;
    NSPopUpButton *eqPreset, *appearanceChoice, *visualizerChoice;
    NSArray<NSSlider *> *eqSliders;
    NSArray<NSTextField *> *eqReadouts;
    std::unique_ptr<api::Context> core;
    std::unique_ptr<api::Playback> playback;
    std::unique_ptr<api::Indexer> indexer;
    api::Listener playbackListener;
    api::Listener queueListener;
    api::Listener indexerListener;
    api::Listener playlistListener;
    api::Listener equalizerListener;

    std::optional<api::Library> library;
    NSMutableArray<RemoteTab *> *remoteTabs;
    RemoteTab *activeRemote, *pendingRemote, *playbackRemote;
    std::unique_ptr<api::TrackListWindow> rows;
    std::unique_ptr<api::TrackListWindow> sortedWindow;
    std::optional<api::PlayQueue> queue;
    std::optional<api::Track> activeTrack;
    bool loadingTrack;
    std::array<Category, 3> categoryStates;
    std::vector<SourcePaneRow> sourcePaneRows;
    std::vector<api::PlaylistEntry> playlists;
    std::vector<api::SourceEntry> sources;
    std::optional<int32_t> source;
    int64_t playlist;
    bool showingQueue, suppress, closing, reverse;
    mc_track_search_order order;
    uint64_t generation, libraryGeneration;
    BOOL editing, internalDrag, resultPending;
    NSView *dockTitle;
    NSMutableDictionary<NSString *, NSPanel *> *floating;
    NSMutableDictionary<NSString *, NSView *> *homeSlots;
    std::unique_ptr<api::Player> uriPlayer;
    BOOL spectrumCapturing;
    NSTimer *spectrumTimer, *clockTimer, *visualizerTimer;
    NSMutableArray<NSString *> *activity;
    NSTableView *activityTable;
    NSPanel *activityPanel;
    uint64_t dragGeneration;
    NSArray<NSNumber *> *dragRows;
    NSInteger dragCategory;
    NSView *sideView;
    uint64_t listVersion;
    std::vector<int64_t> selectionIds;
    mc_request_id searchRequest;
}
- (void)install:(api::TrackList)found;
- (void)loadCategory:(NSUInteger)pane offset:(size_t)offset;
- (api::LibraryFilter)filterExcept:(NSInteger)pane;
- (BOOL)isPlayingRow:(NSInteger)row inTable:(NSTableView *)table;
- (NSInteger)sourceRow:(NSInteger)row;
- (void)presentError:(NSString *)message;
- (BOOL)browsingRemote;
- (void)loadLibrary;
- (NSInteger)playlistIndexAtRow:(NSInteger)row;
- (void)refreshSidebar;
- (void)reloadSidebar;
- (void)refresh;
- (void)refreshTracks;

- (void)restoreSelection;
- (void)summaryFrom:(size_t)offset seconds:(double)seconds bytes:(uint64_t)bytes;
- (void)resetCategory:(NSUInteger)i;
- (void)refreshQueue;
- (void)updateViewport;
- (void)report:(mc_result)result;
- (void)find:(id)sender;
@end

@interface Browser (Window)
- (void)buildWindow;
@end

@interface Browser (Player)
- (void)updateTransport;
- (void)zoomInterface:(NSMenuItem *)sender;
- (void)updateArt;
- (void)buildTransport;

- (void)buildMenus;
- (void)editPlaylist:(id)sender;
- (void)cancelPlaylistEdit;

- (void)displayTabs:(NSArray<NSString *> *)labels selected:(NSInteger)selected;
- (void)folders:(id)sender;
- (void)rescan:(id)sender;
@end

@interface Browser (Connections)
- (void)restoreConnections;
- (void)shutdownConnections;
- (void)showConnections:(id)sender;
- (void)localLibrary:(id)sender;
- (void)chooseLibrary:(NSSegmentedControl *)sender;
- (void)closeConnection:(NSButton *)sender;
@end

@interface Browser (Drag)
- (void)configureDragging;
- (void)dock:(NSString *)item index:(NSInteger)index;
- (std::vector<size_t>)selectedPositions;
- (void)writeFinished:(mc_result)result;
- (void)playSelection:(id)sender;
- (void)removeRows:(id)sender;
- (void)queueSelection:(id)sender;
- (void)addSelection:(id)sender;
- (void)rate:(id)sender;
- (void)clickRating:(NSInteger)slot row:(NSInteger)row;
@end

@interface Browser (PluginSettings)
- (void)plugins:(id)sender;
@end

@interface Browser (Settings)
- (void)showAppearance:(id)sender;
- (void)configureOutput:(id)sender;
- (void)settings:(NSString *)name view:(NSView *)view;
- (void)librarySettings:(id)sender;
@end

@interface Browser (Equalizer)
- (void)refreshEqualizer;
- (void)showEqualizer:(id)sender;
@end

@interface Browser (Sorting)
- (void)sortManual;
@end

@interface Browser (Extras)

- (void)showActivity:(id)sender;
- (void)record:(NSString *)line;
- (void)startSpectrum;
- (void)setSpectrumPlaying:(BOOL)playing;

- (void)openURI:(id)sender;
@end
