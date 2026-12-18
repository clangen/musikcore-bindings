#import "Browser.h"
#include <charconv>

static NSMenuItem *item(NSMenu *menu, NSString *title, id target, SEL action, NSString *key = @"",
                        NSInteger tag = 0) {
    NSMenuItem *entry = [menu addItemWithTitle:title action:action keyEquivalent:key];
    entry.target = target;
    entry.tag = tag;
    return entry;
}
static NSMenu *submenu(NSMenu *parent, NSString *title) {
    NSMenuItem *entry = item(parent, title, nil, nil);
    entry.submenu = [[NSMenu alloc] initWithTitle:title];
    return entry.submenu;
}
@interface TransportButton : NSButton {
    NSTrackingArea *hoverArea;
    BOOL hovering;
}
@end
@implementation TransportButton
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (hoverArea) {
        [self removeTrackingArea:hoverArea];
    }
    hoverArea = [[NSTrackingArea alloc]
        initWithRect:NSZeroRect
             options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp | NSTrackingInVisibleRect
               owner:self
            userInfo:nil];
    [self addTrackingArea:hoverArea];
    hovering = NSPointInRect([self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil],
                             self.bounds);
    self.needsDisplay = YES;
}
- (void)mouseEntered:(NSEvent *)event {
    hovering = YES;
    self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent *)event {
    hovering = NO;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    BOOL active = self.state == NSControlStateValueOn;
    NSString *key = self.highlighted           ? @"controlPressed"
                    : hovering && self.enabled ? @"controlHover"
                    : active                   ? @"selection"
                                               : @"control";
    [ThemeColor(key) setFill];
    NSRectFill(self.bounds);
    [ThemeColor(active ? @"accent" : @"border") setFill];
    NSFrameRectWithWidth(self.bounds, 1);
    NSRect icon = NSMakeRect(floor(NSMidX(self.bounds)) - 8, floor(NSMidY(self.bounds)) - 8, 16, 16);
    [self.image drawInRect:icon
                  fromRect:NSZeroRect
                 operation:NSCompositingOperationSourceOver
                  fraction:self.enabled ? 1 : 0.4
            respectFlipped:YES
                     hints:nil];
}
@end
static NSButton *button(Browser *owner, NSString *symbol, NSString *name, SEL action, NSInteger tag = 0) {
    NSButton *b = [TransportButton buttonWithImage:ThemeIcon(symbol) target:owner action:action];
    [b setAccessibilityLabel:name];
    b.toolTip = name;
    b.bezelStyle = NSBezelStyleSmallSquare;
    b.tag = tag;
    return b;
}
static void ask(NSAlert *alert, NSWindow *window, void (^accept)(void)) {
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];
    [alert beginSheetModalForWindow:window
                  completionHandler:^(NSModalResponse result) {
                      if (result == NSAlertFirstButtonReturn) {
                          accept();
                      }
                  }];
}
static NSStackView *stack(NSArray<NSView *> *views, BOOL vertical) {
    NSStackView *s = [NSStackView stackViewWithViews:views];
    s.orientation =
        vertical ? NSUserInterfaceLayoutOrientationVertical : NSUserInterfaceLayoutOrientationHorizontal;
    s.alignment = vertical ? NSLayoutAttributeLeading : NSLayoutAttributeCenterY;
    s.spacing = 5;
    return s;
}
@interface ServerForm : NSStackView
@property(nonatomic, copy) void (^restorePassword)(void);
- (void)endpointChanged:(id)sender;
@end

@implementation ServerForm
- (void)endpointChanged:(id)sender {
    self.restorePassword();
}
@end

