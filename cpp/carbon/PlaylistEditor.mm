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
    field.frame = NSInsetRect([table rectOfRow:row], 4, 2);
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
    if (!library || editing) {
        return;
    }
    [self cancelPlaylistEdit];
    auto owner = sender == globalPlaylistAdd ? std::nullopt : source;
    playlistEditor = [[PlaylistEditor alloc] initWithBrowser:self playlistID:0 title:@"" source:owner];
    [playlistEditor beginIn:sidebar];
}

- (NSString *)selectedPlaylistName {
    auto entry =
        std::find_if(playlists.begin(), playlists.end(), [self](const auto &p) { return p.id == playlist; });
    return entry == playlists.end() ? nil : Text(entry->name);
}

- (void)renamePlaylist:(id)sender {
    NSString *name = [self selectedPlaylistName];
    if (!library || editing || !name) {
        return;
    }
    [self cancelPlaylistEdit];
    playlistEditor = [[PlaylistEditor alloc] initWithBrowser:self playlistID:playlist title:name source:source];
    [playlistEditor beginIn:sidebar];
}

- (void)deletePlaylist:(id)sender {
    NSString *name = [self selectedPlaylistName];
    if (!library || editing || !name) {
        return;
    }
    [self cancelPlaylistEdit];
    auto token = libraryGeneration;
    auto idBefore = playlist;
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Delete Playlist?";
    alert.informativeText = name;
    Confirm(window, alert, @"OK", ^{
        if (!closing && token == libraryGeneration) {
            editing = YES;
            library->DeletePlaylist(*core, idBefore,
                                    [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
        }
    });
}
@end
