#import "Browser.h"

namespace {
constexpr CGFloat ratingSlotMaxWidth = 14;
constexpr NSTimeInterval scrollIdleDelay = 0.65;
constexpr CGFloat selectionBandPixels = 12;
constexpr CGFloat playlistIndent = 12;
constexpr CGFloat iconGap = 4;
constexpr CGFloat rowHeight = 18;
constexpr CGFloat sidebarRowHeight = 26;
constexpr CGFloat searchVerticalInset = 5;
constexpr CGFloat columnMinWidth = 42;
constexpr CGFloat initialSidebarWidth = 150, initialCategoryWidth = 180;
constexpr NSSize cellSpacing = {4, 1};
constexpr CGFloat titleWidth = 232, albumWidth = 147, artistWidth = 146;
constexpr CGFloat genreWidth = 78, ratingWidth = 67, durationWidth = 52;
constexpr CGFloat zoomIncrement = 0.1;
constexpr NSInteger minimumZoomStep = -3, maximumZoomStep = 5;
constexpr CGFloat sidebarFraction = 0.17, categoryFraction = 0.19;
constexpr CGFloat minimumCategoryHeight = 96;
constexpr CGFloat summaryHeight = 26;
constexpr CGFloat offlineMargin = 24, reconnectSpacing = 14;
constexpr NSRect initialFrame = {{100, 100}, {1002, 650}};
constexpr NSSize minimumWindowSize = {660, 400};
constexpr NSSize initialTableSize = {220, 200};
} // namespace

@interface BrowserSplit : NSSplitView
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

static CGFloat ratingSlotWidth(NSRect frame) {
    return std::min(ratingSlotMaxWidth, NSWidth(frame) / MC_TRACK_RATING_MAX);
}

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

@interface TrackScrollView : NSScrollView {
    NSTrackingArea *pointerArea;
    BOOL pointerInside, interacting;
}
- (void)noteInteraction;
@end
@implementation TrackScrollView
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
}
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
               afterDelay:scrollIdleDelay
                  inModes:@[ NSRunLoopCommonModes ]];
}
- (void)scrollWheel:(NSEvent *)event {
    [self noteInteraction];
    [super scrollWheel:event];
}
@end

@interface TrackHeaderCell : NSTableHeaderCell
@end
@implementation TrackHeaderCell
- (void)drawWithFrame:(NSRect)frame inView:(NSView *)view {
    /* leave the native column divider and sort indicator to AppKit. */
    NSRect background = frame;
    background.size.width -= 1;
    [ThemeColor(@"surfaceAlt") setFill];
    NSRectFill(background);
    [super drawWithFrame:frame inView:view];
}
@end

static void drawPlaceholder(NSString *column, NSInteger index, NSRect frame, NSColor *text) {
    /* stable widths keep partially loaded pages from flickering during redraws. */
    CGFloat width;
    BOOL duration = [column isEqual:@"Time"];
    if ([column isEqual:@"#"]) {
        width = 14;
    } else if ([column isEqual:@"Rating"]) {
        width = 52;
    } else if (duration) {
        width = 35;
    } else if ([column isEqual:@"Title"]) {
        width = 48 + index % 7 * 9;
    } else if ([column isEqual:@"Artist"]) {
        width = 26 + (index + 2) % 5 * 8;
    } else {
        width = 30 + (index + 4) % 5 * 9;
    }
    constexpr CGFloat height = 5, inset = 2;
    width = std::min(width, NSWidth(frame) - 2 * inset);
    if (width <= 0) {
        return;
    }
    CGFloat x = duration ? NSMaxX(frame) - width - inset : NSMinX(frame) + inset;
    NSRect pill = NSMakeRect(x, floor(NSMidY(frame) - height / 2), width, height);
    [[text colorWithAlphaComponent:0.25] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:pill xRadius:height / 2 yRadius:height / 2] fill];
}

