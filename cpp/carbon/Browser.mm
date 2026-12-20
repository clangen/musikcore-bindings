#import "Browser.h"
#import <QuartzCore/CATransaction.h>
#include <mach-o/dyld.h>
#include <filesystem>
#include <charconv>

namespace {
constexpr size_t pageSize = 64;
Browser *host(void *data) { return (__bridge Browser *)data; }
void wake(void *data) {
    Browser *app = host(data);
    dispatch_async(dispatch_get_main_queue(), ^{
        if (app->core && !app->closing) {
            [app report:app->core->Dispatch()];
        }
    });
}

std::filesystem::path runtimePath() {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string exe(size, '\0');
    _NSGetExecutablePath(exe.data(), &size);
    auto dir = std::filesystem::canonical(exe.c_str()).parent_path();
    auto runtime = dir.filename() == "MacOS" ? dir.parent_path() / "Resources/musikcore" : dir / "musikcore";
    return runtime / "plugins";
}
} // namespace

@implementation Browser
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    activity = [NSMutableArray array];
    NSString *appearanceName = [NSUserDefaults.standardUserDefaults stringForKey:@"CarbonAppearance"];
    NSApp.appearance = appearanceName.length ? [NSAppearance appearanceNamed:appearanceName] : nil;
    [self buildMenus];
    [self buildWindow];
    [self configureDragging];
    [window layoutIfNeeded];
    /* restore a usable browser when AppKit saved a collapsed divider. */
    if (NSHeight(categories.frame) < 80) {
        [vertical setPosition:std::max(90., NSHeight(vertical.bounds) / 5.) ofDividerAtIndex:0];
    }
    [window layoutIfNeeded];
    CGFloat available = NSWidth(categories.bounds);
    for (NSScrollView *pane in categories.arrangedSubviews) {
        if (NSWidth(pane.frame) < 90 || NSWidth(pane.frame) > available * 0.55) {
            [categories setPosition:available / 3 ofDividerAtIndex:0];
            [categories setPosition:2 * available / 3 ofDividerAtIndex:1];
            break;
        }
    }

    if (NSApp.activationPolicy == NSApplicationActivationPolicyRegular) {
        [NSApp activateIgnoringOtherApps:YES];
    }
    try {
        categoryStates[0].field = MC_TRACK_FIELD_GENRE;
        categoryStates[1].field = MC_TRACK_FIELD_ARTIST;
        categoryStates[2].field = MC_TRACK_FIELD_ALBUM;
        mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
        auto path = runtimePath().string();
        options.plugin_directory = path.c_str();
        options.flags = MC_CONTEXT_START_LOCAL | MC_CONTEXT_ENABLE_LOGGING;
        options.log_user_data = (__bridge void *)self;
        options.log = [](void *p, mc_log_level level, mc_string_view tag, mc_string_view message) {
            if (level < MC_LOG_WARNING) {
                return;
            }
            Browser *app = host(p);
            NSString *line = [NSString
                stringWithFormat:@"%@ · %@", Text(api::AsStringView(tag)), Text(api::AsStringView(message))];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!app->closing) {
                    [app record:line];
                }
            });
        };
        options.wakeup = wake;
        options.wakeup_user_data = (__bridge void *)self;
        core = std::make_unique<api::Context>(options);
        playback = std::make_unique<api::Playback>(core->GetPlayback());
        indexer = std::make_unique<api::Indexer>(*core);
        void *owner = (__bridge void *)self;
        playbackListener = playback->RegisterListener(
            [owner](const mc_playback_event& notification) {
                [host(owner) updateTransport];
                if (notification.type == MC_PLAYBACK_CHANGED_TRACK) {
                    [host(owner) updateArt];
                }
            });
        queueListener = playback->RegisterQueueListener(
            [owner](const mc_play_queue_event&) {
                if (host(owner)->showingQueue) {
                    [host(owner) refreshQueue];
                }
            });
        indexerListener = indexer->RegisterListener(
            [owner](const mc_indexer_event& notification) {
                Browser *app = host(owner);
                if (app->closing) {
                    return;
                }
                if (notification.type == MC_INDEXER_FINISHED || notification.type == MC_INDEXER_CANCELLED) {
                    [app refreshSidebar];
                    [app refresh];
                } else if (notification.type == MC_INDEXER_STARTED || notification.type == MC_INDEXER_PROGRESS) {
                    app->status.stringValue = [NSString stringWithFormat:@"Indexing · %d tracks", notification.payload.updates];
                }
            });
        playlistListener = core->RegisterPlaylistListener([owner](const mc_playlist_event& notification) {
            Browser *app = host(owner);
            if (app->closing || notification.type > MC_PLAYLIST_DELETED) {
                return;
            }
            [app refreshSidebar];
            const auto playlistId = notification.payload.playlist_id;
            if (app->playlist && (!playlistId || playlistId == app->playlist)) {
                [app refreshTracks];
            }
        });
        [self loadLibrary];
        [self startSpectrum];

        [self updateTransport];
        [self updateArt];
        NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
        if ([prefs boolForKey:@"RemoteLibrarySelected"] && [prefs stringForKey:@"ServerHost"].length) {
            [self connectServer:nil];
        }
    } catch (const std::exception &error) {
        [self presentError:Text(error.what())];
    }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app {
    return YES;
}
- (void)applicationWillTerminate:(NSNotification *)note {
    closing = true;
    /* send the hide to WindowServer before audio teardown blocks the main thread. */
    for (NSWindow *panel in NSApp.windows) {
        if (panel.visible) {
            panel.animationBehavior = NSWindowAnimationBehaviorNone;
            [panel orderOut:nil];
        }
    }
    [CATransaction flush];

    [self cancelPlaylistEdit];
    [spectrumTimer invalidate];
    [clockTimer invalidate];
    [visualizerTimer invalidate];
    if (core) {
        mc_visualizer_set_spectrum_enabled(core->Get(), false);
    }
    ++generation;
    ++libraryGeneration;
    ++connectionGeneration;
    ++artVersion;
    for (auto &category : categoryStates) {
        ++category.generation;
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
    [NSNotificationCenter.defaultCenter removeObserver:self];
    sortedWindow.reset();
    rows.reset();
    queue.reset();
    activeTrack.reset();
    uriPlayer.reset();
    playback.reset();
    playbackListener.UnregisterListener();
    queueListener.UnregisterListener();
    indexerListener.UnregisterListener();
    playlistListener.UnregisterListener();
    equalizerListener.UnregisterListener();
    indexer.reset();
    library.reset();
    remote.reset();
    if (core) {
        core->Shutdown();
    }
    core.reset();
}
- (void)report:(mc_result)result {
    if (result != MC_OK && result != MC_ERROR_CANCELLED && !closing) {
        status.stringValue = Text(api::Error(result).what());
    }
}
- (void)presentError:(NSString *)message {
    status.stringValue = message;
    NSLog(@"musikcube-carbon: %@", message);
}
- (BOOL)browsingRemote {
    return library && library->GetStatus().kind == MC_LIBRARY_REMOTE;
}
- (void)loadLibrary {
    [self cancelPlaylistEdit];
    ++libraryGeneration;
    library = core->GetLibrary();
    showingQueue = false;
    playlist = 0;
    source.reset();

    /* keep the labels visible without letting old IDs act on the new library. */
    for (auto &row : sourcePaneRows) {
        if (row.kind == SourcePaneRow::Source || row.kind == SourcePaneRow::Playlist) {
            row.kind = SourcePaneRow::Pending;
        }
    }
    playlists.clear();
    sources.clear();
    sourcePlaylistAdd.hidden = YES;
    if (sourcePaneRows.empty() || !library) {
        [self reloadSidebar];
    }
    sortedWindow.reset();
    rows.reset();
    queue.reset();
    for (auto &c : categoryStates) {
        c.selection.clear();
    }
    if (!library) {
        ++listVersion;
        [self presentError:@"Library unavailable"];
        return;
    }
    library->ClearScope();
    [self refreshSidebar];
    [self refresh];
}
- (void)refreshSidebar {
    if (!library || closing) {
        return;
    }
    /* the Playlists heading moves when sources arrive. update both lists in one draw. */
    struct SidebarLists {
        std::optional<std::vector<api::SourceEntry>> sources;
        std::optional<std::vector<api::PlaylistEntry>> playlists;
        int remaining = 2;
    };
    auto lists = std::make_shared<SidebarLists>();
    auto finish = [self, lists, ticket = ++listVersion](mc_result result) {
        if (closing || ticket != listVersion) {
            return;
        }
        [self report:result];
        if (--lists->remaining != 0) {
            return;
        }
        if (lists->sources) {
            sources = std::move(*lists->sources);
        }
        if (lists->playlists) {
            playlists = std::move(*lists->playlists);
            if (playlist && std::none_of(playlists.begin(), playlists.end(),
                                         [self](const auto &e) { return e.id == playlist; })) {
                playlist = 0;
                [self refresh];
            }
        }
        [self reloadSidebar];
    };
    try {
        library->ListSources(
            *core, [lists, finish](mc_result r, std::vector<api::SourceEntry> values, std::string_view) {
                if (r == MC_OK) {
                    lists->sources = std::move(values);
                }
                finish(r);
            });
    } catch (const api::Error &error) {
        finish(error.Result());
    }
    try {
        library->ListPlaylists(
            *core, [lists, finish](mc_result r, std::vector<api::PlaylistEntry> values, std::string_view) {
                if (r == MC_OK) {
                    lists->playlists = std::move(values);
                }
                finish(r);
            });
    } catch (const api::Error &error) {
        finish(error.Result());
    }
}
- (NSInteger)playlistIndexAtRow:(NSInteger)row {
    if (row < 0 || (size_t)row >= sourcePaneRows.size() ||
        sourcePaneRows[row].kind != SourcePaneRow::Playlist) {
        return -1;
    }
    return sourcePaneRows[row].index;
}
- (BOOL)tableView:(NSTableView *)table shouldSelectRow:(NSInteger)row {
    if (table != sidebar) {
        return YES;
    }
    auto kind = sourcePaneRows.at(row).kind;
    return kind == SourcePaneRow::AllTracks || kind == SourcePaneRow::Queue || kind == SourcePaneRow::Source ||
           kind == SourcePaneRow::Playlist;
}
- (void)tableView:(NSTableView *)table
    willDisplayCell:(id)cell
     forTableColumn:(NSTableColumn *)column
                row:(NSInteger)row {
    if (table == sidebar) {
        BOOL heading = sourcePaneRows.at(row).kind == SourcePaneRow::Heading;
        [cell setFont:heading ? [NSFont boldSystemFontOfSize:11] : [NSFont systemFontOfSize:12]];
        [cell setTextColor:heading ? NSColor.secondaryLabelColor : NSColor.labelColor];
    }
}
- (void)reloadSidebar {
    NSInteger selected = showingQueue ? 2 : 1;
    using Row = SourcePaneRow;
    sourcePaneRows = {
        {Row::Heading, 0, @"Library"},
        {Row::AllTracks, 0, @"All tracks", @"view-media-track"},
        {Row::Queue, 0, @"Now Playing", @"view-media-queue"},
        {Row::Search},
        {Row::Heading, 1, @"Browse by source"},
    };
    auto addPlaylist = [&](size_t i) {
        if (playlist == playlists[i].id) {
            selected = sourcePaneRows.size();
        }
        sourcePaneRows.push_back({Row::Playlist, i, Text(playlists[i].name), @"view-media-playlist",
                                  playlists[i].sourceId.has_value()});
    };
    for (size_t i = 0; i < sources.size(); ++i) {
        bool active = source == sources[i].id;
        if (active && !playlist && !showingQueue) {
            selected = sourcePaneRows.size();
        }
        NSString *title = Text(sources[i].label);
        sourcePaneRows.push_back(
            {Row::Source, i, title, [title containsString:@"CD"] ? @"media-optical-audio" : @"folder"});
        if (active) {
            for (size_t j = 0; j < playlists.size(); ++j) {
                if (playlists[j].sourceId == source) {
                    addPlaylist(j);
                }
            }
        }
    }
    if (playlistEditor && !playlistEditor.tag && editorSource) {
        auto owner = std::find_if(sourcePaneRows.begin(), sourcePaneRows.end(), [&](const Row &r) {
            return r.kind == Row::Source && sources[r.index].id == editorSource;
        });
        if (owner != sourcePaneRows.end()) {
            auto end = std::find_if(std::next(owner), sourcePaneRows.end(),
                                    [](const Row &r) { return r.kind != Row::Playlist; });
            if (static_cast<size_t>(end - sourcePaneRows.begin()) <= selected) {
                ++selected;
            }
            sourcePaneRows.insert(end, {Row::Draft});
        }
    }
    sourcePaneRows.push_back({Row::Heading, 2, @"Playlists"});
    for (size_t j = 0; j < playlists.size(); ++j) {
        if (!playlists[j].sourceId) {
            addPlaylist(j);
        }
    }
    if (playlistEditor && !playlistEditor.tag && !editorSource) {
        sourcePaneRows.push_back({Row::Draft});
    }
    suppress = true;
    [sidebar reloadData];
    NSRect searchRow = [sidebar rectOfRow:3];
    search.frame = NSMakeRect(4, floor(NSMidY(searchRow) - 10), std::max(0., NSWidth(searchRow) - 8), 20);
    sourcePlaylistAdd.hidden = YES;
    for (size_t row = 0; row < sourcePaneRows.size(); ++row) {
        const auto &entry = sourcePaneRows[row];
        if (playlistEditor && (entry.kind == Row::Draft || (entry.kind == Row::Playlist &&
                                                            playlists[entry.index].id == playlistEditor.tag))) {
            playlistEditor.frame = NSInsetRect([sidebar rectOfRow:row], 4, 2);
            [sidebar scrollRowToVisible:row];
        }
        NSButton *button = nil;
        if (entry.kind == Row::Heading && entry.index == 2) {
            button = globalPlaylistAdd;
        }
        if (entry.kind == Row::Source && source == sources[entry.index].id) {
            button = sourcePlaylistAdd;
        }
        if (button) {
            NSRect rect = [sidebar rectOfRow:row];
            button.frame = NSMakeRect(NSMaxX(rect) - 24, NSMinY(rect), 22, NSHeight(rect));
            button.hidden = NO;
        }
    }
    [sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:selected] byExtendingSelection:NO];
    suppress = false;
}
- (api::LibraryFilter)filterExcept:(NSInteger)excluded {
    api::LibraryFilter result;
    result.trackFilter = filterText;
    for (NSInteger i = 0; i < 3; ++i) {
        if (i != excluded) {
            for (auto key : categoryStates[i].selection) {
                result.selections.push_back({categoryStates[i].field, key});
            }
        }
    }
    return result;
}
- (void)resetCategory:(NSUInteger)i {
    auto &c = categoryStates[i];
    ++c.generation;
    for (auto [offset, request] : c.pending) {
        core->Cancel(request);
    }
    c.pending.clear();
    c.pages.clear();
    c.count = 0;
    [self loadCategory:i offset:0];
}
- (void)loadCategory:(NSUInteger)i offset:(size_t)offset {
    auto &c = categoryStates[i];
    if (c.pending.count(offset) || c.pages.count(offset) || !library || closing) {
        return;
    }
    api::RelatedCategoriesQuery query;
    query.field = c.field;
    query.filter = [self filterExcept:i];
    query.nameFilter = c.nameFilter;
    query.offset = offset;
    query.limit = pageSize;
    // Discard obsolete requests when a fast scroll jumps to a different set of pages.
    for (auto it = c.pending.begin(); it != c.pending.end();) {
        if (it->first + 4 * pageSize < offset || it->first > offset + 4 * pageSize) {
            core->Cancel(it->second);
            it = c.pending.erase(it);
        } else {
            ++it;
        }
    }
    auto version = c.generation;
    auto request = std::make_shared<mc_request_id>(0);
    *request = library->GetRelatedCategories(*core, query,
        [self, i, version, offset, request](mc_result r, api::CategoryPage page, std::string_view) {
            auto &state = categoryStates[i];
            if (closing || version != state.generation) {
                return;
            }
            auto pending = state.pending.find(offset);
            if (pending == state.pending.end() || pending->second != *request) {
                return;
            }
            state.pending.erase(pending);
            if (r != MC_OK) {
                [self report:r];
                return;
            }
            state.count = page.total;
            state.pages[offset] = std::move(page);
            auto *table = panes[i];
            table.headerView.needsDisplay = YES;
            NSRange visible = [table rowsInRect:table.visibleRect];
            for (auto it = state.pages.begin(); it != state.pages.end();) {
                if (it->first + 2 * pageSize < visible.location || it->first > NSMaxRange(visible) + pageSize) {
                    it = state.pages.erase(it);
                } else {
                    ++it;
                }
            }
            suppress = true;
            [table noteNumberOfRowsChanged];
            NSRange redraw =
                NSIntersectionRange(NSMakeRange(offset + 1, pageSize), NSMakeRange(0, state.count + 1));
            if (redraw.length) {
                [table reloadDataForRowIndexes:[NSIndexSet indexSetWithIndexesInRange:redraw]
                                 columnIndexes:[NSIndexSet indexSetWithIndex:0]];
            }
            NSMutableIndexSet *selected = [NSMutableIndexSet indexSet];
            if (state.selection.empty()) {
                [selected addIndex:0];
            }
            for (auto &[start, loaded] : state.pages) {
                for (size_t j = 0; j < loaded.entries.size(); ++j) {
                    if (state.selection.count(loaded.entries[j].key)) {
                        [selected addIndex:start + j + 1];
                    }
                }
            }
            [table selectRowIndexes:selected byExtendingSelection:NO];
            suppress = false;
        });
    c.pending.emplace(offset, *request);
}
- (void)refresh {
    if (!core || !library || closing) {
        return;
    }
    filterText = search.stringValue.UTF8String;
    categoryMinimum.active = !(showingQueue || playlist);
    categories.hidden = showingQueue || playlist;
    libraryChoice.selectedSegment = [self browsingRemote] ? 1 : 0;
    search.enabled = !categories.hidden;
    if (!categories.hidden) {
        for (NSUInteger i = 0; i < 3; ++i) {
            [self resetCategory:i];
        }
    }
    [self refreshTracks];
}
- (void)refreshTracks {
    if (!library || closing) {
        return;
    }
    if (searchRequest) {
        core->Cancel(std::exchange(searchRequest, 0));
    }
    if (showingQueue) {
        [self refreshQueue];
        return;
    }
    resultPending = YES;
    auto ticket = ++generation;
    auto ready = [self, ticket](mc_result r, api::TrackList found, std::string_view) {
        if (closing || ticket != generation) {
            return;
        }
        searchRequest = 0;
        if (r == MC_OK) {
            [self install:std::move(found)];
        } else {
            [self report:r];
        }
    };
    if (playlist) {
        searchRequest = library->OpenPlaylist(*core, playlist, std::move(ready));
    } else {
        api::TrackSearch q;
        q.filter = [self filterExcept:-1];
        q.order = order;
        searchRequest = library->OpenTrackSearch(*core, q, std::move(ready));
    }
}
- (void)refreshQueue {
    if (!playback || closing) {
        return;
    }
    auto next = playback->Queue();
    if (queue && next && rows && next->SameEntries(*queue)) {
        queue = std::move(next);
        [tracks setNeedsDisplay:YES];
        return;
    }
    ++generation;
    queue = std::move(next);
    [self install:queue ? queue->Tracks() : api::TrackList{}];
}
- (void)install:(api::TrackList)found {
    resultPending = NO;
    ++summaryGeneration;
    ++sortGeneration;
    internalDrag = NO;
    if (summaryRequest) {
        core->Cancel(std::exchange(summaryRequest, 0));
    }
    if (sortRequest) {
        core->Cancel(std::exchange(sortRequest, 0));
    }
    displayOrder.clear();
    sortedWindow.reset();
    rows.reset();
    std::vector<std::string> fields = {MC_TRACK_FIELD_TITLE,     MC_TRACK_FIELD_ARTIST,   MC_TRACK_FIELD_ALBUM,
                                       MC_TRACK_FIELD_GENRE,     MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING,
                                       MC_TRACK_FIELD_SOURCE_ID, MC_TRACK_FIELD_TRACK};
    if (found) {
        rows = std::make_unique<api::TrackListWindow>(
            *core, std::move(found), fields, [self](size_t offset, size_t count, mc_result r) {
                if (closing) {
                    return;
                }
                if (r != MC_OK) {
                    [self report:r];
                    return;
                }
                if (count && rows && rows->IntersectsViewport(offset, count)) {
                    [tracks setNeedsDisplay:YES];
                }
            });
    }
    [tracks deselectAll:nil];
    [tracks reloadData];
    [self updateViewport];
    status.stringValue = [NSString stringWithFormat:@"%zu tracks", rows ? rows->Result().Size() : 0];
    [self summaryFrom:0 seconds:0 bytes:0];
    if (!manualColumn.empty() && (playlist || showingQueue)) {
        [self sortManual];
    } else {
        [self restoreSelection];
    }
}
- (BOOL)isPlayingRow:(NSInteger)row inTable:(NSTableView *)table {
    if (!activeTrack || row < 0) {
        return NO;
    }
    if (table == tracks) {
        if (!rows || size_t(row) >= rows->Result().Size()) {
            return NO;
        }
        size_t index = [self sourceRow:row];
        if (showingQueue) {
            return queue && index == queue->CurrentIndex();
        }
        return activeTrack->Id() && rows->Result().Id(index) == activeTrack->Id();
    }

    NSUInteger pane = [panes indexOfObjectIdenticalTo:table];
    if (!row || pane >= categoryStates.size()) {
        return NO;
    }
    const auto &category = categoryStates[pane];
    const auto name = activeTrack->Value(category.field);
    size_t index = row - 1;
    auto page = category.pages.find(index / pageSize * pageSize);
    return !name.empty() && page != category.pages.end() && index % pageSize < page->second.entries.size() &&
           page->second.entries[index % pageSize].value == name;
}

