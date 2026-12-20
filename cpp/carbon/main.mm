#import "Browser.h"

@interface BrowserSplit : NSSplitView {
    NSMapTable<NSView *, NSLayoutConstraint *> *userSizes;
}
@end
@implementation BrowserSplit
- (NSView *)hitTest:(NSPoint)point {
    NSPoint p = [self convertPoint:point fromView:self.superview];
    if (NSPointInRect(p, self.bounds)) {
        CGFloat coordinate = self.vertical ? p.x : p.y;
        for (NSUInteger i = 0; i + 1 < self.arrangedSubviews.count; ++i) {
            NSView *pane = self.arrangedSubviews[i];
            CGFloat edge = self.vertical ? NSMaxX(pane.frame) : NSMaxY(pane.frame);
            if (!pane.hidden && !self.arrangedSubviews[i + 1].hidden && coordinate >= edge &&
                coordinate < edge + self.dividerThickness) {
                return self;
            }
        }
    }
    return [super hitTest:point];
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    return YES;
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint start = [self convertPoint:event.locationInWindow fromView:nil];
    CGFloat coord = self.vertical ? start.x : start.y;
    for (NSUInteger i = 0; i + 1 < self.arrangedSubviews.count; ++i) {
        NSView *before = self.arrangedSubviews[i], *after = self.arrangedSubviews[i + 1];
        CGFloat edge = self.vertical ? NSMaxX(before.frame) : NSMaxY(before.frame);
        if (before.hidden || after.hidden || coord < edge || coord > edge + self.dividerThickness) {
            continue;
        }
        CGFloat offset = coord - edge;
        while (true) {
            NSEvent *next =
                [self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp];
            NSPoint point = [self convertPoint:next.locationInWindow fromView:nil];
            CGFloat value = (self.vertical ? point.x : point.y) - offset;
            CGFloat minimum = [self minPossiblePositionOfDividerAtIndex:i],
                    maximum = [self maxPossiblePositionOfDividerAtIndex:i];
            CGFloat position = std::clamp(value, minimum, maximum);
            if (!userSizes) {
                userSizes = [NSMapTable weakToStrongObjectsMapTable];
            }
            NSLayoutConstraint *size = [userSizes objectForKey:before];
            CGFloat length = position - (self.vertical ? NSMinX(before.frame) : NSMinY(before.frame));
            if (!size) {
                size = [(self.vertical ? before.widthAnchor
                                       : before.heightAnchor) constraintEqualToConstant:length];
                size.priority = 999;
                [userSizes setObject:size forKey:before];
            }
            size.constant = length;
            size.active = YES;
            [self setPosition:position ofDividerAtIndex:i];
            [self.window layoutIfNeeded];
            if (next.type == NSEventTypeLeftMouseUp) {
                break;
            }
        }
        return;
    }
    [super mouseDown:event];
}
- (CGFloat)dividerThickness {
    return 6;
}
- (void)drawDividerInRect:(NSRect)rect {
    [ThemeColor(@"background") setFill];
    NSRectFill(rect);
    NSRect line = rect;
    if (self.vertical) {
        line.origin.x = floor(NSMidX(rect));
        line.size.width = 1;
    } else {
        line.origin.y = floor(NSMidY(rect));
        line.size.height = 1;
    }
    [ThemeColor(@"border") setFill];
    NSRectFill(line);
}
@end

@interface FrameStack : NSStackView
@end
@implementation FrameStack
- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    [self setNeedsDisplay:YES];
    for (NSView *child in self.subviews) {
        [child setNeedsDisplay:YES];
    }
}
@end

@interface CenteredListCell : NSTextFieldCell
@end
@implementation CenteredListCell
- (void)drawInteriorWithFrame:(NSRect)frame inView:(NSView *)view {
    CGFloat height = std::min(NSHeight(frame), ceil(self.cellSize.height));
    frame.origin.y = floor(NSMidY(frame) - height / 2);
    frame.size.height = height;
    [super drawInteriorWithFrame:frame inView:view];
}
@end

