#import "Browser.h"

static NSPasteboardType const rowsType = @"io.musikcube.carbon.rows";
static NSPasteboardType const layoutType = @"io.musikcube.carbon.layout";

@interface Browser (Floating)
- (void)floatPane:(NSString *)part at:(NSPoint)point;
- (void)returnPane:(NSString *)part;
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
        if (pt.x < NSWidth(self.bounds) / 3) {
            return 0;
        }
        if (pt.x > NSWidth(self.bounds) * 2 / 3) {
            return 1;
        }
    } else if ([_part isEqual:@"player"]) {
        if (pt.y > NSHeight(self.bounds) * 2 / 3) {
            return 0;
        }
        if (pt.y < NSHeight(self.bounds) / 3) {
            return 1;
        }
    } else {
        for (NSUInteger i = 0; i < _app->panes.count; ++i) {
            NSTableView *table = _app->panes[i];
            NSView *view = table.enclosingScrollView;
            if (NSPointInRect(pt, [self convertRect:view.bounds fromView:view])) {
                return i;
            }
        }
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
    NSUInteger i = [_app->panes indexOfObjectIdenticalTo:self.tableView];
    if (i == NSNotFound) {
        return;
    }
    NSString *title = [NSString stringWithFormat:@"%@ (%zu visible)", @[ @"Genres", @"Artists", @"Albums" ][i],
                                                 _app->categoryStates[i].count];
    NSDictionary *attrs = @{
        NSForegroundColorAttributeName : ThemeColor(@"headingText"),
        NSFontAttributeName : [NSFont boldSystemFontOfSize:11]
    };
    [@"⌄" drawAtPoint:NSMakePoint(NSWidth(self.bounds) - 16, 0) withAttributes:attrs];
    [title drawAtPoint:NSMakePoint(6, (NSHeight(self.bounds) - [title sizeWithAttributes:attrs].height) / 2)
        withAttributes:attrs];
}
- (void)mouseDown:(NSEvent *)event {
    NSEvent *next = [self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp];
    if (next.type != NSEventTypeLeftMouseDragged) {
        NSUInteger i = [_app->panes indexOfObjectIdenticalTo:self.tableView];
        if (self.tableView && i != NSNotFound) {
            NSAlert *dialog = [NSAlert new];
            dialog.messageText =
                [NSString stringWithFormat:@"Filter %@", self.tableView.tableColumns.firstObject.title];
            NSTextField *field = [NSTextField textFieldWithString:Text(_app->categoryStates[i].nameFilter)];
            field.frame = NSMakeRect(0, 0, 240, 24);
            dialog.accessoryView = field;
            [dialog addButtonWithTitle:@"Apply"];
            [dialog addButtonWithTitle:@"Cancel"];
            [dialog beginSheetModalForWindow:self.window
                           completionHandler:^(NSModalResponse result) {
                               if (result == NSAlertFirstButtonReturn) {
                                   _app->categoryStates[i].nameFilter = field.stringValue.UTF8String;
                                   [_app resetCategory:i];
                               }
                           }];
        }
        return;
    }
    LayoutGuide *guide = [[LayoutGuide alloc] initWithFrame:_app->root.bounds];
    guide.app = _app;
    guide.part = _part;
    guide.wantsLayer = YES;
    guide.layer.borderColor = NSColor.controlAccentColor.CGColor;
    [guide registerForDraggedTypes:@[ layoutType ]];
    [_app->root addSubview:guide positioned:NSWindowAbove relativeTo:nil];
    self.guide = guide;
    NSPasteboardItem *payload = [NSPasteboardItem new];
    [payload setString:_part forType:layoutType];
    NSDraggingItem *drag = [[NSDraggingItem alloc] initWithPasteboardWriter:payload];
    NSImage *icon = [NSImage imageWithSystemSymbolName:@"rectangle.split.3x1"
                              accessibilityDescription:@"Move pane"];
    [drag setDraggingFrame:NSMakeRect([self convertPoint:event.locationInWindow fromView:nil].x, 0, 32, 22)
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
    if (op == NSDragOperationNone && !NSPointInRect(p, _app->window.frame) &&
        !(NSApp.currentEvent.type == NSEventTypeKeyDown && NSApp.currentEvent.keyCode == 53)) {
        [_app floatPane:_part at:p];
    }
}
@end

static void menuEntry(NSMenu *m, NSString *title, Browser *app, SEL action, NSInteger tag = 0) {
    NSMenuItem *i = [m addItemWithTitle:title action:action keyEquivalent:@""];
    i.tag = tag;
    i.target = app;
}
@implementation Browser (Drag)
- (void)configureDragging {
    floating = [NSMutableDictionary dictionary];
    homeSlots = [NSMutableDictionary dictionary];
    int index = 0;
    for (NSTableView *table in [@[ sidebar ] arrayByAddingObjectsFromArray:panes]) {
        LayoutHandle *header = [[LayoutHandle alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(table.frame), 19)];
        header.app = self;
        header.part = index ? [NSString stringWithFormat:@"category%d", index - 1] : @"sources";
        if (index) {
            table.headerView = header;
        } else {
            table.headerView = nil;
            header.frame = NSMakeRect(0, 0, NSWidth(table.bounds), table.rowHeight);
            header.autoresizingMask = NSViewWidthSizable;
            [table addSubview:header];
        }
        ++index;
    }
    LayoutHandle *grip = [[LayoutHandle alloc] initWithFrame:NSMakeRect(0, 0, 14, 32)];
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
    NSArray *saved = [prefs arrayForKey:@"CategoryOrder"];
    if (saved.count == 3 && [NSSet setWithArray:saved].count == 3) {
        for (NSNumber *n in saved) {
            if (n.unsignedIntegerValue >= 3) {
                return;
            }
        }
        for (NSNumber *n in saved) {
            NSView *view = panes[n.unsignedIntegerValue].enclosingScrollView;
            [view removeFromSuperview];
            [categories addArrangedSubview:view];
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
            [horizontal setPosition:index ? NSWidth(horizontal.bounds) - width : width ofDividerAtIndex:0];
        }
        [NSUserDefaults.standardUserDefaults setInteger:index forKey:@"SourcesPosition"];
    } else if ([part isEqual:@"player"]) {
        [root removeArrangedSubview:transport];
        [transport removeFromSuperview];
        [root insertArrangedSubview:transport atIndex:index ? root.arrangedSubviews.count : 1];
        [transport.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    } else {
        NSInteger from = [[part substringFromIndex:8] integerValue];
        if (from == index) {
            return;
        }
        NSMutableArray *orderViews = [categories.arrangedSubviews mutableCopy];
        NSView *a = panes[from].enclosingScrollView, *b = panes[index].enclosingScrollView;
        [orderViews exchangeObjectAtIndex:[orderViews indexOfObject:a]
                        withObjectAtIndex:[orderViews indexOfObject:b]];
        NSMutableArray *orderIds = [NSMutableArray array];
        for (NSScrollView *view in orderViews) {
            [orderIds addObject:@([panes indexOfObject:view.documentView])];
            [view removeFromSuperview];
            [categories addArrangedSubview:view];
        }
        [NSUserDefaults.standardUserDefaults setObject:orderIds forKey:@"CategoryOrder"];
    }
}
- (std::vector<size_t>)selectedPositions {
    std::vector<size_t> positions;
    for (NSUInteger i = tracks.selectedRowIndexes.firstIndex; i != NSNotFound;
         i = [tracks.selectedRowIndexes indexGreaterThanIndex:i]) {
        positions.push_back([self sourceRow:i]);
    }
    return positions;
}
- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    NSTableView *table = menu == trackMenu ? tracks : sidebar;
    if (table.clickedRow >= 0 && ![table isRowSelected:table.clickedRow]) {
        [table selectRowIndexes:[NSIndexSet indexSetWithIndex:table.clickedRow] byExtendingSelection:NO];
    }
    if (menu != trackMenu) {
        menuEntry(menu, @"New Playlist…", self, @selector(editPlaylist:));
        if (playlist) {
            menuEntry(menu, @"Rename Playlist…", self, @selector(editPlaylist:), 1);
            menuEntry(menu, @"Delete Playlist…", self, @selector(editPlaylist:), 2);
        }
        return;
    }
    menuEntry(menu, @"Play", self, @selector(playSelection:));
    menuEntry(menu, @"Play Next", self, @selector(queueSelection:), MC_PLAYBACK_TRACK_PLAY_NEXT);
    menuEntry(menu, @"Add to Queue", self, @selector(queueSelection:), MC_PLAYBACK_TRACK_APPEND);
    auto entry = [menu addItemWithTitle:@"Add to Playlist" action:nil keyEquivalent:@""];
    entry.submenu = [NSMenu new];
    for (auto &p : playlists) {
        if (p.sourceId && p.sourceId != source) {
            continue;
        }
        menuEntry(entry.submenu, Text(p.name), self, @selector(addSelection:), p.id);
    }
    auto rating = [menu addItemWithTitle:@"Rating" action:nil keyEquivalent:@""];
    rating.submenu = [NSMenu new];
    for (int i = 0; i <= 5; ++i) {
        menuEntry(rating.submenu,
                  i ? [@"" stringByPaddingToLength:i withString:@"★" startingAtIndex:0] : @"Unrated", self,
                  @selector(rate:), i);
    }
    if (playlist || showingQueue) {
        menuEntry(menu, @"Remove Selected Rows", self, @selector(removeRows:));
    }
}
- (void)playSelection:(id)sender {
    if (resultPending || !rows || !rows->Result().Size()) {
        return;
    }
    NSInteger i = [self sourceRow:MAX(0, tracks.selectedRow)];
    if (showingQueue && queue) {
        [self report:playback->PlayQueueEntry(*queue, i)];
        return;
    }
    /* only an explicit local play should take the transport away from a server. */
    if (![self browsingRemote] && playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE) {
        auto result = core->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
        if (result != MC_OK) {
            [self report:result];
            return;
        }
    }
    if (reverse && !playlist) {
        std::vector<int64_t> ids;
        for (size_t j = rows->Result().Size(); j > 0; --j) {
            ids.push_back(rows->Result().Id(j - 1));
        }
        auto sorted = library->MakeTrackList(ids.data(), ids.size());
        [self report:playback->Play(sorted, MAX(0, tracks.selectedRow))];
    } else {
        [self report:playback->Play(rows->Result(), i)];
    }
}
- (void)queueSelection:(NSMenuItem *)sender {
    if (!rows || resultPending) {
        return;
    }
    auto positions = [self selectedPositions];
    if (sender.tag == MC_PLAYBACK_TRACK_PLAY_NEXT) {
        std::reverse(positions.begin(), positions.end());
    }
    for (auto i : positions) {
        auto r = playback->UseTrack(rows->Result().Ref(i), (mc_playback_track_action)sender.tag);
        if (r != MC_OK) {
            [self report:r];
            break;
        }
    }
}
- (void)setRating:(NSInteger)value sourceRow:(size_t)index {
    rows->Result().Ref(index).SetRating(*core, value, [self](mc_result r, std::string_view) {
        if (closing) {
            return;
        }
        if (rows && r == MC_OK) {
            rows->Clear();
            if (sortedWindow) {
                sortedWindow->Clear();
            }
            [self updateViewport];
        }
        [self report:r];
    });
}
- (void)clickRating:(NSInteger)slot row:(NSInteger)row {
    if (!rows || resultPending || row < 0 || size_t(row) >= rows->Result().Size()) {
        return;
    }
    size_t index = [self sourceRow:row];
    auto track = sortedWindow ? sortedWindow->CachedTrack(row) : rows->CachedTrack(index);
    if (track) {
        [self setRating:track->Rating().value_or(0) == slot ? 0 : slot sourceRow:index];
    }
}
- (void)rate:(NSMenuItem *)sender {
    if (!rows || resultPending) {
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
    if (!rows || editing || resultPending) {
        return;
    }
    auto positions = [self selectedPositions];
    if (positions.empty()) {
        return;
    }
    if (playlist) {
        editing = YES;
        library->RemovePlaylistRows(*core, playlist, positions,
                                [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
    } else if (showingQueue && queue) {
        std::sort(positions.rbegin(), positions.rend());
        for (auto i : positions) {
            auto latest = playback->Queue();
            if (!latest || i >= latest->Size()) {
                break;
            }
            auto r = playback->Remove(*latest, i);
            if (r != MC_OK) {
                [self report:r];
                break;
            }
        }
    }
}
- (BOOL)accepts:(const api::PlaylistEntry &)target positions:(const std::vector<size_t> &)positions {
    if (resultPending || positions.empty() || !rows || editing) {
        return NO;
    }
    for (auto i : positions) {
        if (i >= rows->Result().Size()) {
            return NO;
        }
        if (target.sourceId) {
            auto track = rows->CachedTrack(i);
            if (!track || track->Value(MC_TRACK_FIELD_SOURCE_ID) != std::to_string(*target.sourceId)) {
                return NO;
            }
        }
    }
    return YES;
}
- (void)append:(const std::vector<size_t> &)positions to:(const api::PlaylistEntry &)target {
    if (![self accepts:target positions:positions]) {
        return;
    }
    std::vector<int64_t> ids;
    for (auto i : positions) {
        ids.push_back(rows->Result().Id(i));
    }
    auto origin = rows->Result().Ref(positions.front()).Origin();
    auto selected = origin.MakeTrackList(ids.data(), ids.size());
    editing = YES;
    library->AppendTracksToPlaylist(*core, target.id, selected,
                                [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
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
    if (resultPending || editing || table == sidebar || (table != tracks && row == 0)) {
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
    internalDrag = YES;
    dragGeneration = generation;
    dragCategory = table == tracks ? -1 : (NSInteger)[panes indexOfObjectIdenticalTo:table];
}
- (void)tableView:(NSTableView *)table
    draggingSession:(NSDraggingSession *)session
       endedAtPoint:(NSPoint)point
          operation:(NSDragOperation)op {
    internalDrag = NO;
    dragRows = nil;
}
- (NSDragOperation)tableView:(NSTableView *)table
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)operation {
    if (resultPending || !internalDrag || dragGeneration != generation || editing ||
        ![info.draggingPasteboard availableTypeFromArray:@[ rowsType ]]) {
        return NSDragOperationNone;
    }
    if (table == sidebar) {
        NSInteger i = [self playlistIndexAtRow:row];
        if (i < 0 || i >= (NSInteger)playlists.size()) {
            return NSDragOperationNone;
        }
        const auto &target = playlists[i];
        if (dragCategory >= 0) {
            if (target.sourceId && target.sourceId != source) {
                return NSDragOperationNone;
            }
        } else {
            std::vector<size_t> positions;
            for (NSNumber *n in dragRows) {
                positions.push_back([self sourceRow:n.integerValue]);
            }
            if (![self accepts:target positions:positions]) {
                return NSDragOperationNone;
            }
        }
        [table setDropRow:row dropOperation:NSTableViewDropOn];
        return NSDragOperationCopy;
    }
    if (table == tracks && dragCategory < 0 && (playlist || (showingQueue && dragRows.count == 1))) {
        [table setDropRow:row dropOperation:NSTableViewDropAbove];
        return NSDragOperationMove;
    }
    return NSDragOperationNone;
}
- (BOOL)tableView:(NSTableView *)table
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)operation {
    if ([self tableView:table validateDrop:info proposedRow:row
            proposedDropOperation:operation] == NSDragOperationNone) {
        return NO;
    }
    if (table == sidebar && dragCategory >= 0) {
        auto dest = playlists[[self playlistIndexAtRow:row]].id;
        auto ticket = libraryGeneration;
        auto &c = categoryStates[dragCategory];
        api::TrackSearch query;
        query.filter = [self filterExcept:dragCategory];
        for (NSNumber *n in dragRows) {
            size_t j = n.unsignedIntegerValue - 1;
            auto page = c.pages.find(j / 64 * 64);
            if (page == c.pages.end() || j % 64 >= page->second.entries.size()) {
                return NO;
            }
            query.filter.selections.push_back({c.field, page->second.entries[j % 64].key});
        }
        editing = YES;
        library->OpenTrackSearch(*core, query,
                             [self, ticket, dest](mc_result r, api::TrackList found, std::string_view) {
                                 if (closing || ticket != libraryGeneration || r != MC_OK) {
                                     [self writeFinished:r];
                                     return;
                                 }
                                 library->AppendTracksToPlaylist(*core, dest, found,
                                                             [self](mc_result r, int64_t, std::string_view) {
                                                                 [self writeFinished:r];
                                                             });
                             });
    } else {
        std::vector<size_t> positions;
        for (NSNumber *n in dragRows) {
            positions.push_back([self sourceRow:n.integerValue]);
        }
        if (table == sidebar) {
            [self append:positions to:playlists[[self playlistIndexAtRow:row]]];
        } else if (playlist) {
            selectionIds.clear();
            for (auto i : positions) {
                selectionIds.push_back(rows->Result().PlaylistTrackId(i));
            }
            editing = YES;
            library->MovePlaylistRows(*core, playlist, positions,
                                  (size_t)row < rows->Result().Size() ? [self sourceRow:row] : row,
                                  [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
        } else if (queue) {
            size_t from = positions.front(),
                   to = (size_t)row < rows->Result().Size() ? [self sourceRow:row] : row;
            if (to > from) {
                --to;
            }
            if (from != to) {
                [self report:playback->Move(*queue, from, to)];
            }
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
        initWithContentRect:NSMakeRect(0, 0, std::max(180., size.width), std::max(62., size.height))
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    floating[part] = panel;
    panel.title = [part isEqual:@"player"] ? @"Playback"
                  : [part isEqual:@"sources"]
                      ? @"Sources"
                      : ((NSTableView *)[(NSScrollView *)view documentView]).tableColumns.firstObject.title;
    panel.contentView = view;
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
    [homeSlots removeObjectForKey:part];
    [floating removeObjectForKey:part];
}
@end
