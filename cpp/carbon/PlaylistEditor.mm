#import "Browser.h"

@interface Browser (PlaylistEditing)
- (void)commitPlaylistName:(NSString *)name;
@end

@implementation PlaylistEditor {
    __weak Browser *owner;
    NSTextField *field;
    id clickMonitor;
}

- (instancetype)initWithBrowser:(Browser *)browser
                     playlistID:(int64_t)playlistID
                          title:(NSString *)title
                         source:(std::optional<int32_t>)source {
    self = [super init];
    if (self) {
        owner = browser;
        _playlistID = playlistID;
        _source = source;
        field = [NSTextField textFieldWithString:title];
        field.placeholderString = @"Playlist name";
        field.delegate = self;
        field.autoresizingMask = NSViewWidthSizable;
    }
    return self;
}

- (void)beginIn:(NSTableView *)table {
    [table addSubview:field];
    [owner reloadSidebar];
    [field selectText:nil];
    __weak PlaylistEditor *weakSelf = self;
    clickMonitor =
        [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown
                                              handler:^NSEvent *(NSEvent *event) {
                                                  [weakSelf handleClick:event];
                                                  return event;
                                              }];
}

- (void)handleClick:(NSEvent *)event {
    if (event.window != field.window ||
        !NSPointInRect([field convertPoint:event.locationInWindow fromView:nil], field.bounds)) {
        [owner cancelPlaylistEdit];
    }
}

- (void)end {
    if (clickMonitor) {
        [NSEvent removeMonitor:clickMonitor];
        clickMonitor = nil;
    }
    field.delegate = nil;
    [field abortEditing];
    [field removeFromSuperview];
}

- (void)positionIn:(NSTableView *)table row:(NSInteger)row {
    constexpr CGFloat horizontalInset = 4, verticalInset = 2;
    field.frame = NSInsetRect([table rectOfRow:row], horizontalInset, verticalInset);
    [table scrollRowToVisible:row];
}

