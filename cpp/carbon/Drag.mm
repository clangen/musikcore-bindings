#import "Browser.h"
#import <Carbon/Carbon.h>
#include <numeric>

namespace {
using carbon::categoryPageSize;
constexpr CGFloat dockZone = 1. / 3.;
constexpr CGFloat titleInset = 6;
constexpr CGFloat headingHeight = 19;
constexpr CGFloat floatingMinWidth = 180;
constexpr CGFloat floatingMinHeight = 62;
constexpr NSSize dragImageSize = {32, 22};
constexpr NSSize gripSize = {14, 32};
} // namespace

static NSPasteboardType const rowsType = @"io.musikcube.carbon.rows";
static NSPasteboardType const layoutType = @"io.musikcube.carbon.layout";

@interface Browser (Floating)
- (void)floatPane:(NSString *)part at:(NSPoint)point;
- (void)returnPane:(NSString *)part;
@end

@interface Browser (LayoutTargets)
- (NSInteger)categoryAtPoint:(NSPoint)point inView:(NSView *)view;
- (NSString *)headingForCategory:(NSTableView *)table filtered:(BOOL *)filtered;
- (void)showLayoutGuide:(NSView *)guide;
- (BOOL)containsScreenPoint:(NSPoint)point;
@end

@interface LayoutGuide : NSView <NSDraggingDestination>
@property(nonatomic, weak) Browser *app;
@property(nonatomic, copy) NSString *part;
@end
@implementation LayoutGuide
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    return [self draggingUpdated:info];
}
- (NSInteger)target:(id<NSDraggingInfo>)info {
    NSPoint pt = [self convertPoint:info.draggingLocation fromView:nil];
    if (NSIsEmptyRect(self.bounds) || !NSPointInRect(pt, self.bounds)) {
        return -1;
    }
    if ([_part isEqual:@"sources"]) {
        if (pt.x < NSWidth(self.bounds) * dockZone) {
            return 0;
        }
        if (pt.x > NSWidth(self.bounds) * (1 - dockZone)) {
            return 1;
        }
    } else if ([_part isEqual:@"player"]) {
        if (pt.y > NSHeight(self.bounds) * (1 - dockZone)) {
            return 0;
        }
        if (pt.y < NSHeight(self.bounds) * dockZone) {
            return 1;
        }
    } else {
        return [_app categoryAtPoint:pt inView:self];
    }
    return -1;
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
    NSInteger i = [self target:info];
    self.layer.borderWidth = i >= 0 ? 2 : 0;
    return i >= 0 ? NSDragOperationMove : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    NSInteger i = [self target:info];
    if (i < 0) {
        return NO;
    }
    [_app dock:_part index:i];
    return YES;
}
@end

@interface LayoutHandle : NSTableHeaderView <NSDraggingSource>
@property(nonatomic, weak) Browser *app;
@property(nonatomic, copy) NSString *part;
@property(nonatomic, strong) LayoutGuide *guide;
@end
@implementation LayoutHandle
- (void)drawRect:(NSRect)dirty {
    if (!self.tableView) {
        return;
    }
    [ThemeColor(@"heading") setFill];
    NSRectFill(dirty);
    BOOL filtered = NO;
    NSString *title = [_app headingForCategory:self.tableView filtered:&filtered];
    if (!title) {
        return;
    }
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{
        NSParagraphStyleAttributeName : style,
        NSForegroundColorAttributeName : ThemeColor(filtered ? @"categoryFilterText" : @"headingText"),
        NSFontAttributeName : [NSFont boldSystemFontOfSize:carbon::secondaryFontSize]
    };
    CGFloat height = [title sizeWithAttributes:attrs].height;
    [title drawInRect:NSMakeRect(titleInset, (NSHeight(self.bounds) - height) / 2,
                                 NSWidth(self.bounds) - 2 * titleInset, height)
        withAttributes:attrs];
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    return self.tableView != nil;
}
- (void)mouseDown:(NSEvent *)event {
    NSEvent *next = [self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp];
    if (next.type != NSEventTypeLeftMouseDragged) {
        if (self.tableView) {
            [self.window makeFirstResponder:self.tableView];
        }
        return;
    }
    LayoutGuide *guide = [LayoutGuide new];
    guide.app = _app;
    guide.part = _part;
    guide.wantsLayer = YES;
    guide.layer.borderColor = NSColor.controlAccentColor.CGColor;
    [guide registerForDraggedTypes:@[ layoutType ]];
    [_app showLayoutGuide:guide];
    self.guide = guide;
    NSPasteboardItem *payload = [NSPasteboardItem new];
    [payload setString:_part forType:layoutType];
    NSDraggingItem *drag = [[NSDraggingItem alloc] initWithPasteboardWriter:payload];
    NSImage *icon = [NSImage imageWithSystemSymbolName:@"rectangle.split.3x1"
                              accessibilityDescription:@"Move pane"];
    [drag setDraggingFrame:NSMakeRect([self convertPoint:event.locationInWindow fromView:nil].x, 0,
                                      dragImageSize.width, dragImageSize.height)
                  contents:icon];
    [self beginDraggingSessionWithItems:@[ drag ] event:next source:self];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)s
    sourceOperationMaskForDraggingContext:(NSDraggingContext)c {
    return c == NSDraggingContextWithinApplication ? NSDragOperationMove : NSDragOperationNone;
}
- (void)draggingSession:(NSDraggingSession *)s endedAtPoint:(NSPoint)p operation:(NSDragOperation)op {
    [_guide removeFromSuperview];
    self.guide = nil;
    if (op == NSDragOperationNone && ![_app containsScreenPoint:p] &&
        !(NSApp.currentEvent.type == NSEventTypeKeyDown && NSApp.currentEvent.keyCode == kVK_Escape)) {
        [_app floatPane:_part at:p];
    }
}
@end