@interface ListTable : NSTableView
@end
@implementation ListTable
- (void)drawRow:(NSInteger)row clipRect:(NSRect)clip {
    /* playback takes precedence over selection without changing the selected rows. */
    BOOL playing = [(Browser *)self.dataSource isPlayingRow:row inTable:self];
    BOOL category = self.numberOfColumns == 1;
    BOOL selected = (!category || row != 0) && [self isRowSelected:row];
    NSString *surface = !category && row % 2 ? @"surfaceAlt" : @"surface";
    /* resolve the library and read the cached metadata once for the entire row. */
    auto track = category ? TrackRow{} : [(Browser *)self.dataSource trackRow:row];
    NSColor *background = ThemeColor(playing ? @"playing" : selected ? @"selection" : surface);
    bool unavailable = track.Unavailable();
    if (unavailable && !playing && !selected) {
        background = [background blendedColorWithFraction:.14 ofColor:NSColor.systemRedColor] ?: background;
    }
    [background setFill];
    NSColor *text = ThemeColor(playing ? @"playingText" : selected ? @"selectionText" : @"foreground");
    NSRect rect = [self rectOfRow:row];
    NSRectFill(rect);
    if (playing && selected) {
        [ThemeColor(@"playingText") setFill];
        NSFrameRectWithWidth(rect, 1);
    }
    for (NSInteger column = 0; column < self.numberOfColumns; ++column) {
        NSRect frame = [self frameOfCellAtColumn:column row:row];
        if (!NSIntersectsRect(frame, clip)) {
            continue;
        }
        NSTableColumn *field = self.tableColumns[column];
        id value = category ? [self.dataSource tableView:self objectValueForTableColumn:field row:row]
                            : track.Value(field.identifier);
        /* keep the library name visible. disconnected rows have a text fallback for accessibility. */
        bool loading = category ? row > 0 : !track.item;
        bool placeholder =
            unavailable ? ![field.identifier isEqual:@"Library"] : loading && [value isEqual:@""];
        if (placeholder) {
            drawPlaceholder(field.identifier, row, frame, text);
            continue;
        }
        NSTextFieldCell *cell = [field.dataCell copy];
        cell.objectValue = value;
        if (category) {
            [self.delegate tableView:self willDisplayCell:cell forTableColumn:field row:row];
        }
        if (playing) {
            cell.font = [NSFont boldSystemFontOfSize:cell.font.pointSize];
        }
        cell.highlighted = NO;
        cell.backgroundStyle = NSBackgroundStyleNormal;
        cell.textColor = text;
        [cell drawWithFrame:frame inView:self];
    }
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger column = [self columnAtPoint:point], row = [self rowAtPoint:point];
    /* All is an action. handle the click before AppKit starts tracking a selection. */
    if (row == 0 && !(event.modifierFlags & NSEventModifierFlagControl) &&
        [(Browser *)self.dataSource resetFiltersFromCategory:self])
    {
        [self.window makeFirstResponder:self];
        return;
    }
    if (row >= 0 && column >= 0 && [self.tableColumns[column].identifier isEqual:@"Rating"] &&
        !(event.modifierFlags & NSEventModifierFlagControl)) {
        NSRect frame = [self frameOfCellAtColumn:column row:row];
        CGFloat width = ratingSlotWidth(frame);
        CGFloat offset = point.x - NSMinX(frame);
        if (event.clickCount == 1 && offset >= 0 && offset < MC_TRACK_RATING_MAX * width) {
            [(Browser *)self.dataSource clickRating:1 + NSInteger(offset / width) row:row];
        }
        return;
    }
    [super mouseDown:event];
}
- (void)keyDown:(NSEvent *)event {
    if ([self.enclosingScrollView isKindOfClass:TrackScrollView.class]) {
        [(TrackScrollView *)self.enclosingScrollView noteInteraction];
        Browser *app = (Browser *)self.dataSource;
        NSString *key = event.charactersIgnoringModifiers;
        if (!(event.modifierFlags &
              (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption))) {
            if ([key isEqual:@"\x7f"] || [key isEqual:@"\b"] ||
                (key.length == 1 && [key characterAtIndex:0] == NSDeleteFunctionKey)) {
                [app removeRows:nil];
                return;
            }
            if ([key isEqual:@"\r"] || [key isEqual:@"\x03"]) {
                [app playSelection:nil];
                return;
            }
        }
    }
    if (![(Browser *)self.dataSource handleCategoryKeyInTable:self event:event]) {
        [super keyDown:event];
    }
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

@interface LibrarySearch : NSSearchField
@end

@implementation LibrarySearch
- (BOOL)becomeFirstResponder {
    [(Browser *)self.delegate prepareForSearch];
    return [super becomeFirstResponder];
}
- (void)mouseDown:(NSEvent *)event {
    /* clicking inside the field can start editing directly through the field editor. */
    [(Browser *)self.delegate prepareForSearch];
    [super mouseDown:event];
}
@end

@interface SourceTable : ListTable <NSTableViewDelegate> {
    NSInteger hoveredRow;
    NSTrackingArea *hoverArea;
}
@end
@implementation SourceTable
- (void)draggingExited:(id<NSDraggingInfo>)sender {
    [(Browser *)self.dataSource setQueueDropTarget:NO];
    [super draggingExited:sender];
}
/* only the sidebar has variable heights. keep the large track and category tables on the fixed-height path. */
- (CGFloat)tableView:(NSTableView *)table heightOfRow:(NSInteger)row {
    return row == carbon::searchRow ? carbon::searchHeight + 2 * searchVerticalInset : sidebarRowHeight;
}
- (BOOL)tableView:(NSTableView *)table shouldSelectRow:(NSInteger)row {
    return [(Browser *)self.dataSource tableView:table shouldSelectRow:row];
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    [(Browser *)self.dataSource tableViewSelectionDidChange:note];
}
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
    BOOL hover = !heading && entry.kind != SourcePaneRow::Pending && entry.kind != SourcePaneRow::Search &&
                 row == hoveredRow;
    CGFloat bandWidth = [self convertSizeFromBacking:NSMakeSize(selectionBandPixels, 0)].width;
    NSRect rect = [self rectOfRow:row];
    BOOL glass = CarbonLiquidGlass();
    if (!glass) {
        [ThemeColor(heading ? @"panel" : selected ? @"surface" : hover ? @"hover" : @"background") setFill];
        NSRectFill(rect);
    }
    if (entry.kind == SourcePaneRow::Queue && app.queueDropTarget) {
        NSColor *accent = ThemeColor(@"accent");
        [[accent colorWithAlphaComponent:.22] setFill];
        NSRectFillUsingOperation(rect, NSCompositingOperationSourceOver);
        [accent setFill];
        NSFrameRectWithWidth(rect, 2);
    } else if (glass && (selected || hover)) {
        DrawGlassHighlight(NSInsetRect(rect, 5, 1), selected);
    } else if (selected || hover) {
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
    CGFloat left = glass ? 12 : heading ? 8 : bandWidth + iconGap;
    if (entry.indented) {
        left += playlistIndent;
    }
    if (entry.icon) {
        [ThemeIcon(entry.icon) drawInRect:NSMakeRect(left, floor(NSMidY(rect)) - carbon::iconSize / 2,
                                                     carbon::iconSize, carbon::iconSize)
                                 fromRect:NSZeroRect
                                operation:NSCompositingOperationSourceOver
                                 fraction:1
                           respectFlipped:YES
                                    hints:nil];
        left += carbon::iconSize + iconGap;
    }
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{
        NSFontAttributeName : heading || selected ? [NSFont boldSystemFontOfSize:carbon::bodyFontSize]
                                                  : [NSFont systemFontOfSize:carbon::bodyFontSize],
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
    NSTableView *table = [[tableClass alloc] initWithFrame:NSRect{NSZeroPoint, initialTableSize}];
    table.focusRingType = NSFocusRingTypeNone;
    table.style = NSTableViewStylePlain;
    table.rowHeight = rowHeight;
    table.intercellSpacing = cellSpacing;
    table.delegate = app;
    table.dataSource = app;
    table.backgroundColor = ThemeColor(@"surface");
    table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    table.allowsMultipleSelection = YES;
    table.allowsColumnResizing = YES;
    table.columnAutoresizingStyle =
        headers.count > 1 ? NSTableViewNoColumnAutoresizing : NSTableViewFirstColumnOnlyAutoresizingStyle;
    table.usesAutomaticRowHeights = NO;
    for (NSUInteger i = 0; i < headers.count; ++i) {
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:headers[i]];
        Class cellClass = [headers[i] isEqual:@"Rating"] ? RatingCell.class : CenteredListCell.class;
        NSTextFieldCell *cell = [[cellClass alloc] initTextCell:@""];
        cell.font = [NSFont systemFontOfSize:carbon::bodyFontSize];
        cell.lineBreakMode = NSLineBreakByTruncatingTail;
        cell.usesSingleLineMode = YES;
        column.dataCell = cell;
        column.title = headers[i];
        column.width = widths[i].doubleValue;
        column.minWidth = columnMinWidth;
        [table addTableColumn:column];
    }
    Class scrollClass = headers.count > 1 ? TrackScrollView.class : NSScrollView.class;
    NSScrollView *scroll = [[scrollClass alloc] initWithFrame:table.frame];
    scroll.borderType = NSNoBorder;
    scroll.backgroundColor = table.backgroundColor;
    scroll.documentView = table;
    scroll.hasVerticalScroller = YES;
    scroll.focusRingType = NSFocusRingTypeNone;
    scroll.hasHorizontalScroller = NO;

    scroll.autohidesScrollers = YES;
    return scroll;
}

/* keep the controls in place when the effect changes. the backdrop travels
with its pane when the user drags it into a separate window. */
static NSVisualEffectView *addBackdrop(NSView *pane, NSView *content) {
    NSVisualEffectView *backdrop = [[NSVisualEffectView alloc] initWithFrame:pane.bounds];
    backdrop.material = NSVisualEffectMaterialSidebar;
    backdrop.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    backdrop.state = NSVisualEffectStateActive;
    backdrop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [pane addSubview:backdrop];

    content.translatesAutoresizingMaskIntoConstraints = NO;
    [pane addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.leadingAnchor constraintEqualToAnchor:pane.leadingAnchor],
        [content.trailingAnchor constraintEqualToAnchor:pane.trailingAnchor],
        [content.topAnchor constraintEqualToAnchor:pane.topAnchor],
        [content.bottomAnchor constraintEqualToAnchor:pane.bottomAnchor]
    ]];
    return backdrop;
}

