#import "Browser.h"
#import <QuartzCore/QuartzCore.h>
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

static constexpr CGFloat tabPageInset = 4;
static constexpr CGFloat tabWidth = 88;
static constexpr CGFloat tabHeight = 27;
static constexpr CGFloat tabFoot = 4;

@interface LibraryBar : NSStackView
@end
@implementation LibraryBar
- (void)drawRect:(NSRect)dirty {
    [ThemeColor(@"tabStrip") setFill];
    NSRectFill(self.bounds);
    [ThemeColor(@"tabSurface") setFill];
    NSRectFill(NSMakeRect(0, 0, NSWidth(self.bounds), tabPageInset));
    [ThemeColor(@"tabOutline") setFill];
    NSRectFill(NSMakeRect(0, tabPageInset, NSWidth(self.bounds), 1));
}
@end

static NSRect libraryTabRect(NSInteger index) {
    return NSMakeRect(tabFoot + index * tabWidth, 0, tabWidth, tabHeight);
}

/* keep AppKit's segment tracking, keyboard navigation and accessibility. */
@interface LibraryTabs : NSSegmentedControl
@end
@implementation LibraryTabs
+ (instancetype)tabsWithTarget:(id)target action:(SEL)action {
    LibraryTabs *tabs = [self segmentedControlWithLabels:@[ @"Local", @"Remote" ]
                                            trackingMode:NSSegmentSwitchTrackingSelectOne
                                                  target:target
                                                  action:action];
    [tabs setImage:ThemeIcon(@"computer") forSegment:0];
    [tabs setImage:ThemeIcon(@"network-server") forSegment:1];
    tabs.segmentStyle = NSSegmentStyleSmallSquare;
    tabs.segmentDistribution = NSSegmentDistributionFillEqually;
    [tabs.widthAnchor constraintEqualToConstant:2 * (tabWidth + tabFoot)].active = YES;
    [tabs.heightAnchor constraintEqualToConstant:tabHeight].active = YES;
    for (NSInteger i = 0; i < tabs.segmentCount; ++i) {
        [tabs addTrackingArea:[[NSTrackingArea alloc]
                                  initWithRect:libraryTabRect(i)
                                       options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp
                                         owner:tabs
                                      userInfo:nil]];
    }
    return tabs;
}
- (NSEdgeInsets)alignmentRectInsets {
    return NSEdgeInsetsZero;
}
- (void)setSelectedSegment:(NSInteger)index {
    [super setSelectedSegment:index];
    self.needsDisplay = YES;
}
- (void)mouseEntered:(NSEvent *)event {
    self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent *)event {
    self.needsDisplay = YES;
}
- (void)drawTab:(NSInteger)index {
    BOOL selected = index == self.selectedSegment;
    NSRect tab = libraryTabRect(index);
    NSPoint mouse = [self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
    if (selected || (NSApp.active && self.enabled && NSPointInRect(mouse, tab))) {
        constexpr CGFloat radius = 10;
        CGFloat left = NSMinX(tab) + 1.5;
        CGFloat right = NSMaxX(tab) - 1.5;
        CGFloat top = NSMinY(tab) + 0.5;
        CGFloat base = NSMaxY(tab) - (selected ? 0.5 : 1);
        NSBezierPath *path = [NSBezierPath bezierPath];
        [path moveToPoint:NSMakePoint(left - tabFoot, base)];
        [path appendBezierPathWithArcFromPoint:NSMakePoint(left, base)
                                       toPoint:NSMakePoint(left, top)
                                        radius:tabFoot];
        [path appendBezierPathWithArcFromPoint:NSMakePoint(left, top)
                                       toPoint:NSMakePoint(right, top)
                                        radius:radius];
        [path appendBezierPathWithArcFromPoint:NSMakePoint(right, top)
                                       toPoint:NSMakePoint(right, base)
                                        radius:radius];
        [path appendBezierPathWithArcFromPoint:NSMakePoint(right, base)
                                       toPoint:NSMakePoint(right + tabFoot, base)
                                        radius:tabFoot];
        [ThemeColor(selected ? @"tabSurface" : @"tabHover") setFill];
        [path fill];
        if (selected) {
            /* clear the divider under both flares before stroking the open outline. */
            NSRectFill(NSMakeRect(left - tabFoot, base - 0.5, right - left + 2 * tabFoot, 1));
            [ThemeColor(@"tabOutline") setStroke];
            [path stroke];
        }
    }

    NSString *label = [self labelForSegment:index];
    NSDictionary *style =
        @{NSFontAttributeName : self.font, NSForegroundColorAttributeName : ThemeColor(@"foreground")};
    NSSize size = [label sizeWithAttributes:style];
    NSImage *icon = [self imageForSegment:index];
    CGFloat step = icon.size.width + 4;
    CGFloat x = floor(NSMidX(tab) - (step + size.width) / 2);
    NSRect imageRect =
        NSMakeRect(x, floor(NSMidY(tab) - icon.size.height / 2), icon.size.width, icon.size.height);
    [icon drawInRect:imageRect
              fromRect:NSZeroRect
             operation:NSCompositingOperationSourceOver
              fraction:1
        respectFlipped:YES
                 hints:nil];
    [label drawAtPoint:NSMakePoint(x + step, floor(NSMidY(tab) - size.height / 2)) withAttributes:style];
}
- (void)drawRect:(NSRect)dirty {
    /* the selected tab's lower corners overlap its neighbor. */
    NSInteger front = self.selectedSegment == 1 ? 1 : 0;
    [self drawTab:1 - front];
    [self drawTab:front];
}
@end

/* AppKit advances the cell before sending the action, even for momentary buttons.
only playback and visualizer updates should change the selected state. */
@interface TransportButtonCell : NSButtonCell
@end
@implementation TransportButtonCell
- (NSInteger)nextState {
    return self.state;
}
@end

@interface TransportButton : NSButton {
    NSTrackingArea *hoverArea;
    BOOL hovering;
}
@end
@implementation TransportButton
+ (Class)cellClass {
    return TransportButtonCell.class;
}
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
    NSString *key = active                     ? @"selection"
                    : self.highlighted         ? @"controlPressed"
                    : hovering && self.enabled ? @"controlHover"
                                               : @"control";
    [ThemeColor(key) setFill];
    NSRectFill(self.bounds);
    if (active && self.enabled && (self.highlighted || hovering)) {
        NSColor *overlay = self.highlighted ? NSColor.blackColor : NSColor.whiteColor;
        [[overlay colorWithAlphaComponent:0.12] setFill];
        NSRectFillUsingOperation(self.bounds, NSCompositingOperationSourceOver);
    }
    [ThemeColor(active ? @"accent" : @"border") setFill];
    NSFrameRectWithWidth(self.bounds, 1);
    NSRect icon = NSMakeRect(floor(NSMidX(self.bounds)) - 8, floor(NSMidY(self.bounds)) - 8, 16, 16);
    /* tint only the icon's opaque pixels, leaving the shared theme image unchanged. */
    CGContextRef context = NSGraphicsContext.currentContext.CGContext;
    if (active) {
        CGContextBeginTransparencyLayer(context, nullptr);
    }
    [self.image drawInRect:icon
                  fromRect:NSZeroRect
                 operation:NSCompositingOperationSourceOver
                  fraction:self.enabled ? 1 : 0.4
            respectFlipped:YES
                     hints:nil];
    if (active) {
        [NSColor.whiteColor setFill];
        NSRectFillUsingOperation(icon, NSCompositingOperationSourceIn);
        CGContextEndTransparencyLayer(context);
    }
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
#ifdef CARBON_TEST
    PrepareBackgroundWindow(alert.window);
#endif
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
static void appendMetadata(NSMutableAttributedString *line, NSTextField *field, NSString *prefix,
                           NSString *value) {
    value = [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!value.length) {
        return;
    }
    if (line.length) {
        prefix = [@"  " stringByAppendingString:prefix];
    }
    NSDictionary *style = @{NSFontAttributeName : field.font, NSForegroundColorAttributeName : field.textColor};
    [line
        appendAttributedString:[[NSAttributedString alloc] initWithString:[prefix stringByAppendingString:value]
                                                               attributes:style]];
    [line addAttribute:NSFontAttributeName
                 value:[NSFont boldSystemFontOfSize:field.font.pointSize]
                 range:NSMakeRange(line.length - value.length, value.length)];
}

static constexpr CGFloat coverSize = 48;
static constexpr NSTimeInterval coverTransition = 0.18;

/* the frame stays visible while the image layer fades between tracks. */
@interface ArtworkSlot : NSView
@end
@implementation ArtworkSlot
- (void)drawRect:(NSRect)dirty {
    [ThemeColor(@"border") setFill];
    NSFrameRectWithWidth(NSMakeRect(0, 0, coverSize, coverSize), 1);
}
@end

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
    /* reveal the cover at its natural size as the space beside the title opens. */
    ArtworkSlot *artSlot = [ArtworkSlot new];
    artSlot.wantsLayer = YES;
    artSlot.layer.masksToBounds = YES;
    artWidth = [artSlot.widthAnchor constraintEqualToConstant:0];
    artWidth.active = YES;
    [artSlot.heightAnchor constraintEqualToConstant:coverSize].active = YES;
    art = [CALayer layer];
    art.frame = CGRectInset(CGRectMake(0, 0, coverSize, coverSize), 1, 1);
    art.contentsGravity = kCAGravityResizeAspect;
    [artSlot.layer addSublayer:art];

    song = [NSTextField labelWithString:@"Nothing playing"];
    song.lineBreakMode = NSLineBreakByTruncatingTail;
    song.font = [NSFont systemFontOfSize:13];
    seek = [NSSlider sliderWithValue:0 minValue:0 maxValue:1 target:self action:@selector(seek:)];
    seek.continuous = NO;
    clockLabel = [NSTextField labelWithString:@"0:00"];
    clockLabel.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
    durationLabel = [NSTextField labelWithString:@"0:00"];
    durationLabel.font = clockLabel.font;
    credits = [NSTextField labelWithString:@""];
    credits.lineBreakMode = NSLineBreakByTruncatingTail;
    credits.font = [NSFont systemFontOfSize:11];
    credits.hidden = YES;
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
    /* keep the timeline in place when the credits disappear. */
    [upper.heightAnchor constraintGreaterThanOrEqualToConstant:song.intrinsicContentSize.height +
                                                               credits.intrinsicContentSize.height]
        .active = YES;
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
    NSStackView *modes = stack(@[ shuffleButton, repeatButton, muteButton, visualizerButton ], NO);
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
    transport = stack(@[ buttons, artSlot, display ], NO);
    transport.distribution = NSStackViewDistributionFill;
    timeline.distribution = NSStackViewDistributionFill;
    [seek setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];

    [display.trailingAnchor constraintEqualToAnchor:transport.trailingAnchor constant:-12].active = YES;
    transport.spacing = 12;
    [transport setCustomSpacing:0 afterView:artSlot];
    transport.edgeInsets = NSEdgeInsetsMake(6, 12, 6, 12);
    [transport.heightAnchor constraintEqualToConstant:64].active = YES;

    libraryChoice = [LibraryTabs tabsWithTarget:self action:@selector(chooseLibrary:)];
    eqButton = button(self, @"equalizer", @"Equalizer", @selector(showEqualizer:));
    NSView *space = [NSView new];
    NSStackView *tools = [LibraryBar stackViewWithViews:@[
        libraryChoice, space, button(self, @"folder-music", @"Music folders", @selector(folders:)), eqButton,
        button(self, @"configure", @"Settings", @selector(settingsMenu:))
    ]];
    tools.alignment = NSLayoutAttributeTop;
    for (NSView *view in tools.arrangedSubviews) {
        if ([view isKindOfClass:TransportButton.class]) {
            [view.widthAnchor constraintEqualToConstant:24].active = YES;
            [view.heightAnchor constraintEqualToConstant:24].active = YES;
        }
    }
    tools.spacing = 3;
    tools.edgeInsets = NSEdgeInsetsMake(3, 0, tabPageInset, 4);
    [root addArrangedSubview:tools];
    [tools.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    [tools.heightAnchor constraintEqualToConstant:34].active = YES;
    [display setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
}
- (void)chooseLibrary:(NSSegmentedControl *)sender {
    if (sender.selectedSegment == 0) {
        [self localLibrary:sender];
    } else {
        sender.selectedSegment = [self browsingRemote] ? 1 : 0;
        [self connectServer:sender];
    }
}
- (void)settingsMenu:(NSButton *)sender {
    NSMenu *menu = [NSMenu new];
    item(menu, @"Appearance…", self, @selector(showAppearance:));
    item(menu, @"Audio…", self, @selector(configureOutput:));
    item(menu, @"Library…", self, @selector(librarySettings:));
    item(menu, @"Server…", self, @selector(serverSettings:));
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
    const auto command = (mc_playback_command)[sender tag];
    if (!playback) {
        return;
    }
    if (command == MC_PLAYBACK_TOGGLE_PAUSE && !playback->CurrentTrack() && rows && rows->Result().Size()) {
        [self playSelection:nil];
        return;
    }
    const auto result = playback->Control(command);
    if (result == MC_OK && command == MC_PLAYBACK_STOP) {
        ++artVersion;
        [self displayArtwork:nil];
    }
    [self report:result];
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
- (void)fadeToCover:(CGImageRef)cover {
    if (!cover && !art.contents) {
        return;
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
        CATransition *fade = [CATransition animation];
        fade.type = kCATransitionFade;
        fade.duration = coverTransition;
        [art addAnimation:fade forKey:kCATransition];
    }
    art.contents = (__bridge id)cover;
    [CATransaction commit];
}
- (void)displayArtwork:(NSImage *)image {
    CGImageRef cover = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    [self fadeToCover:cover];

    const CGFloat width = cover ? coverSize + transport.spacing : 0;
    if (artWidth.constant != width) {
        const bool animate = !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = animate ? coverTransition : 0;
            context.allowsImplicitAnimation = animate;
            artWidth.constant = width;
            [transport layoutSubtreeIfNeeded];
        }];
    }
}
- (void)displayTrack:(mc_playback_transport_state)state stream:(mc_playback_stream_state)stream {
    /* the transport can still report stopped while the first buffer fills. */
    const bool paused = state == MC_PLAYBACK_PAUSED || state == MC_PLAYBACK_PREPARED;
    const bool buffering =
        stream == MC_PLAYBACK_STREAM_BUFFERING || (stream == MC_PLAYBACK_STREAM_BUFFERED && !paused);
    const bool active = buffering || paused || state == MC_PLAYBACK_PLAYING;
    auto current = active ? playback->CurrentTrackMetadata() : std::nullopt;
    const bool loading = buffering || (active && !current);
    if (!active && (activeTrack || loadingTrack)) {
        /* the old stream can stop before its replacement starts. keep the frame open. */
        ++artVersion;
        [self fadeToCover:nullptr];
    }
    if (current.has_value() != activeTrack.has_value() ||
        (current && (current->Id() != activeTrack->Id() || current->Title() != activeTrack->Title() ||
                     current->Genre() != activeTrack->Genre() || current->Artist() != activeTrack->Artist() ||
                     current->Album() != activeTrack->Album()))) {
        activeTrack = std::move(current);
        if (activeTrack) {
            NSMutableAttributedString *details = [NSMutableAttributedString new];
            appendMetadata(details, credits, @"by ", Text(activeTrack->Artist()));
            appendMetadata(details, credits, @"from the album ", Text(activeTrack->Album()));
            credits.attributedStringValue = details;
        } else {
            credits.stringValue = @"";
        }
        tracks.needsDisplay = YES;
        for (NSTableView *pane in panes) {
            pane.needsDisplay = YES;
        }
    } else if (loading == loadingTrack) {
        return;
    }

    credits.hidden = !active;
    loadingTrack = loading;
    NSMutableAttributedString *title = [NSMutableAttributedString new];
    if (activeTrack) {
        appendMetadata(title, song, loading ? @"loading " : @"now playing ", Text(activeTrack->Title()));
    }
    if (title.length) {
        song.attributedStringValue = title;
    } else {
        song.stringValue = loading ? @"Loading…" : @"Nothing playing";
        song.font = [NSFont systemFontOfSize:13];
    }
}
- (void)updateTransport {
    if (!playback || closing) {
        return;
    }
    auto playbackState = playback->State();
    const auto state = playbackState ? playbackState->transport_state : MC_PLAYBACK_STOPPED;
    BOOL playing = state == MC_PLAYBACK_PLAYING;
    [self displayTrack:state stream:playbackState ? playbackState->stream : MC_PLAYBACK_STREAM_STOPPED];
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
    const auto repeat = playbackState ? playbackState->repeat : MC_PLAYBACK_REPEAT_OFF;
    const bool muted = playbackState && playbackState->muted;
    playButton.image = ThemeIcon(playing ? @"media-playback-pause" : @"media-playback-start");
    shuffleButton.state = playbackState && playbackState->shuffled;
    repeatButton.state = repeat != MC_PLAYBACK_REPEAT_OFF;
    repeatButton.image = ThemeIcon(repeat == MC_PLAYBACK_REPEAT_TRACK ? @"media-playlist-repeat-song"
                                                                      : @"media-playlist-repeat");
    muteButton.state = muted;
    muteButton.image = ThemeIcon(muted ? @"audio-volume-muted" : @"audio-volume-high");
    if (!playbackState) {
        return;
    }
    volume.doubleValue = playbackState->volume;
    volumePercent.stringValue = [NSString stringWithFormat:@"%.0f%%", playbackState->volume * 100];
    [self displayTime:*playbackState];
}
- (void)updateArt {
    const auto token = ++artVersion;
    if (!playback || closing || (!activeTrack && !loadingTrack)) {
        return;
    }
    /* gapless changes can skip the stopped state entirely. */
    [self fadeToCover:nullptr];
    try {
        auto ref = playback->CurrentTrack();
        if (!ref) {
            return;
        }
        auto origin = std::make_shared<api::Library>(ref->Origin());
        ref->Read(*core, {MC_TRACK_FIELD_THUMBNAIL_ID},
                  [self, origin, token](mc_result r, api::TrackPage page, std::string_view) {
                      if (closing || token != artVersion || r != MC_OK || !page.Size()) {
                          return;
                      }
                      auto value = page.Track(0).Value(MC_TRACK_FIELD_THUMBNAIL_ID);
                      int64_t id = 0;
                      if (value.empty() ||
                          std::from_chars(value.data(), value.data() + value.size(), id).ec != std::errc{} ||
                          id <= 0) {
                          [self displayArtwork:nil];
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
                              if (read->owner->artVersion != read->token ||
                                  (result != MC_OK && result != MC_ERROR_NOT_FOUND)) {
                                  return;
                              }
                              NSImage *image = nil;
                              if (result == MC_OK && bytes.length && bytes.length <= 32 * 1024 * 1024) {
                                  image = [[NSImage alloc] initWithData:[NSData dataWithBytes:bytes.data
                                                                                       length:bytes.length]];
                              }
                              [read->owner displayArtwork:image];
                          },
                          state.get(), &request);
                      if (r == MC_OK) {
                          state.release();
                      } else if (r == MC_ERROR_NOT_FOUND) {
                          [self displayArtwork:nil];
                      }
                  });
    } catch (const api::Error &error) {
        [self report:error.Result()];
    }
}
- (void)rescan:(id)sender {
    if (indexer && ![self browsingRemote]) {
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
                      if (r != NSModalResponseOK || [self browsingRemote]) {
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
    auto result = core->SelectLibrary(MC_LIBRARY_LOCAL);
    if (result != MC_OK) {
        libraryChoice.selectedSegment = [self browsingRemote] ? 1 : 0;
        [self report:result];
        return;
    }
    [NSUserDefaults.standardUserDefaults setBool:NO forKey:@"RemoteLibrarySelected"];
    /* the queue may still need the remote session while we browse local tracks. */
    [self loadLibrary];
}
- (void)serverSettings:(id)sender {
    [self showServerDialog:nil];
}
- (void)showServerDialog:(NSString *)error {
    if (!core || closing) {
        return;
    }
    ++connectionGeneration;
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
    /* only fill the saved password for the saved server. validating the
    same endpoint again must leave a newly typed password alone. */
    auto endpoint = ^{
        return @[ host.stringValue.lowercaseString, @(ws.integerValue), @(tls.state) ];
    };
    NSArray *savedEndpoint = endpoint();
    const NSInteger savedAudioPort = http.integerValue;
    __block NSArray *previous = nil;
    form.restorePassword = ^{
        NSArray *current = endpoint();
        if (![current isEqual:previous]) {
            password.stringValue =
                [current isEqual:savedEndpoint] ? ([prefs stringForKey:@"ServerPassword"] ?: @"") : @"";
            previous = current;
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
    if (error.length) {
        status.stringValue = error;
        alert.informativeText = error;
    }
    alert.accessoryView = form;
    ask(alert, window, ^{
        if (!host.stringValue.length || ws.integerValue < 1 || ws.integerValue > 65535 ||
            http.integerValue < 1 || http.integerValue > 65535) {
            [self presentError:@"Enter a host and valid ports (1–65535)."];
            return;
        }
        [form endpointChanged:nil];
        if (![endpoint() isEqual:savedEndpoint] || http.integerValue != savedAudioPort ||
            ![password.stringValue isEqual:([prefs stringForKey:@"ServerPassword"] ?: @"")]) {
            remoteSettingsChanged = true;
        }
        [prefs setObject:host.stringValue forKey:@"ServerHost"];
        if (password.stringValue.length) {
            [prefs setObject:password.stringValue forKey:@"ServerPassword"];
        } else {
            [prefs removeObjectForKey:@"ServerPassword"];
        }
        [prefs setObject:ws.stringValue forKey:@"WebSocketPort"];
        [prefs setObject:http.stringValue forKey:@"AudioPort"];
        [prefs setBool:tls.state == NSControlStateValueOn forKey:@"ServerTLS"];
        [prefs setBool:server.state == NSControlStateValueOn forKey:@"RemotePlayback"];
        [self connectServer:nil];
    });
}
- (void)selectRemoteSession:(const std::shared_ptr<api::RemoteSession> &)session {
    try {
        auto remoteLibrary = session->OpenLibrary();
        NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
        auto destination = [prefs boolForKey:@"RemotePlayback"]
                               ? core->ConfigurePlaybackDestination(remoteLibrary)
                               : core->ConfigurePlaybackDestination(MC_PLAYBACK_DESTINATION_LOCAL);
        if (destination != MC_OK) {
            [self showServerDialog:Text(api::Error(destination).what())];
            return;
        }
        core->SetLibrary(remoteLibrary);
        remote = session;
        remoteSettingsChanged = false;
        [prefs setBool:YES forKey:@"RemoteLibrarySelected"];
        [self loadLibrary];
    } catch (const api::Error &error) {
        [self showServerDialog:Text(error.what())];
    }
}
- (void)connectServer:(id)sender {
    if (!core || closing) {
        return;
    }
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    NSString *host = [prefs stringForKey:@"ServerHost"];
    if (!host.length) {
        [self showServerDialog:nil];
        return;
    }

    const auto ticket = ++connectionGeneration;
    if (remote && !remoteSettingsChanged && remote->State() == MC_REMOTE_CONNECTED) {
        [self selectRemoteSession:remote];
        return;
    }
    NSInteger ws = [prefs integerForKey:@"WebSocketPort"];
    NSInteger http = [prefs integerForKey:@"AudioPort"];
    if (ws < 0 || ws > 65535 || http < 0 || http > 65535) {
        [self showServerDialog:@"Enter valid ports (1–65535)."];
        return;
    }
    mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
    options.host = host.UTF8String;
    options.password = ([prefs stringForKey:@"ServerPassword"] ?: @"").UTF8String;
    options.websocket_port = ws;
    options.http_port = http;
    options.websocket_tls = options.http_tls = [prefs boolForKey:@"ServerTLS"];
    status.stringValue = @"Connecting…";
    try {
        auto candidate = std::make_shared<api::RemoteSession>(options);
        candidate->Connect(
            *core, [self, candidate, ticket](mc_result r, mc_remote_state, std::string_view detail) {
                if (ticket != connectionGeneration || closing) {
                    return;
                }
                if (r != MC_OK) {
                    [self showServerDialog:detail.empty() ? @"Could not connect to the server." : Text(detail)];
                    return;
                }
                [self selectRemoteSession:candidate];
            });
    } catch (const api::Error &error) {
        [self showServerDialog:Text(error.what())];
    }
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
        visualizerButton.state = !visible;
        if (!visible) {
            /* the plugin window can close itself. check its visibility only while it is open. */
            visualizerTimer = [NSTimer timerWithTimeInterval:0.2 repeats:YES block:^(NSTimer *timer) {
                bool open = false;
                if (mc_visualizer_is_visible(core->Get(), &open) == MC_OK && !open) {
                    visualizerButton.state = NSControlStateValueOff;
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