@implementation Browser (LayoutTargets)
- (NSInteger)categoryAtPoint:(NSPoint)point inView:(NSView *)view {
    for (NSUInteger i = 0; i < panes.count; ++i) {
        NSView *pane = panes[i].enclosingScrollView;
        if (!pane.hidden && NSPointInRect(point, [view convertRect:pane.bounds fromView:pane])) {
            return i;
        }
    }
    return -1;
}
- (NSString *)headingForCategory:(NSTableView *)table filtered:(BOOL *)filtered {
    NSUInteger i = [panes indexOfObjectIdenticalTo:table];
    if (i == NSNotFound) {
        return nil;
    }
    NSString *name = @[ @"Genres", @"Artists", @"Albums" ][i];
    const auto &category = categoryStates[i];
    *filtered = !category.nameFilter.empty();
    if (*filtered) {
        return [NSString
            stringWithFormat:@"%@ (filter: '%@') · %zu", name, Text(category.nameFilter), category.count];
    }
    return [NSString stringWithFormat:@"%@ (%zu visible)", name, category.count];
}
- (void)showLayoutGuide:(NSView *)guide {
    guide.frame = root.bounds;
    [root addSubview:guide positioned:NSWindowAbove relativeTo:nil];
}
- (BOOL)containsScreenPoint:(NSPoint)point {
    return NSPointInRect(point, window.frame);
}
@end

static void menuEntry(NSMenu *m, NSString *title, Browser *app, SEL action, NSInteger tag = 0) {
    NSMenuItem *i = [m addItemWithTitle:title action:action keyEquivalent:@""];
    i.tag = tag;
    i.target = app;
}
static NSArray<NSNumber *> *categoryOrder() {
    NSArray *saved = [NSUserDefaults.standardUserDefaults arrayForKey:@"CategoryOrder"];
    if (saved.count == carbon::categoryCount && [saved containsObject:@0] && [saved containsObject:@1] &&
        [saved containsObject:@2]) {
        return saved;
    }
    return @[ @0, @1, @2 ];
}