static CGFloat ratingSlotWidth(NSRect frame) { return std::min(14., NSWidth(frame) / 5); }

@interface RatingCell : NSTextFieldCell
@end
@implementation RatingCell
- (void)drawInteriorWithFrame:(NSRect)frame inView:(NSView *)view {
    NSAttributedString *value = self.attributedStringValue;
    CGFloat width = ratingSlotWidth(frame);
    for (NSUInteger i = 0; i < value.length; ++i) {
        NSAttributedString *glyph = [value attributedSubstringFromRange:NSMakeRange(i, 1)];
        NSSize size = glyph.size;
        [glyph drawAtPoint:NSMakePoint(NSMinX(frame) + (i + 0.5) * width - size.width / 2,
                                       NSMidY(frame) - size.height / 2)];
    }
}
@end

@interface ListScrollView : NSScrollView
- (void)setFocusBorderVisible:(BOOL)visible;
@end
@implementation ListScrollView
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center removeObserver:self name:NSWindowDidBecomeKeyNotification object:nil];
    [center removeObserver:self name:NSWindowDidResignKeyNotification object:nil];
    if (self.window) {
        for (NSString *name in @[ NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification ]) {
            [center addObserver:self selector:@selector(windowFocusChanged:) name:name object:self.window];
        }
    }
    [self setFocusBorderVisible:self.window.keyWindow && self.window.firstResponder == self.documentView];
}
- (void)windowFocusChanged:(NSNotification *)note {
    [self setFocusBorderVisible:[note.name isEqual:NSWindowDidBecomeKeyNotification] &&
                                self.window.firstResponder == self.documentView];
}
- (void)setFocusBorderVisible:(BOOL)visible {
    self.wantsLayer = YES;
    if (visible) {
        [self.effectiveAppearance performAsCurrentDrawingAppearance:^{
            self.layer.borderColor = NSColor.keyboardFocusIndicatorColor.CGColor;
        }];
    }
    self.layer.borderWidth = visible ? 1 : 0;
}
- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    if (self.layer.borderWidth > 0) {
        [self setFocusBorderVisible:YES];
    }
}
@end

@interface TrackScrollView : ListScrollView {
    NSTrackingArea *pointerArea;
    BOOL pointerInside, interacting;
}
- (void)noteInteraction;
@end
@implementation TrackScrollView
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (pointerArea) {
        [self removeTrackingArea:pointerArea];
    }
    pointerArea = [[NSTrackingArea alloc]
        initWithRect:NSZeroRect
             options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp | NSTrackingInVisibleRect
               owner:self
            userInfo:nil];
    [self addTrackingArea:pointerArea];
}
- (void)updateScroller {
    BOOL enabled = pointerInside || interacting;
    if (self.hasHorizontalScroller != enabled) {
        self.hasHorizontalScroller = enabled;
    }
}
- (void)windowFocusChanged:(NSNotification *)note {
    [super windowFocusChanged:note];
    pointerInside =
        self.window.keyWindow && NSPointInRect([self convertPoint:self.window.mouseLocationOutsideOfEventStream
                                                         fromView:nil],
                                               self.bounds);
    if (!self.window.keyWindow) {
        interacting = NO;
    }
    [self updateScroller];
}
- (void)mouseEntered:(NSEvent *)event {
    pointerInside = YES;
    [self updateScroller];
}
- (void)mouseExited:(NSEvent *)event {
    pointerInside = NO;
    [self updateScroller];
}
- (void)endInteraction {
    interacting = NO;
    [self updateScroller];
}
- (void)noteInteraction {
    interacting = YES;
    [self updateScroller];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(endInteraction) object:nil];
    [self performSelector:@selector(endInteraction)
               withObject:nil
               afterDelay:0.65
                  inModes:@[ NSRunLoopCommonModes ]];
}
- (void)scrollWheel:(NSEvent *)event {
    [self noteInteraction];
    [super scrollWheel:event];
}
@end