@interface ScaledContent : NSView
@property(nonatomic) NSInteger zoomStep;
@property(nonatomic, strong) NSLayoutConstraint *documentWidth;
@property(nonatomic, strong) NSLayoutConstraint *documentHeight;
@end

@implementation ScaledContent
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    CGFloat scale = 1 + _zoomStep * zoomIncrement;
    [self setBoundsSize:NSMakeSize(size.width / scale, size.height / scale)];
    self.documentWidth.constant = NSWidth(self.bounds);
    self.documentHeight.constant = NSHeight(self.bounds);
}
- (void)setZoomStep:(NSInteger)step {
    _zoomStep = std::clamp(step, minimumZoomStep, maximumZoomStep);
    [self setFrameSize:self.frame.size];
}
@end

@implementation Browser (Window)
- (void)zoomInterface:(NSMenuItem *)sender {
    ScaledContent *content = (ScaledContent *)window.contentView;
    NSSize logicalSize = content.bounds.size;
    content.zoomStep = sender.tag ? content.zoomStep + sender.tag : 0;
    if (!(window.styleMask & NSWindowStyleMaskFullScreen)) {
        CGFloat scale = 1 + content.zoomStep * zoomIncrement;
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
- (void)equalizeCategories {
    [window layoutIfNeeded];
    NSUInteger count = categories.arrangedSubviews.count;
    for (NSUInteger i = 1; i < count; ++i) {
        [categories setPosition:NSWidth(categories.bounds) * i / count ofDividerAtIndex:i - 1];
    }
}
- (void)resetPaneSizes {
    [window layoutIfNeeded];
    [horizontal setPosition:round(NSWidth(root.bounds) * sidebarFraction) ofDividerAtIndex:0];
    [vertical setPosition:round(NSHeight(root.bounds) * categoryFraction) ofDividerAtIndex:0];
}
- (void)buildWindow {
    window = [[NSWindow alloc] initWithContentRect:initialFrame
                                         styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                   NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    /* the close animation would stall while audio fades on exit. */
    window.animationBehavior = NSWindowAnimationBehaviorNone;
    window.title = @"musikcube";
    window.backgroundColor = ThemeColor(@"background");
    window.minSize = minimumWindowSize;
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
    transport = [NSView new];
    playbackBackdrop = addBackdrop(transport, transportContent);

    libraryBar = [self buildLibraryBar];
    NSView *tabPane = [NSView new];
    tabBackdrop = addBackdrop(tabPane, libraryBar);
    [root addArrangedSubview:tabPane];
    [tabPane.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;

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
        [connectionMessage.widthAnchor constraintEqualToAnchor:horizontal.widthAnchor
                                                      constant:-2 * offlineMargin],
        [reconnectButton.centerXAnchor constraintEqualToAnchor:connectionMessage.centerXAnchor],
        [reconnectButton.topAnchor constraintEqualToAnchor:connectionMessage.bottomAnchor
                                                  constant:reconnectSpacing]
    ]];

    NSScrollView *side = tablePane(self, @[ @"Sources" ], @[ @(initialSidebarWidth) ]);
    sidebar = side.documentView;
    sidebar.rowHeight = sidebarRowHeight;
    sidebar.delegate = (SourceTable *)sidebar;
    sidebar.intercellSpacing = NSZeroSize;
    sidebar.allowsMultipleSelection = NO;
    sidebar.usesAlternatingRowBackgroundColors = NO;
    sideView = [[NSView alloc] initWithFrame:side.frame];
    sidebarBackdrop = addBackdrop(sideView, side);
    search = [LibrarySearch new];
    search.placeholderString = @"Search music";
    search.delegate = self;
    search.controlSize = NSControlSizeRegular;
    search.bezelStyle = NSTextFieldRoundedBezel;
    search.autoresizingMask = NSViewWidthSizable;
    [sidebar addSubview:search];
    for (NSUInteger i = 0; i < 2; ++i) {
        NSButton *add = [NSButton buttonWithImage:ThemeIcon(@"list-add")
                                           target:self
                                           action:@selector(choosePlaylistType:)];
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
    [horizontal addArrangedSubview:sideView];
    vertical = [BrowserSplit new];
    vertical.vertical = NO;
    vertical.dividerStyle = NSSplitViewDividerStyleThin;
    [horizontal addArrangedSubview:vertical];
    categories = [BrowserSplit new];
    categories.vertical = YES;
    categories.dividerStyle = NSSplitViewDividerStyleThin;
    NSMutableArray *tables = [NSMutableArray array];
    for (NSString *name in @[ @"Genre", @"Artist", @"Album" ]) {
        NSScrollView *view = tablePane(self, @[ name ], @[ @(initialCategoryWidth) ]);
        [categories addArrangedSubview:view];
        [tables addObject:view.documentView];
    }
    panes = tables;
    [vertical addArrangedSubview:categories];
    categoryMinimum = [categories.heightAnchor constraintGreaterThanOrEqualToConstant:minimumCategoryHeight];
    categoryMinimum.active = YES;
    NSLayoutConstraint *browseHeight = [categories.heightAnchor constraintEqualToAnchor:root.heightAnchor
                                                                             multiplier:categoryFraction];
    /* the initial height must yield to the split view's saved or dragged position. */
    browseHeight.priority = NSLayoutPriorityDefaultLow - 1;
    browseHeight.active = YES;
    NSScrollView *list =
        tablePane(self, @[ @"#", @"Title", @"Library", @"Album", @"Artist", @"Genre", @"Rating", @"Time" ], @[
            @(columnMinWidth), @(titleWidth), @(genreWidth), @(albumWidth), @(artistWidth), @(genreWidth),
            @(ratingWidth), @(durationWidth)
        ]);
    tracks = list.documentView;
    tracks.allowsColumnReordering = YES;
    tracks.autosaveName = @"CarbonTracks";
    tracks.autosaveTableColumns = YES;
    [tracks tableColumnWithIdentifier:@"Library"].hidden = YES;
    tracks.target = self;
    tracks.doubleAction = @selector(playSelection:);
    for (NSTableColumn *column in tracks.tableColumns) {
        TrackHeaderCell *header = [[TrackHeaderCell alloc] initTextCell:column.title];
        header.attributedStringValue = [[NSAttributedString alloc]
            initWithString:column.title
                attributes:@{NSForegroundColorAttributeName : ThemeColor(@"foreground")}];
        if ([column.identifier isEqual:@"Time"]) {
            header.alignment = NSTextAlignmentRight;
            [column.dataCell setAlignment:NSTextAlignmentRight];
        }
        column.headerCell = header;
        column.sortDescriptorPrototype = [NSSortDescriptor sortDescriptorWithKey:column.identifier
                                                                       ascending:YES];
    }
    NSStackView *trackPane = [NSStackView new];
    trackPane.orientation = NSUserInterfaceLayoutOrientationVertical;
    trackPane.distribution = NSStackViewDistributionFill;
    trackPane.spacing = 0;
    status = [NSTextField labelWithString:@"Opening library…"];
    status.textColor = ThemeColor(@"foreground");
    status.alignment = NSTextAlignmentCenter;
    status.font = [NSFont systemFontOfSize:carbon::bodyFontSize weight:NSFontWeightMedium];
    summaryPanel = [NSView new];

    status.translatesAutoresizingMaskIntoConstraints = NO;
    [summaryPanel addSubview:status];
    [status.centerXAnchor constraintEqualToAnchor:summaryPanel.centerXAnchor].active = YES;
    [status.centerYAnchor constraintEqualToAnchor:summaryPanel.centerYAnchor].active = YES;
    [summaryPanel.heightAnchor constraintEqualToConstant:summaryHeight].active = YES;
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
    [self applyLiquidGlass];
    [self resetPaneSizes];
    vertical.autosaveName = @"CarbonBrowser";
    categories.autosaveName = @"CarbonCategories";
    [vertical setHoldingPriority:NSLayoutPriorityDragThatCannotResizeWindow - 1 forSubviewAtIndex:0];
    ShowWindow(window);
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