@implementation Browser (Drag)
- (void)configureDragging {
    floating = [NSMutableDictionary dictionary];
    homeSlots = [NSMutableDictionary dictionary];
    int index = 0;
    for (NSTableView *table in [@[ sidebar ] arrayByAddingObjectsFromArray:panes]) {
        LayoutHandle *header =
            [[LayoutHandle alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(table.frame), headingHeight)];
        header.app = self;
        header.part = index ? [NSString stringWithFormat:@"category%d", index - 1] : @"sources";
        if (index) {
            header.toolTip = @"Type to filter, Backspace to edit, or Escape to clear. Drag to move.";
            table.headerView = header;
        } else {
            table.headerView = nil;
            header.frame = NSMakeRect(0, 0, NSWidth(table.bounds), table.rowHeight);
            header.autoresizingMask = NSViewWidthSizable;
            [table addSubview:header];
        }
        ++index;
    }
    LayoutHandle *grip = [[LayoutHandle alloc] initWithFrame:NSRect{NSZeroPoint, gripSize}];
    grip.app = self;
    grip.part = @"player";
    grip.toolTip = @"Drag playback to the top or bottom";
    grip.frame = song.bounds;
    grip.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [song addSubview:grip];
    for (NSTableView *table in [@[ tracks, sidebar ] arrayByAddingObjectsFromArray:panes]) {
        [table registerForDraggedTypes:@[ rowsType ]];
        [table setDraggingSourceOperationMask:NSDragOperationMove | NSDragOperationCopy forLocal:YES];
    }
    sideView = sidebar.enclosingScrollView;
    trackMenu = [NSMenu new];
    trackMenu.delegate = self;
    tracks.menu = trackMenu;
    NSMenu *sideMenu = [NSMenu new];
    sideMenu.delegate = self;
    sidebar.menu = sideMenu;
    auto prefs = NSUserDefaults.standardUserDefaults;
    [self dock:@"sources" index:[prefs integerForKey:@"SourcesPosition"]];
    /* AppKit restores widths by position. put Sources on its saved side first. */
    horizontal.autosaveName = @"CarbonSources";
    if ([prefs boolForKey:@"PlaybackAtTop"]) {
        [self dock:@"player" index:0];
    }
    /* keep the genre view alive without leaving a divider in its former slot. */
    categories.arrangesAllSubviews = NO;
    [self arrangeCategories:categoryOrder()];
    if ([prefs boolForKey:@"HideGenres"]) {
        [self toggleGenres:nil];
    }
}
- (void)arrangeCategories:(NSArray<NSNumber *> *)paneOrder {
    NSInteger slot = 0;
    for (NSNumber *index in paneOrder) {
        NSScrollView *view = panes[index.unsignedIntegerValue].enclosingScrollView;
        if (!view.hidden) {
            [categories insertArrangedSubview:view atIndex:slot++];
        }
    }
}
- (void)dock:(NSString *)part index:(NSInteger)index {
    for (NSString *key in floating.allKeys) {
        [self returnPane:key];
    }
    if ([part isEqual:@"sources"]) {
        if (horizontal.arrangedSubviews[index] != sideView) {
            CGFloat width = NSWidth(sideView.frame);
            [sideView removeFromSuperview];
            [horizontal insertArrangedSubview:sideView atIndex:index];
            [window layoutIfNeeded];
            CGFloat position = index ? NSWidth(horizontal.bounds) - horizontal.dividerThickness - width : width;
            [horizontal setPosition:position ofDividerAtIndex:0];
        }
        [horizontal setHoldingPriority:NSLayoutPriorityDefaultLow forSubviewAtIndex:1 - index];
        [horizontal setHoldingPriority:NSLayoutPriorityDragThatCannotResizeWindow - 1 forSubviewAtIndex:index];
        [self layoutSearch];
        [NSUserDefaults.standardUserDefaults setInteger:index forKey:@"SourcesPosition"];
    } else if ([part isEqual:@"player"]) {
        [NSUserDefaults.standardUserDefaults setBool:index == 0 forKey:@"PlaybackAtTop"];
        [root removeArrangedSubview:transport];
        [transport removeFromSuperview];
        [root insertArrangedSubview:transport atIndex:index ? root.arrangedSubviews.count : 1];
        [transport.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    } else {
        NSInteger from = [[part substringFromIndex:8] integerValue];
        if (from == index) {
            return;
        }
        NSMutableArray *paneOrder = [categoryOrder() mutableCopy];
        [paneOrder exchangeObjectAtIndex:[paneOrder indexOfObject:@(from)]
                       withObjectAtIndex:[paneOrder indexOfObject:@(index)]];
        [self arrangeCategories:paneOrder];
        [NSUserDefaults.standardUserDefaults setObject:paneOrder forKey:@"CategoryOrder"];
    }
}
- (void)toggleGenres:(id)sender {
    [self returnPane:@"category0"];
    NSScrollView *genres = panes[0].enclosingScrollView;
    genres.hidden = !genres.hidden;
    if (genres.hidden) {
        [categories removeArrangedSubview:genres];
    } else {
        [categories insertArrangedSubview:genres atIndex:[categoryOrder() indexOfObject:@0]];
        [self equalizeCategories];
    }
    [NSUserDefaults.standardUserDefaults setBool:genres.hidden forKey:@"HideGenres"];
}
- (void)resetLayout:(id)sender {
    /* docking returns any floating panels before rearranging their views. */
    [self dock:@"sources" index:0];
    [self dock:@"player" index:1];
    if (equalizer) {
        [self showEqualizer:nil];
    }
    if (panes[0].enclosingScrollView.hidden) {
        [self toggleGenres:nil];
    }
    [NSUserDefaults.standardUserDefaults removeObjectForKey:@"CategoryOrder"];
    [self arrangeCategories:categoryOrder()];
    [self resetPaneSizes];
    [self equalizeCategories];
}
- (std::vector<size_t>)selectedPositions {
    std::vector<size_t> positions;
    for (NSUInteger i = tracks.selectedRowIndexes.firstIndex; i != NSNotFound;
         i = [tracks.selectedRowIndexes indexGreaterThanIndex:i]) {
        positions.push_back([rows sourceRow:i]);
    }
    return positions;
}
- (BOOL)canQueue {
    if (!playback || !library || queueRemoval.Pending() || closing) {
        return NO;
    }
    try {
        auto target = playback->Status();
        return target.availability == MC_PLAYBACK_READY &&
               (target.destination == MC_PLAYBACK_DESTINATION_LOCAL ||
                (playbackRemote && playbackRemote == activeRemote));
    } catch (const api::Error &) {
        return NO;
    }
}
- (void)clearQueue:(NSMenuItem *)sender {
    if (!showingQueue || !queue || queueRemoval.Pending()) {
        return;
    }
    try {
        auto latest = playback->Queue();
        if (sender.tag != (NSInteger)rows.generation || !latest || !latest->SameEntries(*queue)) {
            [self reportQueueError:MC_ERROR_STALE_SNAPSHOT];
            return;
        }
        [self reportQueueError:playback->ClearQueue()];
    } catch (const api::Error &error) {
        [self reportQueueError:error.Result()];
    }
}
- (api::TrackSearchCompletion)queueCompletion {
    return [self, ticket = libraryGeneration](mc_result result, api::TrackList found, std::string_view detail) {
        if (![self isCurrentLibrary:ticket]) {
            return;
        }
        if (result != MC_OK) {
            if (result != MC_ERROR_CANCELLED && !detail.empty()) {
                [self presentError:Text(detail)];
            } else {
                [self report:result];
            }
        } else if (![self canQueue]) {
            [self presentError:@"Playback is unavailable. Try adding the tracks again."];
        } else if (found.Size()) {
            [self reportQueueError:playback->InsertResult(found, MC_PLAYBACK_TRACK_APPEND)];
        }
    };
}
- (BOOL)enqueuePlaylist:(int64_t)identity {
    if (![self canQueue]) {
        return NO;
    }
    try {
        library->OpenPlaylist(*core, identity, [self queueCompletion]);
        return YES;
    } catch (const api::Error &error) {
        [self report:error.Result()];
        return NO;
    }
}
- (void)queuePlaylist:(NSMenuItem *)sender {
    [self enqueuePlaylist:sender.tag];
}
- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    NSTableView *table = menu == trackMenu ? tracks : sidebar;
    if (table.clickedRow >= 0 && ![table isRowSelected:table.clickedRow]) {
        [table selectRowIndexes:[NSIndexSet indexSetWithIndex:table.clickedRow] byExtendingSelection:NO];
    }
    if (menu != trackMenu) {
        if (sidebar.selectedRow == carbon::queueRow) {
            if (queue && queue->Size() && !queueRemoval.Pending()) {
                menuEntry(menu, @"Clear Queue", self, @selector(clearQueue:), rows.generation);
            }
            return;
        }
        auto selected = [self selectedPlaylist];
        if (selected && [self canQueue]) {
            menuEntry(menu, @"Add to Queue", self, @selector(queuePlaylist:), selected->id);
        }
        if (![self canWritePlaylists]) {
            return;
        }
        menuEntry(menu, @"New Playlist…", self, @selector(newPlaylist:));
        if ([self canEditSmartPlaylists]) {
            menuEntry(menu, @"New Smart Playlist…", self, @selector(newSmartPlaylist:));
        }
        if (selected && selected->kind == MC_PLAYLIST_SMART) {
            if ([self canEditSmartPlaylists]) {
                menuEntry(menu, @"Edit Rules…", self, @selector(editRules:));
            }
            menuEntry(menu, @"Save as Regular Playlist…", self, @selector(saveFixedCopy:));
        }
        if (selected) {
            menuEntry(menu, @"Rename Playlist…", self, @selector(renamePlaylist:));
            menuEntry(menu, @"Delete Playlist…", self, @selector(deletePlaylist:));
        }
        return;
    }
    bool available = true;
    if (showingQueue) {
        for (NSUInteger i = tracks.selectedRowIndexes.firstIndex; i != NSNotFound;
             i = [tracks.selectedRowIndexes indexGreaterThanIndex:i]) {
            if ([self trackRow:i].Unavailable()) {
                available = false;
                break;
            }
        }
    }
    if (available) {
        menuEntry(menu, @"Play", self, @selector(playSelection:));
    }
    if (available && [self canQueue]) {
        menuEntry(menu, @"Play Next", self, @selector(queueSelection:), MC_PLAYBACK_TRACK_PLAY_NEXT);
        menuEntry(menu, @"Add to Queue", self, @selector(queueSelection:), MC_PLAYBACK_TRACK_APPEND);
    }
    if (available && [self canWritePlaylists]) {
        auto entry = [menu addItemWithTitle:@"Add to Playlist" action:nil keyEquivalent:@""];
        entry.submenu = [NSMenu new];
        auto positions = [self selectedPositions];
        for (auto &p : playlists) {
            if (![self accepts:p positions:positions]) {
                continue;
            }
            menuEntry(entry.submenu, Text(p.name), self, @selector(addSelection:), p.id);
        }
        if (!entry.submenu.numberOfItems) {
            [menu removeItem:entry];
        }
        auto rating = [menu addItemWithTitle:@"Rating" action:nil keyEquivalent:@""];
        rating.submenu = [NSMenu new];
        for (int i = 0; i <= MC_TRACK_RATING_MAX; ++i) {
            menuEntry(rating.submenu,
                      i ? [@"" stringByPaddingToLength:i withString:@"★" startingAtIndex:0] : @"Unrated", self,
                      @selector(rate:), i);
        }
    }
    if ([self manualPlaylist] || (showingQueue && !queueRemoval.Pending())) {
        menuEntry(menu, @"Remove Selected Rows", self, @selector(removeRows:));
    }
}
- (void)playSelection:(id)sender {
    if (rows.pending || !rows.count) {
        return;
    }
    NSInteger i = [rows sourceRow:MAX(0, tracks.selectedRow)];
    if (showingQueue && queue) {
        [self reportQueueError:[self trackRow:MAX(0, tracks.selectedRow)].Unavailable()
                                   ? MC_ERROR_NOT_FOUND
                                   : playback->PlayQueueEntry(*queue, i)];
        return;
    }
    /* only an explicit local play should take the transport away from a server. */
    if (![self browsingRemote] && ![self useLocalPlayback]) {
        return;
    }
    if (!rows.reversed) {
        [self reportQueueError:playback->Play(*rows.list, i)];
        return;
    }
    try {
        std::vector<size_t> positions(rows.count);
        std::iota(positions.rbegin(), positions.rend(), size_t{0});
        auto sorted = rows.list->CopyRows(positions.data(), positions.size());
        [self reportQueueError:playback->Play(sorted, MAX(0, tracks.selectedRow))];
    } catch (const api::Error &error) {
        [self reportQueueError:error.Result()];
    }
}
- (BOOL)queuePositions:(const std::vector<size_t> &)positions action:(mc_playback_track_action)action {
    if (!rows.list || rows.pending || positions.empty() || ![self canQueue]) {
        return NO;
    }
    try {
        if (showingQueue) {
            auto latest = playback->Queue();
            if (!queue || !latest || !queue->SameEntries(*latest)) {
                [self reportQueueError:MC_ERROR_STALE_SNAPSHOT];
                return NO;
            }
        }
        auto selected = rows.list->CopyRows(positions.data(), positions.size());
        auto result = playback->InsertResult(selected, action);
        [self reportQueueError:result];
        return result == MC_OK;
    } catch (const api::Error &error) {
        [self reportQueueError:error.Result()];
        return NO;
    }
}
- (void)queueSelection:(NSMenuItem *)sender {
    [self queuePositions:[self selectedPositions] action:(mc_playback_track_action)sender.tag];
}
- (void)setRating:(NSInteger)value sourceRow:(size_t)index {
    if (![self canWritePlaylists]) {
        return;
    }
    try {
        auto ref = rows.list->Ref(index);
        if (showingQueue) {
            auto state = ref.GetLibrary().GetStatus();
            if (state.state != MC_LIBRARY_CONNECTED || !(state.capabilities & MC_LIBRARY_CAPABILITY_WRITE)) {
                [self presentError:@"The track’s library is unavailable or read-only."];
                return;
            }
        }
        ref.SetRating(*core, value, [self](mc_result r, std::string_view) {
            if (closing) {
                return;
            }
            if (r == MC_OK) {
                [rows reloadMetadata];
            }
            [self report:r];
        });
    } catch (const api::Error &error) {
        [self report:error.Result()];
    }
}
- (void)clickRating:(NSInteger)slot row:(NSInteger)row {
    if (!rows.list || rows.pending || row < 0 || size_t(row) >= rows.count) {
        return;
    }
    size_t index = [rows sourceRow:row];
    auto track = [self trackRow:row];
    if (track.item && !track.Unavailable()) {
        [self setRating:track.item->Rating().value_or(0) == slot ? 0 : slot sourceRow:index];
    }
}
- (void)rate:(NSMenuItem *)sender {
    if (!rows.list || rows.pending) {
        return;
    }
    for (auto i : [self selectedPositions]) {
        [self setRating:sender.tag sourceRow:i];
    }
}
- (void)writeFinished:(mc_result)r {
    editing = NO;
    if (closing) {
        return;
    }
    if (r == MC_OK) {
        [self refreshSidebar];
        if (playlist) {
            [self refreshTracks];
        }
    } else {
        [self report:r];
    }
}
- (void)removeRows:(id)sender {
    if (!rows.list || editing || rows.pending) {
        return;
    }
    auto positions = [self selectedPositions];
    if (positions.empty()) {
        return;
    }
    if ([self manualPlaylist]) {
        editing = YES;
        library->RemovePlaylistRows(*core, playlist, positions,
                                [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
    } else if (showingQueue && queue) {
        try {
            [self reportQueueError:queueRemoval.Start(*playback, *queue, std::move(positions))];
        } catch (const api::Error &error) {
            queueRemoval = {};
            [self reportQueueError:error.Result()];
        }
    }
}
- (BOOL)accepts:(const api::PlaylistEntry &)target positions:(const std::vector<size_t> &)positions {
    if (target.kind != MC_PLAYLIST_MANUAL || ![self canWritePlaylists] || rows.pending || positions.empty() ||
        !rows.list || editing) {
        return NO;
    }
    for (auto i : positions) {
        try {
            if (i >= rows.count || !rows.list->Id(i)) {
                return NO;
            }
            if (showingQueue) {
                auto origin = rows.list->Ref(i).GetLibrary();
                if (!origin.SameLibrary(*library) || origin.GetStatus().state != MC_LIBRARY_CONNECTED) {
                    return NO;
                }
            }
        } catch (const api::Error &) {
            return NO;
        }
        if (target.sourceId && ![rows sourceRow:i belongsTo:*target.sourceId]) {
            return NO;
        }
    }
    return YES;
}
- (void)append:(const std::vector<size_t> &)positions to:(const api::PlaylistEntry &)target {
    if (![self accepts:target positions:positions]) {
        return;
    }
    try {
        auto selected = rows.list->CopyRows(positions.data(), positions.size());
        library->AppendTracksToPlaylist(
            *core, target.id, selected,
            [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
        editing = YES;
    } catch (const api::Error &error) {
        [self report:error.Result()];
    }
}
- (void)addSelection:(NSMenuItem *)sender {
    for (auto &p : playlists) {
        if (p.id == sender.tag) {
            [self append:[self selectedPositions] to:p];
            break;
        }
    }
}
- (id<NSPasteboardWriting>)tableView:(NSTableView *)table pasteboardWriterForRow:(NSInteger)row {
    if (editing || row < 0 || (table == tracks && (rows.pending || (size_t)row >= rows.count)) ||
        (table == sidebar ? [self playlistIndexAtRow:row] < 0 : (table != tracks &&row == 0))) {
        return nil;
    }
    NSPasteboardItem *payload = [NSPasteboardItem new];
    [payload setString:[NSString stringWithFormat:@"%ld", row] forType:rowsType];
    return payload;
}
- (void)tableView:(NSTableView *)table
     draggingSession:(NSDraggingSession *)session
    willBeginAtPoint:(NSPoint)point
       forRowIndexes:(NSIndexSet *)indexes {
    NSMutableArray *selected = [NSMutableArray array];
    [indexes enumerateIndexesUsingBlock:^(NSUInteger row, BOOL *stop) {
        [selected addObject:@(row)];
    }];
    dragRows = selected;
    draggedPlaylist = 0;
    dragCategory = -1;
    if (table == sidebar) {
        NSInteger index = [self playlistIndexAtRow:indexes.firstIndex];
        if (index < 0) {
            return;
        }
        draggedPlaylist = playlists[index].id;
    } else if (table != tracks) {
        dragCategory = [panes indexOfObjectIdenticalTo:table];
    }
    internalDrag = YES;
}
- (void)tableView:(NSTableView *)table
    draggingSession:(NSDraggingSession *)session
       endedAtPoint:(NSPoint)point
          operation:(NSDragOperation)op {
    self.queueDropTarget = NO;
    internalDrag = NO;
    dragRows = nil;
    draggedPlaylist = 0;
}
- (NSDragOperation)tableView:(NSTableView *)table
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)operation {
    if (!internalDrag || !dragRows.count || editing || row < 0 ||
        (!draggedPlaylist && dragCategory < 0 &&
         (rows.pending || dragRows.lastObject.unsignedIntegerValue >= rows.count)) ||
        ![info.draggingPasteboard availableTypeFromArray:@[ rowsType ]]) {
        self.queueDropTarget = NO;
        return NSDragOperationNone;
    }
    self.queueDropTarget =
        table == sidebar && row == carbon::queueRow && (draggedPlaylist || !showingQueue) && [self canQueue];
    if (self.queueDropTarget) {
        [table setDropRow:row dropOperation:NSTableViewDropOn];
        return NSDragOperationCopy;
    }
    if (draggedPlaylist) {
        return NSDragOperationNone;
    }
    if (table == sidebar) {
        NSInteger i = [self playlistIndexAtRow:row];
        if (i < 0 || i >= (NSInteger)playlists.size()) {
            return NSDragOperationNone;
        }
        const auto &target = playlists[i];
        if (target.kind != MC_PLAYLIST_MANUAL || ![self canWritePlaylists]) {
            return NSDragOperationNone;
        }
        if (dragCategory >= 0) {
            if (target.sourceId && target.sourceId != source) {
                return NSDragOperationNone;
            }
        } else {
            std::vector<size_t> positions;
            for (NSNumber *n in dragRows) {
                positions.push_back([rows sourceRow:n.integerValue]);
            }
            if (![self accepts:target positions:positions]) {
                return NSDragOperationNone;
            }
        }
        [table setDropRow:row dropOperation:NSTableViewDropOn];
        return NSDragOperationCopy;
    }
    if (table == tracks && dragCategory < 0 && (size_t)row <= rows.count && !manualSort && !rows.sorting &&
        ([self manualPlaylist] ||
         (showingQueue && queue && !queueRemoval.Pending() && (!playbackRemote || dragRows.count == 1)))) {
        [table setDropRow:row dropOperation:NSTableViewDropAbove];
        return NSDragOperationMove;
    }
    return NSDragOperationNone;
}
- (BOOL)moveQueueRows:(const std::vector<size_t> &)positions before:(size_t)row {
    /* pack each side toward the drop gap. moving the nearest rows first
    leaves every remaining source index unchanged, including duplicates. */
    size_t left = std::lower_bound(positions.begin(), positions.end(), row) - positions.begin();
    size_t start = row - left;
    try {
        auto current = playback->Queue();
        if (!current || !current->SameEntries(*queue)) {
            [self reportQueueError:MC_ERROR_STALE_SNAPSHOT];
            return NO;
        }
        for (size_t n = 0; n < positions.size(); ++n) {
            size_t i = n < left ? left - n - 1 : n;
            if (positions[i] == start + i) {
                continue;
            }
            auto result = playback->Move(*current, positions[i], start + i);
            if (result != MC_OK) {
                [self reportQueueError:result];
                return NO;
            }
            /* only local queues publish a revision before Move returns. */
            if (n + 1 < positions.size()) {
                current = playback->Queue();
                if (!current || current->Size() != queue->Size()) {
                    [self reportQueueError:MC_ERROR_STALE_SNAPSHOT];
                    return NO;
                }
            }
        }
        if (!playbackRemote) {
            [self refreshQueue];
            [tracks selectRowIndexes:[NSIndexSet
                                         indexSetWithIndexesInRange:NSMakeRange(start, positions.size())]
                byExtendingSelection:NO];
        }
        return YES;
    } catch (const api::Error &error) {
        [self reportQueueError:error.Result()];
        return NO;
    }
}
- (BOOL)tableView:(NSTableView *)table
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)operation {
    if ([self tableView:table validateDrop:info proposedRow:row
            proposedDropOperation:operation] == NSDragOperationNone) {
        return NO;
    }
    bool toQueue = table == sidebar && row == carbon::queueRow;
    if (draggedPlaylist) {
        return [self enqueuePlaylist:draggedPlaylist];
    }
    if (table == sidebar && dragCategory >= 0) {
        auto dest = toQueue ? 0 : playlists[[self playlistIndexAtRow:row]].id;
        auto ticket = libraryGeneration;
        auto &c = categoryStates[dragCategory];
        api::TrackSearch query;
        auto filter = [self filterExcept:dragCategory];
        if (!filter || filter->selections.size() + dragRows.count > MC_LIBRARY_FILTER_MAX_SELECTIONS) {
            [self presentError:@"Could not add those tracks. Try a more specific category filter."];
            return NO;
        }
        query.filter = std::move(*filter);
        query.order = order;
        for (NSNumber *n in dragRows) {
            size_t j = n.unsignedIntegerValue - 1;
            auto page = c.pages.find(j / categoryPageSize * categoryPageSize);
            if (page == c.pages.end() || j % categoryPageSize >= page->second.entries.size()) {
                [self presentError:@"The category changed. Select it again."];
                return NO;
            }
            query.filter.selections.push_back({c.field, page->second.entries[j % categoryPageSize].key});
        }
        if (toQueue) {
            try {
                library->OpenTrackSearch(*core, query, [self queueCompletion]);
                return YES;
            } catch (const api::Error &error) {
                [self report:error.Result()];
                return NO;
            }
        }
        editing = YES;
        library->OpenTrackSearch(
            *core, query, [self, ticket, dest](mc_result r, api::TrackList found, std::string_view) {
                if (![self isCurrentLibrary:ticket]) {
                    editing = NO;
                    return;
                }
                if (r != MC_OK || ![self canWritePlaylists] ||
                    std::none_of(playlists.begin(), playlists.end(), [dest](const auto &entry) {
                        return entry.id == dest && entry.kind == MC_PLAYLIST_MANUAL;
                    })) {
                    [self writeFinished:r];
                    return;
                }
                library->AppendTracksToPlaylist(
                    *core, dest, found,
                    [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
            });
    } else {
        std::vector<size_t> positions;
        for (NSNumber *n in dragRows) {
            positions.push_back([rows sourceRow:n.integerValue]);
        }
        if (toQueue) {
            return [self queuePositions:positions action:MC_PLAYBACK_TRACK_APPEND];
        }
        if (table == sidebar) {
            [self append:positions to:playlists[[self playlistIndexAtRow:row]]];
        } else if ([self manualPlaylist]) {
            selectionIds.clear();
            for (auto i : positions) {
                selectionIds.push_back(rows.list->PlaylistTrackId(i));
            }
            editing = YES;
            library->MovePlaylistRows(
                *core, playlist, positions, (size_t)row < rows.count ? [rows sourceRow:row] : row,
                [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
        } else if (queue) {
            return [self moveQueueRows:positions before:row];
        }
    }
    return YES;
}
@end

@implementation Browser (Floating)
- (void)floatPane:(NSString *)part at:(NSPoint)point {
    if (floating[part]) {
        return;
    }
    NSView *view;
    if ([part isEqual:@"sources"]) {
        view = sideView;
    } else if ([part isEqual:@"player"]) {
        view = transport;
    } else {
        view = panes[[[part substringFromIndex:8] integerValue]].enclosingScrollView;
    }
    NSView *parent = view.superview;
    NSView *slot = [[NSView alloc] initWithFrame:view.frame];
    NSSize size = view.frame.size;
    if ([parent isKindOfClass:NSStackView.class]) {
        NSStackView *stack = (NSStackView *)parent;
        NSUInteger index = [stack.arrangedSubviews indexOfObject:view];
        [view removeFromSuperview];
        [stack insertArrangedSubview:slot atIndex:index];
        [slot.heightAnchor constraintEqualToConstant:0].active = YES;
    } else {
        NSSplitView *split = (NSSplitView *)parent;
        NSUInteger index = [split.arrangedSubviews indexOfObject:view];
        [view removeFromSuperview];
        [split insertArrangedSubview:slot atIndex:index];
        slot.hidden = YES;
    }
    homeSlots[part] = slot;
    NSPanel *panel = [[NSPanel alloc]
        initWithContentRect:NSMakeRect(0, 0, std::max(floatingMinWidth, size.width),
                                       std::max(floatingMinHeight, size.height))
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    floating[part] = panel;
    panel.title = [part isEqual:@"player"] ? @"Playback"
                  : [part isEqual:@"sources"]
                      ? @"Sources"
                      : ((NSTableView *)[(NSScrollView *)view documentView]).tableColumns.firstObject.title;
    panel.contentView = view;
    if (view == sideView) {
        [self layoutSearch];
    }
    [panel setFrameTopLeftPoint:point];
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(floatingClosed:)
                                               name:NSWindowWillCloseNotification
                                             object:panel];
    ShowWindow(panel);
}
- (void)floatingClosed:(NSNotification *)note {
    NSString *key = [floating allKeysForObject:note.object].firstObject;
    if (key) {
        [self returnPane:key];
    }
}
- (void)returnPane:(NSString *)part {
    NSPanel *panel = floating[part];
    if (!panel) {
        return;
    }
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:panel];
    NSView *view = panel.contentView, *slot = homeSlots[part], *parent = slot.superview;
    [panel orderOut:nil];
    panel.contentView = nil;
    if ([parent isKindOfClass:NSStackView.class]) {
        NSStackView *stack = (NSStackView *)parent;
        NSUInteger index = [stack.arrangedSubviews indexOfObject:slot];
        [slot removeFromSuperview];
        [stack insertArrangedSubview:view atIndex:index];
        [view.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
    } else {
        NSSplitView *split = (NSSplitView *)parent;
        NSUInteger index = [split.arrangedSubviews indexOfObject:slot];
        [slot removeFromSuperview];
        [split insertArrangedSubview:view atIndex:index];
        [split adjustSubviews];
    }
    if (view == sideView) {
        [self layoutSearch];
    }
    [homeSlots removeObjectForKey:part];
    [floating removeObjectForKey:part];
}
@end