@interface ListTable : NSTableView
@end
@implementation ListTable
- (void)drawRow:(NSInteger)row clipRect:(NSRect)clip {
    if (![(Browser *)self.dataSource isPlayingRow:row inTable:self]) {
        [super drawRow:row clipRect:clip];
        return;
    }

    /* playback takes precedence over selection without changing the selected rows. */
    [ThemeColor(@"playing") setFill];
    NSRect rect = [self rectOfRow:row];
    NSRectFill(rect);
    if ([self isRowSelected:row]) {
        [ThemeColor(@"playingText") setFill];
        NSFrameRectWithWidth(rect, 1);
    }
    for (NSInteger column = 0; column < self.numberOfColumns; ++column) {
        NSRect frame = [self frameOfCellAtColumn:column row:row];
        if (!NSIntersectsRect(frame, clip)) {
            continue;
        }
        NSTextFieldCell *cell = [[self preparedCellAtColumn:column row:row] copy];
        cell.highlighted = NO;
        cell.backgroundStyle = NSBackgroundStyleNormal;
        cell.font = [NSFont boldSystemFontOfSize:cell.font.pointSize];
        cell.textColor = ThemeColor(@"playingText");
        [cell drawWithFrame:frame inView:self];
    }
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger column = [self columnAtPoint:point], row = [self rowAtPoint:point];
    if (row >= 0 && column >= 0 && [self.tableColumns[column].identifier isEqual:@"Rating"] &&
        !(event.modifierFlags & NSEventModifierFlagControl)) {
        NSRect frame = [self frameOfCellAtColumn:column row:row];
        CGFloat width = ratingSlotWidth(frame);
        CGFloat offset = point.x - NSMinX(frame);
        if (event.clickCount == 1 && offset >= 0 && offset < 5 * width) {
            [(Browser *)self.dataSource clickRating:1 + NSInteger(offset / width) row:row];
        }
        return;
    }
    [super mouseDown:event];
}
- (BOOL)becomeFirstResponder {
    BOOL accepted = [super becomeFirstResponder];
    if (accepted) {
        [(ListScrollView *)self.enclosingScrollView setFocusBorderVisible:self.window.keyWindow];
    }
    return accepted;
}
- (BOOL)resignFirstResponder {
    BOOL accepted = [super resignFirstResponder];
    if (accepted) {
        [(ListScrollView *)self.enclosingScrollView setFocusBorderVisible:NO];
    }
    return accepted;
}
- (void)keyDown:(NSEvent *)event {
    if ([self.enclosingScrollView isKindOfClass:TrackScrollView.class]) {
        [(TrackScrollView *)self.enclosingScrollView noteInteraction];
    }
    [super keyDown:event];
}
@end

@interface Browser (SidebarDrawing)
- (const SourcePaneRow *)sidebarEntryAtRow:(NSInteger)row;
@end

@implementation Browser (SidebarDrawing)
- (const SourcePaneRow *)sidebarEntryAtRow:(NSInteger)row {
    return row >= 0 && (size_t)row < sourcePaneRows.size() ? &sourcePaneRows[row] : nullptr;
}
@end