- (NSInteger)sourceRow:(NSInteger)row {
    if (row >= 0 && (size_t)row < displayOrder.size()) {
        return displayOrder[row];
    }
    return reverse && !showingQueue && !playlist ? (NSInteger)rows->Result().Size() - 1 - row : row;
}
- (void)updateViewport {
    if (!rows || closing) {
        return;
    }
    NSRange visible = [tracks rowsInRect:tracks.visibleRect];
    if (!visible.length || visible.location >= rows->Result().Size()) {
        return;
    }
    if (!displayOrder.empty()) {
        if (sortedWindow) {
            sortedWindow->SetViewport(visible.location, NSMaxRange(visible) - 1, pageSize);
            [self report:sortedWindow->Load()];
        }
        return;
    }
    auto first = [self sourceRow:visible.location];
    auto last = [self sourceRow:std::min(NSMaxRange(visible), rows->Result().Size()) - 1];
    rows->SetViewport(std::min(first, last), std::max(first, last), std::max(pageSize, (size_t)visible.length));
    [self report:rows->Load()];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table {
    if (table == activityTable) {
        return activity.count;
    }
    if (table == sidebar) {
        return sourcePaneRows.size();
    }
    if (table == tracks) {
        return rows ? rows->Result().Size() : 0;
    }
    auto pane = [panes indexOfObjectIdenticalTo:table];
    return pane < 3 ? categoryStates[pane].count + 1 : 0;
}
- (id)tableView:(NSTableView *)table objectValueForTableColumn:(NSTableColumn *)col row:(NSInteger)row {
    if (table == activityTable && row >= 0 && row < (NSInteger)activity.count) {
        return activity[row];
    }
    if (table == sidebar) {
        return sourcePaneRows.at(row).title;
    }
    if (table != tracks) {
        NSUInteger pane = [panes indexOfObjectIdenticalTo:table];
        if (pane >= 3 || row < 0) {
            return @"";
        }
        if (!row) {
            return @[ @"All Genres", @"All Artists", @"All Albums" ][pane];
        }
        size_t index = row - 1, offset = index / pageSize * pageSize;
        auto &c = categoryStates[pane];
        auto it = c.pages.find(offset);
        if (it == c.pages.end()) {
            [self loadCategory:pane offset:offset];
            return @"";
        }
        auto j = index - offset;
        if (j >= it->second.entries.size()) {
            return @"";
        }
        NSString *value = Text(it->second.entries[j].value);
        if (![value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) {
            return [NSString stringWithFormat:@"[unknown %@]", col.title.lowercaseString];
        }
        return value;
    }
    if (!rows || row < 0 || (size_t)row >= rows->Result().Size()) {
        return @"";
    }
    auto item = sortedWindow ? sortedWindow->CachedTrack(row) : rows->CachedTrack([self sourceRow:row]);
    if (!item) {
        return @"";
    }
    if ([col.identifier isEqual:@"#"]) {
        return item->TrackNumber() ? @(item->TrackNumber().value()) : @"";
    }
    if ([col.identifier isEqual:@"Artist"]) {
        return Text(item->Artist());
    }
    if ([col.identifier isEqual:@"Album"]) {
        return Text(item->Album());
    }
    if ([col.identifier isEqual:@"Genre"]) {
        return Text(item->Genre());
    }
    if ([col.identifier isEqual:@"Time"]) {
        return Time(item->Duration().value_or(std::chrono::seconds(0)).count());
    }
    if ([col.identifier isEqual:@"Rating"]) {
        NSUInteger rating = std::clamp<int64_t>(item->Rating().value_or(0), 0, 5);
        return
            [[@"★★★★★" substringToIndex:rating] stringByAppendingString:[@"•••••" substringFromIndex:rating]];
    }
    return Text(item->Title());
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    if (suppress || closing || !library) {
        return;
    }
    NSTableView *table = note.object;
    if (table == sidebar) {
        NSInteger row = sidebar.selectedRow;
        if (row < 0 || ![self tableView:table shouldSelectRow:row]) {
            return;
        }
        auto previousSource = source;
        manualColumn.clear();
        selectionIds.clear();
        showingQueue = row == 2;
        playlist = 0;
        auto entry = sourcePaneRows.at(row);
        if (entry.kind == SourcePaneRow::Playlist) {
            playlist = playlists.at(entry.index).id;
        } else if (entry.kind == SourcePaneRow::Source) {
            source = sources[entry.index].id;
        } else {
            source.reset();
        }
        if (previousSource != source) {
            if (source) {
                library->SelectSources({*source});
            } else {
                library->ClearScope();
            }
            [self reloadSidebar];
            [self refreshSidebar];
        }
        for (auto &c : categoryStates) {
            c.selection.clear();
        }
        queue.reset();
        [self refresh];
    } else if (table != tracks) {
        auto i = [panes indexOfObjectIdenticalTo:table];
        if (i >= 3) {
            return;
        }
        auto &c = categoryStates[i];
        const auto count = table.numberOfSelectedRows;
        if (!count || (count > 1 && [table isRowSelected:0])) {
            /* if All was already selected, the user just added specific values.
            otherwise choosing All or clearing the selection removes the filter. */
            suppress = true;
            if (count && c.selection.empty()) {
                [table deselectRow:0];
            } else {
                [table selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
            }
            suppress = false;
        }

        std::set<int64_t> keys;
        for (NSUInteger row = table.selectedRowIndexes.firstIndex; row != NSNotFound;
             row = [table.selectedRowIndexes indexGreaterThanIndex:row]) {
            if (!row) {
                continue;
            }
            size_t index = row - 1, offset = index / pageSize * pageSize;
            auto p = c.pages.find(offset);
            if (p != c.pages.end() && index - offset < p->second.entries.size()) {
                keys.insert(p->second.entries[index - offset].key);
            }
        }
        c.selection = std::move(keys);
        for (NSUInteger other = 0; other < 3; ++other) {
            if (other != i) {
                [self resetCategory:other];
            }
        }
        [self refreshTracks];
    }
}
- (void)tableView:(NSTableView *)table sortDescriptorsDidChange:(NSArray *)old {
    if (table != tracks || !library) {
        return;
    }
    NSSortDescriptor *sort = tracks.sortDescriptors.firstObject;
    if (!sort) {
        return;
    }
    if (showingQueue || playlist) {
        manualColumn = sort.key.UTF8String;
        manualDescending = !sort.ascending;
        [self sortManual];
        return;
    }
    NSDictionary *orders = @{
        @"#" : @(MC_TRACK_SEARCH_ALBUM),
        @"Title" : @(MC_TRACK_SEARCH_TITLE),
        @"Album" : @(MC_TRACK_SEARCH_ALBUM),
        @"Artist" : @(MC_TRACK_SEARCH_ARTIST),
        @"Time" : @(MC_TRACK_SEARCH_DURATION),
        @"Genre" : @(MC_TRACK_SEARCH_GENRE),
        @"Rating" : @(MC_TRACK_SEARCH_RATING_ASC)
    };
    order = static_cast<mc_track_search_order>([orders[sort.key] unsignedIntValue]);
    reverse = !sort.ascending;
    [self refreshTracks];
}
- (void)restoreSelection {
    NSMutableIndexSet *select = [NSMutableIndexSet indexSet];
    std::set<int64_t> wanted(selectionIds.begin(), selectionIds.end());
    if (rows && (queue || !wanted.empty())) {
        for (size_t i = 0; i < rows->Result().Size(); ++i) {
            auto sourceIndex = [self sourceRow:i];
            if ((showingQueue && queue && sourceIndex == queue->CurrentIndex()) ||
                (playlist && wanted.count(rows->Result().PlaylistTrackId(sourceIndex)))) {
                [select addIndex:i];
            }
        }
        if (select.count) {
            [tracks selectRowIndexes:select byExtendingSelection:NO];
            [tracks scrollRowToVisible:select.firstIndex];
        }
    }
    selectionIds.clear();
}
- (void)summaryFrom:(size_t)offset seconds:(double)seconds bytes:(uint64_t)bytes {
    if (!rows || closing || offset >= rows->Result().Size()) {
        return;
    }
    auto token = summaryGeneration;
    api::TrackRange range{offset, 256, {MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_FILESIZE}};
    summaryRequest = rows->Result().Read(*core, range,
        [self, token, offset, seconds, bytes](mc_result r, api::TrackPage page, std::string_view) mutable {
            if (closing || token != summaryGeneration || !rows) {
                return;
            }
            summaryRequest = 0;
            if (r != MC_OK || !page.Size()) {
                return;
            }
            for (size_t i = 0; i < page.Size(); ++i) {
                auto track = page.Track(i);
                seconds += track.Duration().value_or(std::chrono::seconds(0)).count();
                auto size = track.Value(MC_TRACK_FIELD_FILESIZE);
                uint64_t n = 0;
                if (!size.empty() &&
                    std::from_chars(size.data(), size.data() + size.size(), n).ec == std::errc{}) {
                    bytes += n;
                }
            }
            if (offset + page.Size() < rows->Result().Size()) {
                [self summaryFrom:offset + page.Size() seconds:seconds bytes:bytes];
            } else {
                status.stringValue =
                    [NSString stringWithFormat:@"song count: %zu  ·  running time: %@  ·  size: %@",
                                               rows->Result().Size(), Time(seconds),
                                               [NSByteCountFormatter
                                                   stringFromByteCount:bytes
                                                            countStyle:NSByteCountFormatterCountStyleFile]];
            }
        });
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object != search) {
        return;
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refresh) object:nil];
    [self performSelector:@selector(refresh) withObject:nil afterDelay:0.14];
}
- (void)find:(id)sender {
    [window makeFirstResponder:search];
}
@end