@implementation Browser (Player)
- (void)buildMenus {
    NSMenu *main = [NSMenu new];
    NSApp.mainMenu = main;
    NSMenu *app = submenu(main, @"Carbon");
    item(app, @"Appearance Settings…", self, @selector(showAppearance:), @",");
    item(app, @"Quit musikcube-carbon", NSApp, @selector(terminate:), @"q");
    NSMenu *file = submenu(main, @"Library");
    item(file, @"Open Audio File or URL…", self, @selector(openURI:));
    item(file, @"Local Library", self, @selector(localLibrary:));
    item(file, @"Connect to Server…", self, @selector(connectServer:), @"k");
    item(file, @"Music Folders…", self, @selector(folders:), @"o");
    item(file, @"Rescan Library", self, @selector(rescan:));
    [file addItem:NSMenuItem.separatorItem];
    item(file, @"New Playlist…", self, @selector(editPlaylist:), @"n", 0);
    item(file, @"Rename Playlist…", self, @selector(editPlaylist:), @"", 1);
    item(file, @"Delete Playlist…", self, @selector(editPlaylist:), @"", 2);
    NSMenu *edit = submenu(main, @"Edit");
    item(edit, @"Cut", nil, @selector(cut:), @"x");
    item(edit, @"Copy", nil, @selector(copy:), @"c");
    item(edit, @"Paste", nil, @selector(paste:), @"v");
    item(edit, @"Select All", nil, @selector(selectAll:), @"a");
    item(edit, @"Find", self, @selector(find:), @"f");
    NSMenu *player = submenu(main, @"Playback");
    item(player, @"Play/Pause", self, @selector(command:), @" ", MC_PLAYBACK_TOGGLE_PAUSE);
    item(player, @"Next", self, @selector(command:), @"", MC_PLAYBACK_NEXT);
    item(player, @"Previous", self, @selector(command:), @"", MC_PLAYBACK_PREVIOUS);
    item(player, @"Audio Output…", self, @selector(configureOutput:));
    item(player, @"Equalizer…", self, @selector(showEqualizer:));
    item(player, @"Visualizers…", self, @selector(visualize:));
    NSMenu *view = submenu(main, @"View");
    for (NSString *title in
         @[ @"Sources on Left", @"Sources on Right", @"Player on Top", @"Player on Bottom" ]) {
        item(view, title, self, @selector(positionPane:), @"", view.numberOfItems);
    }
    [view addItem:NSMenuItem.separatorItem];
    item(view, @"Zoom In", self, @selector(zoomInterface:), @"+", 1);
    item(view, @"Zoom Out", self, @selector(zoomInterface:), @"-", -1);
    item(view, @"Actual Size", self, @selector(zoomInterface:), @"0");
}
- (void)positionPane:(id)sender {
    NSInteger tag = [sender tag];
    [self dock:tag < 2 ? @"sources" : @"player" index:tag % 2];
}
- (void)buildTransport {
    art = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 0, 48, 48)];
    [art.widthAnchor constraintEqualToConstant:48].active = YES;
    [art.heightAnchor constraintEqualToConstant:48].active = YES;
    song = [NSTextField labelWithString:@"Nothing playing"];
    song.lineBreakMode = NSLineBreakByTruncatingTail;
    song.font = [NSFont boldSystemFontOfSize:13];
    seek = [NSSlider sliderWithValue:0 minValue:0 maxValue:1 target:self action:@selector(seek:)];
    seek.continuous = NO;
    clockLabel = [NSTextField labelWithString:@"0:00"];
    clockLabel.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
    durationLabel = [NSTextField labelWithString:@"0:00"];
    durationLabel.font = clockLabel.font;
    credits = [NSTextField labelWithString:@""];
    credits.lineBreakMode = NSLineBreakByTruncatingTail;
    credits.textColor = NSColor.secondaryLabelColor;
    credits.font = [NSFont systemFontOfSize:11];
    NSStackView *timeline = stack(@[ clockLabel, seek, durationLabel ], NO);
    playButton =
        button(self, @"media-playback-start", @"Play or pause", @selector(command:), MC_PLAYBACK_TOGGLE_PAUSE);
    repeatButton =
        button(self, @"media-playlist-repeat", @"Repeat", @selector(command:), MC_PLAYBACK_TOGGLE_REPEAT);
    shuffleButton =
        button(self, @"media-playlist-shuffle", @"Shuffle", @selector(command:), MC_PLAYBACK_TOGGLE_SHUFFLE);
    muteButton = button(self, @"audio-volume-high", @"Mute", @selector(command:), MC_PLAYBACK_TOGGLE_MUTE);
    volume = [NSSlider sliderWithValue:1 minValue:0 maxValue:1 target:self action:@selector(volume:)];
    [volume.widthAnchor constraintEqualToConstant:62].active = YES;
    volume.controlSize = NSControlSizeSmall;
    volumePercent = [NSTextField labelWithString:@"100%"];
    volumePercent.font = clockLabel.font;
    volumePercent.alignment = NSTextAlignmentRight;
    [volumePercent.widthAnchor constraintEqualToConstant:34].active = YES;
    NSTextField *volumeLabel = [NSTextField labelWithString:@"vol:"];
    volumeLabel.font = volumePercent.font;
    volumeLabel.alignment = NSTextAlignmentRight;
    [volumeLabel.widthAnchor constraintEqualToConstant:volumeLabel.intrinsicContentSize.width].active = YES;
    NSStackView *volumeGroup = stack(@[ volumeLabel, volume, volumePercent ], NO);
    NSStackView *metadata = stack(@[ song, credits ], YES);
    metadata.spacing = 0;
    NSStackView *upper = stack(@[ metadata, volumeGroup ], NO);
    upper.distribution = NSStackViewDistributionFill;
    [volumeGroup.trailingAnchor constraintEqualToAnchor:upper.trailingAnchor].active = YES;
    [metadata.leadingAnchor constraintEqualToAnchor:upper.leadingAnchor].active = YES;
    [volumeGroup.leadingAnchor constraintEqualToAnchor:metadata.trailingAnchor constant:5].active = YES;
    [song.widthAnchor constraintEqualToAnchor:metadata.widthAnchor].active = YES;
    [credits.widthAnchor constraintEqualToAnchor:metadata.widthAnchor].active = YES;
    [metadata setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *display = stack(@[ upper, timeline ], YES);
    display.spacing = 1;
    [volumePercent.trailingAnchor constraintEqualToAnchor:durationLabel.trailingAnchor].active = YES;
    [volume.trailingAnchor constraintEqualToAnchor:volumePercent.leadingAnchor constant:-5].active = YES;
    [volumeLabel.trailingAnchor constraintEqualToAnchor:volume.leadingAnchor constant:-5].active = YES;
    for (NSView *row in @[ upper, timeline ]) {
        [row.widthAnchor constraintEqualToAnchor:display.widthAnchor].active = YES;
    }
    [durationLabel.widthAnchor constraintEqualToAnchor:volumePercent.widthAnchor].active = YES;
    durationLabel.alignment = NSTextAlignmentRight;
    search = [NSSearchField new];
    search.placeholderString = @"Search music";
    search.delegate = self;
    search.controlSize = NSControlSizeSmall;
    visualizerButton =
        button(self, @"view-media-visualization", @"Show or hide visualizer", @selector(visualize:));
    transportVisualizerButton =
        button(self, @"view-media-visualization", @"Show or hide visualizer", @selector(visualize:));
    NSStackView *modes = stack(@[ shuffleButton, repeatButton, muteButton, transportVisualizerButton ], NO);
    NSStackView *actions = stack(
        @[
            button(self, @"media-skip-backward", @"Previous", @selector(command:), MC_PLAYBACK_PREVIOUS),
            playButton, button(self, @"media-playback-stop", @"Stop", @selector(command:), MC_PLAYBACK_STOP),
            button(self, @"media-skip-forward", @"Next", @selector(command:), MC_PLAYBACK_NEXT)
        ],
        NO);
    for (NSStackView *group in @[ modes, actions ]) {
        group.distribution = NSStackViewDistributionFillEqually;
        group.spacing = 2;
        [group.heightAnchor constraintEqualToConstant:23].active = YES;
        for (NSView *view in group.arrangedSubviews) {
            [view.heightAnchor constraintEqualToAnchor:group.heightAnchor].active = YES;
        }
    }
    NSStackView *buttons = stack(@[ modes, actions ], YES);
    buttons.spacing = 2;
    buttonGridWidth = [buttons.widthAnchor constraintEqualToConstant:160];
    buttonGridWidth.active = YES;
    for (NSStackView *group in @[ modes, actions ]) {
        [group.widthAnchor constraintEqualToAnchor:buttons.widthAnchor].active = YES;
    }
    transport = stack(@[ buttons, art, display ], NO);
    transport.distribution = NSStackViewDistributionFill;
    timeline.distribution = NSStackViewDistributionFill;
    [seek setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];

    [display.trailingAnchor constraintEqualToAnchor:transport.trailingAnchor constant:-12].active = YES;
    transport.spacing = 12;
    transport.edgeInsets = NSEdgeInsetsMake(6, 12, 6, 12);
    [transport.heightAnchor constraintEqualToConstant:64].active = YES;
    libraryChoice = [NSSegmentedControl segmentedControlWithLabels:@[ @"Local", @"Remote" ]
                                                      trackingMode:NSSegmentSwitchTrackingSelectOne
                                                            target:self
                                                            action:@selector(chooseLibrary:)];
    [libraryChoice setImage:ThemeIcon(@"computer") forSegment:0];
    [libraryChoice setImage:ThemeIcon(@"network-server") forSegment:1];
    for (NSInteger i = 0; i < 2; ++i) {
        [libraryChoice setWidth:84 forSegment:i];
    }
    eqButton = button(self, @"equalizer", @"Equalizer", @selector(showEqualizer:));
    NSView *space = [NSView new];
    NSStackView *tools = stack(
        @[
            libraryChoice, space, button(self, @"folder-music", @"Music folders", @selector(folders:)),
            visualizerButton, eqButton, button(self, @"configure", @"Settings", @selector(settingsMenu:))
        ],
        NO);
    for (NSView *view in tools.arrangedSubviews) {
        if ([view isKindOfClass:TransportButton.class]) {
            [view.widthAnchor constraintEqualToConstant:24].active = YES;
            [view.heightAnchor constraintEqualToConstant:24].active = YES;
        }
    }
    tools.spacing = 3;
    tools.edgeInsets = NSEdgeInsetsMake(2, 4, 2, 4);
    [root addArrangedSubview:tools];
    [tools.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    [tools.heightAnchor constraintEqualToConstant:34].active = YES;
    [display setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
}
- (void)chooseLibrary:(NSSegmentedControl *)sender {
    if (sender.selectedSegment == 0) {
        [self localLibrary:sender];
    } else {
        sender.selectedSegment = remote ? 1 : 0;
        [self connectServer:sender];
    }
}
- (void)settingsMenu:(NSButton *)sender {
    NSMenu *menu = [NSMenu new];
    item(menu, @"Appearance…", self, @selector(showAppearance:));
    item(menu, @"Audio…", self, @selector(configureOutput:));
    item(menu, @"Library…", self, @selector(librarySettings:));
    item(menu, @"Server…", self, @selector(connectServer:));
    item(menu, @"Plugins…", self, @selector(plugins:));
    [menu addItem:NSMenuItem.separatorItem];
    item(menu, @"Activity Log", self, @selector(showActivity:));
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, 0) inView:sender];
}
- (void)cancelScan:(id)sender {
    if (indexer) {
        [self report:indexer->Cancel()];
    }
}
- (void)command:(id)sender {
    /* AppKit can advance even a momentary button's state. our custom drawing uses it for selection. */
    if ([sender tag] == MC_PLAYBACK_STOP) {
        [sender setState:NSControlStateValueOff];
    }

    if (!playback) {
        return;
    }
    if ([sender tag] == MC_PLAYBACK_TOGGLE_PAUSE && !playback->CurrentTrack() && rows &&
        rows->Result().Size()) {
        [self playSelection:nil];
        return;
    }
    [self report:playback->Control((mc_playback_command)[sender tag])];
}
- (void)seek:(id)sender {
    if (playback) {
        [self report:playback->Seek(seek.doubleValue)];
    }
}
- (void)volume:(id)sender {
    if (playback) {
        [self report:playback->SetVolume(volume.doubleValue)];
    }
}
- (void)displayTime:(const mc_playback_state &)playbackState {
    durationLabel.stringValue = Time(playbackState.duration);
    seek.enabled = playbackState.duration > 0;
    seek.maxValue = std::max(1., playbackState.duration);
    if (seek.cell.highlighted) {
        return;
    }
    seek.doubleValue = playbackState.position;
    clockLabel.stringValue = Time(playbackState.position);
}
- (void)updateTransport {
    if (!playback || closing) {
        return;
    }
    auto playbackState = playback->State();
    auto current = playback->CurrentTrackMetadata();
    song.stringValue = current ? Text(current->Title()) : @"Nothing playing";
    credits.stringValue =
        current ? [@[ Text(current->Artist()), Text(current->Album()) ] componentsJoinedByString:@"  ·  "]
                : @"";
    art.hidden = art.image == nil;
    const auto state = playbackState ? playbackState->transport_state : MC_PLAYBACK_STOPPED;
    BOOL playing = state == MC_PLAYBACK_PLAYING;
    if (!playing && state != MC_PLAYBACK_PAUSED && state != MC_PLAYBACK_PREPARED) {
        current.reset();
    }
    if (current.has_value() != activeTrack.has_value() ||
        (current && (current->Id() != activeTrack->Id() || current->Genre() != activeTrack->Genre() ||
                     current->Artist() != activeTrack->Artist() || current->Album() != activeTrack->Album()))) {
        activeTrack = std::move(current);
        tracks.needsDisplay = YES;
        for (NSTableView *pane in panes) {
            pane.needsDisplay = YES;
        }
    }
    [self setSpectrumPlaying:playing];
    if (playing && !clockTimer) {
        /* playback events report state changes. sample the position while the track plays. */
        clockTimer = [NSTimer timerWithTimeInterval:0.2
                                            repeats:YES
                                              block:^(NSTimer *timer) {
                                                  if (auto current = playback->State()) {
                                                      [self displayTime:*current];
                                                  }
                                              }];
        [NSRunLoop.mainRunLoop addTimer:clockTimer forMode:NSRunLoopCommonModes];
    } else if (!playing && clockTimer) {
        [clockTimer invalidate];
        clockTimer = nil;
    }
    if (!playbackState) {
        return;
    }
    playButton.image =
        ThemeIcon(playbackState->transport_state == MC_PLAYBACK_PLAYING ? @"media-playback-pause" : @"media-playback-start");
    shuffleButton.state = playbackState->shuffled;
    repeatButton.state = playbackState->repeat != 0;
    repeatButton.image = ThemeIcon(playbackState->repeat == MC_PLAYBACK_REPEAT_TRACK ? @"media-playlist-repeat-song"
                                                                                : @"media-playlist-repeat");
    muteButton.state = playbackState->muted;
    playButton.state = playing;
    muteButton.image = ThemeIcon(playbackState->muted ? @"audio-volume-muted" : @"audio-volume-high");
    volume.doubleValue = playbackState->volume;
    volumePercent.stringValue = [NSString stringWithFormat:@"%.0f%%", playbackState->volume * 100];
    [self displayTime:*playbackState];
}
- (void)updateArt {
    auto token = ++artVersion;
    art.image = nil;
    if (!playback || closing) {
        return;
    }
    auto ref = playback->CurrentTrack();
    if (!ref) {
        return;
    }
    auto origin = std::make_shared<api::Library>(ref->Origin());
    ref->Read(*core, {MC_TRACK_FIELD_THUMBNAIL_ID},
                   [self, origin, token](mc_result r, api::TrackPage p, std::string_view) {
                       if (closing || token != artVersion || r != MC_OK || !p.Size()) {
                           return;
                       }
                       auto value = p.Track(0).Value(MC_TRACK_FIELD_THUMBNAIL_ID);
                       int64_t id = 0;
                       if (value.empty() ||
                           std::from_chars(value.data(), value.data() + value.size(), id).ec != std::errc{} ||
                           id <= 0) {
                           return;
                       }
                       struct Read {
                           Browser *owner;
                           uint64_t token;
                       };
                       auto state = std::make_unique<Read>(Read{self, token});
                       mc_request_id request = 0;
                       r = mc_library_read_thumbnail_async(
                           core->Get(), origin->Get(), id,
                           [](mc_result result, mc_byte_view bytes, const mc_error *, void *user) {
                               std::unique_ptr<Read> read(static_cast<Read *>(user));
                               if (result != MC_OK || read->owner->artVersion != read->token ||
                                   bytes.length > 32 * 1024 * 1024) {
                                   return;
                               }
                               read->owner->art.hidden = NO;
                               read->owner->art.image = [[NSImage alloc]
                                   initWithData:[NSData dataWithBytes:bytes.data length:bytes.length]];
                           },
                           state.get(), &request);
                       if (r == MC_OK) {
                           state.release();
                       }
                   });
}
- (void)rescan:(id)sender {
    if (indexer && !remote) {
        [self report:indexer->Schedule(MC_INDEXER_SCAN_LOCAL)];
    }
}
- (void)folders:(id)sender {
    [self librarySettings:sender];
}
- (void)addFolders:(id)sender {
    NSOpenPanel *panel = NSOpenPanel.openPanel;
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = YES;
    [panel beginSheetModalForWindow:settingsPanel.visible ? settingsPanel : window
                  completionHandler:^(NSModalResponse r) {
                      if (r != NSModalResponseOK || remote) {
                          return;
                      }
                      for (NSURL *url in panel.URLs) {
                          [self report:indexer->AddPath(url.fileSystemRepresentation)];
                      }
                      [self rescan:nil];
                      if (settingsPanel.visible && [settingsPanel.title isEqual:@"Library Settings"]) {
                          [self librarySettings:nil];
                      }
                  }];
}
- (void)localLibrary:(id)sender {
    ++connectionGeneration;
    if (!core) {
        return;
    }
    [self report:core->SelectLibrary(MC_LIBRARY_LOCAL)];
    [self report:core->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL)];
    remote.reset();
    [self loadLibrary];
}
- (void)connectServer:(id)sender {
    if (!core) {
        return;
    }
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    NSTextField *host = [NSTextField textFieldWithString:[prefs stringForKey:@"ServerHost"] ?: @"localhost"];
    NSSecureTextField *password = [NSSecureTextField new];
    password.placeholderString = @"Password";
    NSTextField *ws = [NSTextField textFieldWithString:[prefs stringForKey:@"WebSocketPort"] ?: @"7905"];
    NSTextField *http = [NSTextField textFieldWithString:[prefs stringForKey:@"AudioPort"] ?: @"7906"];
    NSButton *tls = [NSButton checkboxWithTitle:@"Use TLS" target:nil action:nil];
    NSButton *server = [NSButton checkboxWithTitle:@"Control playback on server" target:nil action:nil];
    tls.state = [prefs boolForKey:@"ServerTLS"];
    server.state = [prefs boolForKey:@"RemotePlayback"];
    NSStackView *ports = stack(
        @[ [NSTextField labelWithString:@"WebSocket"], ws, [NSTextField labelWithString:@"Audio"], http ], NO);
    [ws.widthAnchor constraintEqualToConstant:72].active = YES;
    [http.widthAnchor constraintEqualToAnchor:ws.widthAnchor].active = YES;
    ServerForm *form = [ServerForm new];
    form.orientation = NSUserInterfaceLayoutOrientationVertical;
    form.alignment = NSLayoutAttributeLeading;
    form.spacing = 5;
    for (NSView *field in @[ host, password, ports, tls, server ]) {
        [form addArrangedSubview:field];
    }
    auto endpoint = ^NSURLProtectionSpace * {
        if (!host.stringValue.length || ws.integerValue < 1 || ws.integerValue > 65535) {
            return nil;
        }
        return [[NSURLProtectionSpace alloc] initWithHost:host.stringValue
                                                     port:ws.integerValue
                                                 protocol:tls.state == NSControlStateValueOn ? @"wss" : @"ws"
                                                    realm:@"musikcore-carbon"
                                     authenticationMethod:NSURLAuthenticationMethodDefault];
    };
    NSURLCredentialStorage *storage = NSURLCredentialStorage.sharedCredentialStorage;
    __block NSURLProtectionSpace *previous = nil;
    form.restorePassword = ^{
        NSURLProtectionSpace *space = endpoint();
        if (space != previous && ![space isEqual:previous]) {
            password.stringValue =
                space ? ([storage credentialsForProtectionSpace:space][@"musikcube"].password ?: @"") : @"";
            previous = space;
        }
    };
    for (NSTextField *field in @[ host, ws ]) {
        ((NSTextFieldCell *)field.cell).sendsActionOnEndEditing = YES;
    }
    for (NSControl *field in @[ host, ws, tls ]) {
        field.target = form;
        field.action = @selector(endpointChanged:);
    }
    [form endpointChanged:nil];
    form.frame = NSMakeRect(0, 0, 320, 145);
    for (NSView *v in @[ host, password ]) {
        [v.widthAnchor constraintEqualToConstant:320].active = YES;
    }
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Connect to Server";
    alert.accessoryView = form;
    ask(alert, window, ^{
        if (!host.stringValue.length || ws.integerValue < 1 || ws.integerValue > 65535 ||
            http.integerValue < 1 || http.integerValue > 65535) {
            [self presentError:@"Enter a host and valid ports (1–65535)."];
            return;
        }
        [form endpointChanged:nil];
        NSURLProtectionSpace *space = endpoint();
        if (password.stringValue.length) {
            NSURLCredential *credential =
                [NSURLCredential credentialWithUser:@"musikcube"
                                           password:password.stringValue
                                        persistence:NSURLCredentialPersistencePermanent];
            [storage setCredential:credential forProtectionSpace:space];
        } else if (NSURLCredential *saved = [storage credentialsForProtectionSpace:space][@"musikcube"]) {
            [storage removeCredential:saved forProtectionSpace:space];
        }
        mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
        std::string address = host.stringValue.UTF8String, secret = password.stringValue.UTF8String;
        options.host = address.c_str();
        options.password = secret.c_str();
        options.websocket_port = ws.integerValue;
        options.http_port = http.integerValue;
        options.websocket_tls = options.http_tls = tls.state == NSControlStateValueOn;
        bool control = server.state == NSControlStateValueOn;
        auto candidate = std::make_shared<api::RemoteSession>(options);
        auto ticket = ++connectionGeneration;
        status.stringValue = @"Connecting…";
        candidate->Connect(
            *core, [self, candidate, ticket, control](mc_result r, mc_remote_state, std::string_view detail) {
                if (ticket != connectionGeneration || closing) {
                    return;
                }
                if (r != MC_OK) {
                    [self presentError:Text(detail)];
                    return;
                }
                auto remoteLibrary = candidate->OpenLibrary();
                auto destination = control ? core->ConfigurePlaybackDestination(remoteLibrary)
                                           : core->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
                if (destination != MC_OK) {
                    [self report:destination];
                    return;
                }
                core->SetLibrary(remoteLibrary);
                remote = candidate;
                [self loadLibrary];
            });
        [prefs setObject:host.stringValue forKey:@"ServerHost"];
        [prefs setObject:ws.stringValue forKey:@"WebSocketPort"];
        [prefs setObject:http.stringValue forKey:@"AudioPort"];
        [prefs setBool:options.websocket_tls forKey:@"ServerTLS"];
        [prefs setBool:control forKey:@"RemotePlayback"];
    });
}
- (void)visualize:(id)sender {
    bool visible = false;
    mc_result result = mc_visualizer_is_visible(core->Get(), &visible);
    if (result == MC_OK && visible) {
        result = api::HideVisualizer(*core);
    } else if (result == MC_OK) {
        auto names = api::ListVisualizers(*core);
        if (names.empty()) {
            [self presentError:@"No visualizer installed"];
            return;
        }
        NSString *saved = [NSUserDefaults.standardUserDefaults stringForKey:@"CarbonVisualizer"];
        auto it =
            std::find_if(names.begin(), names.end(), [&](auto &name) { return [Text(name) isEqual:saved]; });
        result = api::ShowVisualizer(*core, it == names.end() ? 0 : it - names.begin());
    }
    [self report:result];
    if (result == MC_OK) {
        [visualizerTimer invalidate];
        visualizerTimer = nil;
        visualizerButton.state = transportVisualizerButton.state = !visible;
        if (!visible) {
            /* the plugin window can close itself. check its visibility only while it is open. */
            visualizerTimer = [NSTimer timerWithTimeInterval:0.2 repeats:YES block:^(NSTimer *timer) {
                bool open = false;
                if (mc_visualizer_is_visible(core->Get(), &open) == MC_OK && !open) {
                    visualizerButton.state = transportVisualizerButton.state = NSControlStateValueOff;
                    [timer invalidate];
                    visualizerTimer = nil;
                }
            }];
            [NSRunLoop.mainRunLoop addTimer:visualizerTimer forMode:NSRunLoopCommonModes];
        }
    }
}
- (void)cancelPlaylistEdit {
    if (!playlistEditor) {
        return;
    }
    NSTextField *field = playlistEditor;
    playlistEditor = nil;
    field.delegate = nil;
    [NSEvent removeMonitor:playlistClickMonitor];
    playlistClickMonitor = nil;
    [field abortEditing];
    [field removeFromSuperview];
    if (!closing) {
        [self reloadSidebar];
    }
}
- (void)controlTextDidEndEditing:(NSNotification *)note {
    if (note.object == playlistEditor) {
        [self cancelPlaylistEdit];
    }
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command {
    if (control != playlistEditor) {
        return NO;
    }
    if (command == @selector(cancelOperation:)) {
        [self cancelPlaylistEdit];
        return YES;
    }
    if (command != @selector(insertNewline:)) {
        return NO;
    }
    NSString *name =
        [textView.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!name.length) {
        return YES;
    }
    auto idBefore = playlistEditor.tag;
    auto owner = editorSource;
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
    return YES;
}
- (void)editPlaylist:(id)sender {
    if (!library || editing) {
        return;
    }
    [self cancelPlaylistEdit];
    NSInteger mode = sender == globalPlaylistAdd || sender == sourcePlaylistAdd ? 0 : [sender tag];
    NSString *name = @"";
    if (mode) {
        auto entry = std::find_if(playlists.begin(), playlists.end(),
                                  [self](const auto &p) { return p.id == playlist; });
        if (entry == playlists.end()) {
            return;
        }
        name = Text(entry->name);
    }
    if (mode == 2) {
        auto token = libraryGeneration;
        auto idBefore = playlist;
        NSAlert *alert = [NSAlert new];
        alert.messageText = @"Delete Playlist?";
        alert.informativeText = name;
        ask(alert, window, ^{
            if (token == libraryGeneration) {
                editing = YES;
                library->DeletePlaylist(*core, idBefore,
                                    [self](mc_result r, int64_t, std::string_view) { [self writeFinished:r]; });
            }
        });
        return;
    }
    editorSource = sender == globalPlaylistAdd ? std::nullopt : source;
    playlistEditor = [NSTextField textFieldWithString:name];
    playlistEditor.placeholderString = @"Playlist name";
    playlistEditor.tag = mode ? playlist : 0;
    playlistEditor.delegate = self;
    playlistEditor.autoresizingMask = NSViewWidthSizable;
    [sidebar addSubview:playlistEditor];
    [self reloadSidebar];
    [playlistEditor selectText:nil];
    playlistClickMonitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown
                                     handler:^NSEvent *(NSEvent *event) {
                                         if (event.window != sidebar.window ||
                                             !NSPointInRect([sidebar convertPoint:event.locationInWindow
                                                                         fromView:nil],
                                                            playlistEditor.frame)) {
                                             [self cancelPlaylistEdit];
                                         }
                                         return event;
                                     }];
}
@end