@interface SourceTable : ListTable {
    NSInteger hoveredRow;
    NSTrackingArea *hoverArea;
}
@end
@implementation SourceTable
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (hoverArea) {
        [self removeTrackingArea:hoverArea];
    }
    hoverArea = [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                             options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                                     NSTrackingActiveInActiveApp | NSTrackingInVisibleRect
                                               owner:self
                                            userInfo:nil];
    [self addTrackingArea:hoverArea];
    hoveredRow = -1;
}
- (void)mouseMoved:(NSEvent *)event {
    NSInteger next = [self rowAtPoint:[self convertPoint:event.locationInWindow fromView:nil]];
    if (next != hoveredRow) {
        if (hoveredRow >= 0) {
            [self setNeedsDisplayInRect:[self rectOfRow:hoveredRow]];
        }
        hoveredRow = next;
        if (next >= 0) {
            [self setNeedsDisplayInRect:[self rectOfRow:next]];
        }
    }
    [super mouseMoved:event];
}
- (void)mouseExited:(NSEvent *)event {
    if (hoveredRow >= 0) {
        [self setNeedsDisplayInRect:[self rectOfRow:hoveredRow]];
    }
    hoveredRow = -1;
}
- (void)drawRow:(NSInteger)row clipRect:(NSRect)clip {
    Browser *app = (Browser *)self.dataSource;
    const auto *item = [app sidebarEntryAtRow:row];
    if (!item) {
        return;
    }
    const auto &entry = *item;
    BOOL heading = entry.kind == SourcePaneRow::Heading, selected = [self isRowSelected:row];
    BOOL hover = !heading && entry.kind != SourcePaneRow::Pending && row == hoveredRow;
    CGFloat bandWidth = [self convertSizeFromBacking:NSMakeSize(16, 0)].width;
    NSRect rect = [self rectOfRow:row];
    [ThemeColor(heading ? @"panel" : selected ? @"surface" : hover ? @"hover" : @"background") setFill];
    NSRectFill(rect);
    if (selected || hover) {
        [ThemeColor(@"sidebarSelectionBorder") setFill];
        NSFrameRectWithWidth(rect, 1);
        if (selected) {
            [ThemeColor(@"accent") setFill];
            NSRectFill(NSMakeRect(NSMinX(rect), NSMinY(rect), bandWidth, NSHeight(rect)));
        }
    }
    if (entry.kind == SourcePaneRow::Search) {
        return;
    }
    NSString *title = entry.title;
    /* reserve the band on every selectable row so icons stay aligned when selection moves. */
    CGFloat left = heading ? 8 : bandWidth + 4;
    if (entry.indented) {
        left += 12;
    }
    if (entry.icon) {
        [ThemeIcon(entry.icon) drawInRect:NSMakeRect(left, floor(NSMidY(rect)) - 8, 16, 16)
                                 fromRect:NSZeroRect
                                operation:NSCompositingOperationSourceOver
                                 fraction:1
                           respectFlipped:YES
                                    hints:nil];
        left += 20;
    }
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{
        NSFontAttributeName : heading || selected ? [NSFont boldSystemFontOfSize:12]
                                                  : [NSFont systemFontOfSize:12],
        NSForegroundColorAttributeName : ThemeColor(@"foreground"),
        NSParagraphStyleAttributeName : style
    };
    CGFloat h = [title sizeWithAttributes:attrs].height;
    [title drawInRect:NSMakeRect(left, floor(NSMidY(rect) - h / 2), std::max(0., NSWidth(rect) - left - 4), h)
        withAttributes:attrs];
}
@end

static NSScrollView *tablePane(Browser *app, NSArray<NSString *> *headers, NSArray<NSNumber *> *widths) {
    Class tableClass = [headers.firstObject isEqual:@"Sources"] ? SourceTable.class : ListTable.class;
    NSTableView *table = [[tableClass alloc] initWithFrame:NSMakeRect(0, 0, 220, 200)];
    table.focusRingType = NSFocusRingTypeNone;
    table.style = NSTableViewStylePlain;
    table.rowHeight = 16;
    table.intercellSpacing = NSMakeSize(4, 1);
    table.delegate = app;
    table.dataSource = app;
    table.usesAlternatingRowBackgroundColors = YES;
    table.allowsMultipleSelection = YES;
    table.allowsColumnResizing = YES;
    table.columnAutoresizingStyle =
        headers.count > 1 ? NSTableViewNoColumnAutoresizing : NSTableViewFirstColumnOnlyAutoresizingStyle;
    table.usesAutomaticRowHeights = NO;
    for (NSUInteger i = 0; i < headers.count; ++i) {
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:headers[i]];
        Class cellClass = [headers[i] isEqual:@"Rating"] ? RatingCell.class : CenteredListCell.class;
        NSTextFieldCell *cell = [[cellClass alloc] initTextCell:@""];
        cell.font = [NSFont systemFontOfSize:12];
        cell.lineBreakMode = NSLineBreakByTruncatingTail;
        cell.usesSingleLineMode = YES;
        column.dataCell = cell;
        column.title = headers[i];
        column.width = widths[i].doubleValue;
        column.minWidth = 42;
        [table addTableColumn:column];
    }
    Class scrollClass = headers.count > 1 ? TrackScrollView.class : ListScrollView.class;
    NSScrollView *scroll = [[scrollClass alloc] initWithFrame:table.frame];
    scroll.borderType = NSBezelBorder;
    scroll.documentView = table;
    scroll.hasVerticalScroller = YES;
    scroll.focusRingType = NSFocusRingTypeNone;
    scroll.hasHorizontalScroller = NO;

    scroll.autohidesScrollers = YES;
    return scroll;
}