- (void)controlTextDidEndEditing:(NSNotification *)note {
    [owner cancelPlaylistEdit];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command {
    if (command == @selector(cancelOperation:)) {
        [owner cancelPlaylistEdit];
        return YES;
    }
    if (command != @selector(insertNewline:)) {
        return NO;
    }
    NSString *name =
        [textView.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (name.length) {
        [owner commitPlaylistName:name];
    }
    return YES;
}
@end

@implementation Browser (Playlists)
- (BOOL)isCurrentLibrary:(uint64_t)generation {
    return !closing && library && generation == libraryGeneration;
}
- (BOOL)canWritePlaylists {
    return !closing && library && (libraryCapabilities & MC_LIBRARY_CAPABILITY_WRITE);
}
- (BOOL)canEditSmartPlaylists {
    return [self canWritePlaylists] && (libraryCapabilities & MC_LIBRARY_CAPABILITY_SMART_PLAYLISTS);
}
- (const api::PlaylistEntry *)selectedPlaylist {
    for (const auto &entry : playlists) {
        if (entry.id == playlist) {
            return &entry;
        }
    }
    return nullptr;
}
- (BOOL)manualPlaylist {
    auto selected = [self selectedPlaylist];
    return selected && selected->kind == MC_PLAYLIST_MANUAL && [self canWritePlaylists];
}
- (NSMenu *)creationMenu:(NSButton *)button {
    NSMenu *menu = [NSMenu new];
    auto add = [&](NSString *title, SEL action) {
        NSMenuItem *item = [menu addItemWithTitle:title action:action keyEquivalent:@""];
        item.target = self;
        item.representedObject = button;
    };
    if ([self canWritePlaylists]) {
        add(@"New Playlist…", @selector(newPlaylist:));
    }
    if ([self canEditSmartPlaylists]) {
        add(@"New Smart Playlist…", @selector(newSmartPlaylist:));
    }
    return menu;
}
- (void)choosePlaylistType:(NSButton *)sender {
    if (![self canEditSmartPlaylists]) {
        [self newPlaylist:sender];
        return;
    }
    [[self creationMenu:sender] popUpMenuPositioningItem:nil
                                              atLocation:NSMakePoint(0, NSHeight(sender.bounds))
                                                  inView:sender];
}
- (std::optional<int32_t>)ownerForCreation:(id)sender {
    if ([sender isKindOfClass:NSMenuItem.class] && [sender representedObject]) {
        sender = [sender representedObject];
    }
    return sender == globalPlaylistAdd ? std::nullopt : source;
}
- (void)beginRules:(int64_t)identity owner:(std::optional<int32_t>)owner {
    if (![self canEditSmartPlaylists] || editing || smartEditor || window.attachedSheet) {
        return;
    }
    [self cancelPlaylistEdit];
    smartEditor = [[SmartPlaylistEditor alloc] initWithBrowser:self
                                                       context:*core
                                                       library:*library
                                                    generation:libraryGeneration
                                                       sources:sources
                                                    playlistID:identity
                                                        source:owner];
    [smartEditor beginIn:window];
}
- (void)newSmartPlaylist:(id)sender {
    [self beginRules:0 owner:[self ownerForCreation:sender]];
}
- (void)editRules:(id)sender {
    auto entry = [self selectedPlaylist];
    if (entry && entry->kind == MC_PLAYLIST_SMART) {
        [self beginRules:entry->id owner:entry->sourceId];
    }
}
- (void)endSmartEditor:(SmartPlaylistEditor *)editor {
    if (smartEditor == editor) {
        smartEditor = nil;
    }
}
- (void)openSavedPlaylist:(int64_t)identity owner:(std::optional<int32_t>)owner {
    if (source != owner) {
        if (owner) {
            library->SelectSources({*owner});
        } else {
            library->ClearScope();
        }
        source = owner;
        for (auto &category : categoryStates) {
            category.selection.clear();
            category.nameFilter.clear();
        }
    }
    if (playlist != identity) {
        [self clearTracks];
    }
    revealSavedPlaylist = true;
    playlist = identity;
    showingQueue = false;
    manualSort = nil;
    [self refreshSidebar];
    [self refresh];
}
- (void)saveFixedCopy:(id)sender {
    auto entry = [self selectedPlaylist];
    if (![self canWritePlaylists] || !entry || entry->kind != MC_PLAYLIST_SMART || editing || !rows.list ||
        rows.pending || window.attachedSheet) {
        return;
    }
    const auto token = libraryGeneration;
    const auto snapshot = rows.generation;
    const auto identity = playlist;
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Save as Regular Playlist";
    alert.informativeText = @"Create a manual playlist from the tracks in this result.";
    NSTextField *name = [NSTextField textFieldWithString:[Text(entry->name) stringByAppendingString:@" Copy"]];
    constexpr CGFloat copyNameWidth = 310;
    name.frame = NSMakeRect(0, 0, copyNameWidth, carbon::fieldHeight);
    name.accessibilityLabel = @"Playlist name";
    alert.accessoryView = name;
    alert.window.initialFirstResponder = name;
    Confirm(window, alert, @"Save", ^{
        if (![self isCurrentLibrary:token] || editing || playlist != identity || rows.generation != snapshot ||
            rows.pending || !rows.list || ![self canWritePlaylists]) {
            return;
        }
        NSString *title =
            [name.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!title.length) {
            [self presentError:@"Enter a playlist name."];
            return;
        }
        editing = YES;
        try {
            library->SavePlaylist(*core, 0, title.UTF8String, *rows.list,
                                  [self, token](mc_result r, int64_t saved, std::string_view) {
                                      editing = NO;
                                      if (![self isCurrentLibrary:token]) {
                                          return;
                                      }
                                      if (r == MC_OK) {
                                          [self openSavedPlaylist:saved owner:std::nullopt];
                                      } else {
                                          [self report:r];
                                      }
                                  });
        } catch (const api::Error &error) {
            [self writeFinished:error.Result()];
        }
    });
}
- (void)cancelPlaylistEdit {
    if (playlistEditor) {
        [playlistEditor end];
        playlistEditor = nil;
        if (!closing) {
            [self reloadSidebar];
        }
    }
}
- (void)commitPlaylistName:(NSString *)name {
    if (![self canWritePlaylists] || !playlistEditor || editing) {
        return;
    }
    auto idBefore = playlistEditor.playlistID;
    auto owner = playlistEditor.source;
    [self cancelPlaylistEdit];
    editing = YES;
    if (idBefore) {
        library->RenamePlaylist(*core, idBefore, name.UTF8String,
                                [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
    } else {
        mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
        options.name = name.UTF8String;
        if (owner) {
            options.ownership = MC_PLAYLIST_SOURCE;
            options.source_id = *owner;
        }
        library->CreatePlaylist(
            *core, options, {},
            [](mc_result r, int64_t, const mc_error *, void *data) {
                [(__bridge Browser *)data writeFinished:r];
            },
            (__bridge void *)self);
    }
}

- (void)newPlaylist:(id)sender {
    if (![self canWritePlaylists] || smartEditor || editing) {
        return;
    }
    [self cancelPlaylistEdit];
    auto owner = [self ownerForCreation:sender];
    playlistEditor = [[PlaylistEditor alloc] initWithBrowser:self playlistID:0 title:@"" source:owner];
    [playlistEditor beginIn:sidebar];
}

- (NSString *)selectedPlaylistName {
    auto entry = [self selectedPlaylist];
    return entry ? Text(entry->name) : nil;
}

- (void)renamePlaylist:(id)sender {
    NSString *name = [self selectedPlaylistName];
    if (![self canWritePlaylists] || smartEditor || editing || !name) {
        return;
    }
    [self cancelPlaylistEdit];
    playlistEditor = [[PlaylistEditor alloc] initWithBrowser:self playlistID:playlist title:name source:source];
    [playlistEditor beginIn:sidebar];
}

- (void)deletePlaylist:(id)sender {
    NSString *name = [self selectedPlaylistName];
    if (![self canWritePlaylists] || smartEditor || editing || !name) {
        return;
    }
    [self cancelPlaylistEdit];
    auto token = libraryGeneration;
    auto idBefore = playlist;
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Delete Playlist?";
    alert.informativeText = name;
    Confirm(window, alert, @"OK", ^{
        if ([self isCurrentLibrary:token] && playlist == idBefore && [self canWritePlaylists] && !editing) {
            editing = YES;
            library->DeletePlaylist(*core, idBefore,
                                    [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
        }
    });
}
@end