@interface ScaledContent : NSView
@property(nonatomic) NSInteger zoomStep;
@property(nonatomic, strong) NSLayoutConstraint *documentWidth;
@property(nonatomic, strong) NSLayoutConstraint *documentHeight;
@end

@implementation ScaledContent
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    CGFloat scale = 1 + _zoomStep * 0.1;
    [self setBoundsSize:NSMakeSize(size.width / scale, size.height / scale)];
    self.documentWidth.constant = NSWidth(self.bounds);
    self.documentHeight.constant = NSHeight(self.bounds);
}
- (void)setZoomStep:(NSInteger)step {
    _zoomStep = std::clamp(step, -3L, 5L);
    [self setFrameSize:self.frame.size];
}
@end

@implementation Browser (Window)
- (void)zoomInterface:(NSMenuItem *)sender {
    ScaledContent *content = (ScaledContent *)window.contentView;
    NSSize logicalSize = content.bounds.size;
    content.zoomStep = sender.tag ? content.zoomStep + sender.tag : 0;
    if (!(window.styleMask & NSWindowStyleMaskFullScreen)) {
        CGFloat scale = 1 + content.zoomStep * 0.1;
        NSRect target = [window frameRectForContentRect:NSMakeRect(0, 0, round(logicalSize.width * scale),
                                                                   round(logicalSize.height * scale))];
        NSScreen *screen = window.screen ?: NSScreen.mainScreen;
        NSRect available = screen.visibleFrame;
        target.size.width = std::clamp(target.size.width, std::min(window.minSize.width, NSWidth(available)),
                                       NSWidth(available));
        target.size.height = std::clamp(
            target.size.height, std::min(window.minSize.height, NSHeight(available)), NSHeight(available));
        target.origin.x =
            std::clamp(NSMinX(window.frame), NSMinX(available), NSMaxX(available) - NSWidth(target));
        target.origin.y = std::clamp(NSMaxY(window.frame) - NSHeight(target), NSMinY(available),
                                     NSMaxY(available) - NSHeight(target));
        [window setFrame:target display:YES];
    }
    [NSUserDefaults.standardUserDefaults setInteger:content.zoomStep forKey:@"CarbonZoomStep"];
}
- (void)buildWindow {
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 1002, 650)
                                         styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                   NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    /* the close animation would stall while audio fades on exit. */
    window.animationBehavior = NSWindowAnimationBehaviorNone;
    window.title = @"musikcube-carbon";
    window.backgroundColor = ThemeColor(@"background");
    window.minSize = NSMakeSize(660, 400);
    [window setFrameAutosaveName:@"CarbonLibraryWindow"];
    root = [FrameStack new];
    root.orientation = NSUserInterfaceLayoutOrientationVertical;
    root.alignment = NSLayoutAttributeLeading;
    root.spacing = 0;
    root.distribution = NSStackViewDistributionFill;
    root.detachesHiddenViews = NO;
    ScaledContent *content = [[ScaledContent alloc] initWithFrame:window.contentView.bounds];
    window.contentView = content;
    root.frame = content.bounds;
    root.translatesAutoresizingMaskIntoConstraints = NO;
    [content addSubview:root];
    content.documentWidth = [root.widthAnchor constraintEqualToConstant:NSWidth(content.bounds)];
    content.documentHeight = [root.heightAnchor constraintEqualToConstant:NSHeight(content.bounds)];
    [NSLayoutConstraint activateConstraints:@[
        content.documentWidth, content.documentHeight,
        [root.leadingAnchor constraintEqualToAnchor:content.leadingAnchor],
        [root.bottomAnchor constraintEqualToAnchor:content.bottomAnchor]
    ]];
    content.zoomStep = [NSUserDefaults.standardUserDefaults integerForKey:@"CarbonZoomStep"];
    [self buildTransport];
    libraryBar = [self buildLibraryBar];
    [root addArrangedSubview:libraryBar];
    [libraryBar.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    horizontal = [BrowserSplit new];
    horizontal.vertical = YES;
    horizontal.dividerStyle = NSSplitViewDividerStyleThin;
    [root addArrangedSubview:horizontal];
    [root addArrangedSubview:transport];
    [transport.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    [horizontal setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    [horizontal.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    /* keep the message in the library's space as the transport moves or the window resizes. */
    connectionMessage = [NSTextField wrappingLabelWithString:@""];
    connectionMessage.selectable = NO;
    connectionMessage.identifier = @"connectionMessage";
    connectionMessage.hidden = YES;
    connectionMessage.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:connectionMessage];

    reconnectButton = [NSButton buttonWithTitle:@"Reconnect" target:self action:@selector(reconnect:)];
    reconnectButton.identifier = @"reconnectButton";
    reconnectButton.hidden = YES;
    reconnectButton.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:reconnectButton];
    [NSLayoutConstraint activateConstraints:@[
        [connectionMessage.centerXAnchor constraintEqualToAnchor:horizontal.centerXAnchor],
        [connectionMessage.centerYAnchor constraintEqualToAnchor:horizontal.centerYAnchor],
        [connectionMessage.widthAnchor constraintEqualToAnchor:horizontal.widthAnchor constant:-48],
        [reconnectButton.centerXAnchor constraintEqualToAnchor:connectionMessage.centerXAnchor],
        [reconnectButton.topAnchor constraintEqualToAnchor:connectionMessage.bottomAnchor constant:14]
    ]];

    NSScrollView *side = tablePane(self, @[ @"Sources" ], @[ @150 ]);
    sidebar = side.documentView;
    sidebar.rowHeight = 26;
    sidebar.intercellSpacing = NSZeroSize;
    sidebar.allowsMultipleSelection = NO;
    sidebar.usesAlternatingRowBackgroundColors = NO;
    sidebar.backgroundColor = ThemeColor(@"background");
    search.frame = NSInsetRect([sidebar rectOfRow:3], 4, 0);
    search.autoresizingMask = NSViewWidthSizable;
    [sidebar addSubview:search];
    for (NSUInteger i = 0; i < 2; ++i) {
        NSButton *add = [NSButton buttonWithImage:ThemeIcon(@"list-add")
                                           target:self
                                           action:@selector(newPlaylist:)];
        add.bordered = NO;
        add.showsBorderOnlyWhileMouseInside = YES;
        add.autoresizingMask = NSViewMinXMargin;
        add.toolTip = i ? @"New source playlist" : @"New global playlist";
        [add setAccessibilityLabel:add.toolTip];
        add.hidden = YES;
        [sidebar addSubview:add];
        if (i) {
            sourcePlaylistAdd = add;
        } else {
            globalPlaylistAdd = add;
        }
    }
    [horizontal addArrangedSubview:side];
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(sidebarResized:)
                                               name:NSSplitViewDidResizeSubviewsNotification
                                             object:horizontal];
    vertical = [BrowserSplit new];
    vertical.vertical = NO;
    vertical.dividerStyle = NSSplitViewDividerStyleThin;
    [horizontal addArrangedSubview:vertical];
    categories = [BrowserSplit new];
    categories.vertical = YES;
    categories.dividerStyle = NSSplitViewDividerStyleThin;
    NSMutableArray *tables = [NSMutableArray array];
    for (NSString *name in @[ @"Genre", @"Artist", @"Album" ]) {
        NSScrollView *view = tablePane(self, @[ name ], @[ @180 ]);
        [categories addArrangedSubview:view];
        [tables addObject:view.documentView];
    }
    panes = tables;
    [vertical addArrangedSubview:categories];
    categoryMinimum = [categories.heightAnchor constraintGreaterThanOrEqualToConstant:96];
    categoryMinimum.active = YES;
    NSLayoutConstraint *browseHeight = [categories.heightAnchor constraintEqualToAnchor:root.heightAnchor
                                                                             multiplier:0.19];
    browseHeight.priority = NSLayoutPriorityDefaultLow;
    browseHeight.active = YES;
    NSScrollView *list = tablePane(self, @[ @"#", @"Title", @"Album", @"Artist", @"Genre", @"Rating", @"Time" ],
                                   @[ @42, @232, @147, @146, @78, @67, @52 ]);
    tracks = list.documentView;
    tracks.allowsColumnReordering = YES;
    tracks.autosaveName = @"CarbonTracks";
    tracks.autosaveTableColumns = YES;
    tracks.target = self;
    tracks.doubleAction = @selector(playSelection:);
    for (NSTableColumn *column in tracks.tableColumns) {
        column.sortDescriptorPrototype = [NSSortDescriptor sortDescriptorWithKey:column.identifier
                                                                       ascending:YES];
    }
    NSStackView *trackPane = [NSStackView new];
    trackPane.orientation = NSUserInterfaceLayoutOrientationVertical;
    trackPane.distribution = NSStackViewDistributionFill;
    trackPane.spacing = 0;
    status = [NSTextField labelWithString:@"Opening library…"];
    status.alignment = NSTextAlignmentCenter;
    status.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    summaryPanel = [NSView new];

    status.translatesAutoresizingMaskIntoConstraints = NO;
    [summaryPanel addSubview:status];
    [status.centerXAnchor constraintEqualToAnchor:summaryPanel.centerXAnchor].active = YES;
    [status.centerYAnchor constraintEqualToAnchor:summaryPanel.centerYAnchor].active = YES;
    [summaryPanel.heightAnchor constraintEqualToConstant:26].active = YES;
    [trackPane addArrangedSubview:summaryPanel];
    [summaryPanel.widthAnchor constraintEqualToAnchor:trackPane.widthAnchor].active = YES;
    [trackPane addArrangedSubview:list];
    [list.widthAnchor constraintEqualToAnchor:trackPane.widthAnchor].active = YES;
    [vertical addArrangedSubview:trackPane];
    list.contentView.postsBoundsChangedNotifications = YES;
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(viewportChanged:)
                                                 name:NSViewBoundsDidChangeNotification
                                               object:list.contentView];
    [window layoutIfNeeded];
    [horizontal setPosition:round(NSWidth(root.bounds) * 0.17) ofDividerAtIndex:0];
    [vertical setPosition:round(NSHeight(root.bounds) * 0.19) ofDividerAtIndex:0];
    horizontal.autosaveName = @"CarbonSources";
    vertical.autosaveName = @"CarbonBrowser";
    categories.autosaveName = @"CarbonCategories";
    [horizontal setHoldingPriority:NSLayoutPriorityDefaultHigh forSubviewAtIndex:0];
    [vertical setHoldingPriority:NSLayoutPriorityDefaultHigh forSubviewAtIndex:0];
    ShowWindow(window);
}
- (void)sidebarResized:(NSNotification *)note {
    if (sidebar.enclosingScrollView.window == window && !sidebar.enclosingScrollView.hidden) {
        buttonGridWidth.constant =
            std::clamp(NSWidth(sidebar.enclosingScrollView.frame) - transport.edgeInsets.left - 2, 96.,
                       std::max(96., NSWidth(root.bounds) * 0.5));
    }
}
- (void)viewportChanged:(NSNotification *)note {
    [rows updateViewport];
}
@end

#ifndef CARBON_TEST
int main(int argc, const char **argv) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        Browser *__attribute__((objc_precise_lifetime)) delegate = [Browser new];
        app.delegate = delegate;
        [app run];
        (void)delegate;
    }
    return 0;
}
#endif
