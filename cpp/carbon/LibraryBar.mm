#import "Browser.h"

static constexpr CGFloat tabPageInset = 4;
static constexpr CGFloat closeSize = 18;
static constexpr CGFloat tabHeight = 27;
static constexpr CGFloat tabFoot = 4;

static NSImage *offlineIcon() {
    static NSImage *icon = [] {
        NSImage *image = [NSImage imageWithSize:NSMakeSize(16, 16)
                                        flipped:NO
                                 drawingHandler:^BOOL(NSRect rect) {
                                     [ThemeIcon(@"network-server") drawInRect:rect
                                                                     fromRect:NSZeroRect
                                                                    operation:NSCompositingOperationSourceOver
                                                                     fraction:0.65];
                                     NSBezierPath *slash = [NSBezierPath bezierPath];
                                     [slash moveToPoint:NSMakePoint(2, 14)];
                                     [slash lineToPoint:NSMakePoint(14, 2)];
                                     slash.lineCapStyle = NSLineCapStyleRound;
                                     slash.lineWidth = 3.5;
                                     [ThemeColor(@"tabStrip") setStroke];
                                     [slash stroke];
                                     slash.lineWidth = 1.75;
                                     [NSColor.systemRedColor setStroke];
                                     [slash stroke];
                                     return YES;
                                 }];
        image.accessibilityDescription = @"Offline";
        return image;
    }();
    return icon;
}

/* keep AppKit's segment tracking, keyboard navigation and accessibility. */
@interface LibraryTabs : NSSegmentedControl
- (NSRect)tabRect:(NSInteger)index;
@end
@implementation LibraryTabs
- (NSRect)tabRect:(NSInteger)index {
    CGFloat width = self.segmentCount == 1 ? 88 : 130;
    return NSMakeRect(tabFoot + index * width, 0, width, tabHeight);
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
    NSRect tab = [self tabRect:index];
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
    NSMutableParagraphStyle *paragraph = [NSMutableParagraphStyle new];
    paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
    NSImage *icon = [self imageForSegment:index];
    NSColor *text = ThemeColor(@"foreground");
    if (icon == offlineIcon()) {
        text = [text colorWithAlphaComponent:0.7];
    }
    NSDictionary *style = @{
        NSFontAttributeName : self.font,
        NSForegroundColorAttributeName : text,
        NSParagraphStyleAttributeName : paragraph
    };
    NSSize size = [label sizeWithAttributes:style];
    CGFloat step = icon.size.width + 4;
    NSRect content = NSInsetRect(tab, 9, 0);
    if (index) {
        content.size.width -= closeSize;
    }
    CGFloat width = std::min(size.width, NSWidth(content) - step);
    CGFloat x = floor(NSMidX(content) - (step + width) / 2);
    NSRect imageRect =
        NSMakeRect(x, floor(NSMidY(tab) - icon.size.height / 2), icon.size.width, icon.size.height);
    [icon drawInRect:imageRect
              fromRect:NSZeroRect
             operation:NSCompositingOperationSourceOver
              fraction:1
        respectFlipped:YES
                 hints:nil];
    [label drawInRect:NSMakeRect(x + step, floor(NSMidY(tab) - size.height / 2), ceil(width), ceil(size.height))
        withAttributes:style];
}
- (void)drawRect:(NSRect)dirty {
    /* the selected tab's lower corners overlap its neighbor. */
    for (NSInteger index = 0; index < self.segmentCount; ++index) {
        if (index != self.selectedSegment) {
            [self drawTab:index];
        }
    }
    if (self.selectedSegment >= 0) {
        [self drawTab:self.selectedSegment];
    }
}
@end

@implementation LibraryBar {
    __weak Browser *target;
    NSScrollView *strip;
    NSLayoutConstraint *stripWidth;
    LibraryTabs *tabs;
}

- (instancetype)initWithTarget:(Browser *)browser buttons:(NSArray<NSButton *> *)buttons {
    self = [super initWithFrame:NSZeroRect];
    if (!self) {
        return nil;
    }
    target = browser;
    strip = [NSScrollView new];
    strip.drawsBackground = NO;
    strip.borderType = NSNoBorder;
    [strip.heightAnchor constraintEqualToConstant:tabHeight].active = YES;
    stripWidth = [strip.widthAnchor constraintEqualToConstant:0];
    stripWidth.priority = NSLayoutPriorityDefaultHigh;
    stripWidth.active = YES;
    self.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    self.alignment = NSLayoutAttributeTop;
    self.detachesHiddenViews = NO;
    self.spacing = 3;
    self.edgeInsets = NSEdgeInsetsMake(3, 0, tabPageInset, 4);
    [self.heightAnchor constraintEqualToConstant:34].active = YES;
    [self addArrangedSubview:strip];
    [self addArrangedSubview:[NSView new]];
    for (NSButton *button in buttons) {
        [self addArrangedSubview:button];
        [button.widthAnchor constraintEqualToConstant:24].active = YES;
        [button.heightAnchor constraintEqualToConstant:24].active = YES;
    }
    [self displayTabs:@[ @"Local" ] offlineReasons:@{} selected:0];
    return self;
}

- (void)displayTabs:(NSArray<NSString *> *)labels
     offlineReasons:(NSDictionary<NSNumber *, NSString *> *)reasons
           selected:(NSInteger)selected {
    /* put the close buttons beside the segmented control in the view hierarchy.
    AppKit can then dispatch a close click without first selecting the tab. */
    BOOL rebuild = tabs.segmentCount != (NSInteger)labels.count;
    for (NSInteger i = 0; !rebuild && i < tabs.segmentCount; ++i) {
        rebuild = ![[tabs labelForSegment:i] isEqual:labels[i]];
    }
    if (rebuild) {
        tabs = [LibraryTabs segmentedControlWithLabels:labels
                                          trackingMode:NSSegmentSwitchTrackingSelectOne
                                                target:target
                                                action:@selector(chooseLibrary:)];
        tabs.identifier = @"libraryTabs";
        tabs.segmentStyle = NSSegmentStyleSmallSquare;
        tabs.segmentDistribution = NSSegmentDistributionFillEqually;
        CGFloat width = NSMaxX([tabs tabRect:tabs.segmentCount - 1]) + tabFoot;
        tabs.frame = NSMakeRect(0, 0, width, tabHeight);
        NSView *document = [[NSView alloc] initWithFrame:tabs.frame];
        [document addSubview:tabs];
        for (NSInteger i = 0; i < tabs.segmentCount; ++i) {
            NSRect rect = [tabs tabRect:i];
            [tabs addTrackingArea:[[NSTrackingArea alloc]
                                      initWithRect:rect
                                           options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp
                                             owner:tabs
                                          userInfo:nil]];
            if (i) {
                NSButton *close = [NSButton buttonWithTitle:@"×"
                                                     target:target
                                                     action:@selector(closeConnection:)];
                close.bordered = NO;
                close.font = [NSFont systemFontOfSize:16];
                close.contentTintColor = ThemeColor(@"foreground");
                close.tag = i;
                close.toolTip = [@"Close " stringByAppendingString:labels[i]];
                [close setAccessibilityLabel:close.toolTip];
                close.frame = NSMakeRect(NSMaxX(rect) - closeSize - 6, 5, closeSize, closeSize);
                [document addSubview:close];
            }
        }
        strip.documentView = document;
        stripWidth.constant = width;
    }
    for (NSInteger i = 0; i < tabs.segmentCount; ++i) {
        NSString *reason = reasons[@(i)];
        NSImage *icon = reason ? offlineIcon() : ThemeIcon(i ? @"network-server" : @"computer");
        NSString *hint =
            reason ? [NSString stringWithFormat:@"%@ — Offline. Click to retry.\n%@", labels[i], reason]
                   : labels[i];
        [tabs setImage:icon forSegment:i];
        [tabs setToolTip:hint forSegment:i];
    }
    tabs.selectedSegment = selected;
    [self.superview layoutSubtreeIfNeeded];
    [tabs scrollRectToVisible:[tabs tabRect:selected]];
}
- (void)drawRect:(NSRect)dirty {
    [ThemeColor(@"tabStrip") setFill];
    NSRectFill(self.bounds);
    [ThemeColor(@"tabSurface") setFill];
    NSRectFill(NSMakeRect(0, 0, NSWidth(self.bounds), tabPageInset));
    [ThemeColor(@"tabOutline") setFill];
    NSRectFill(NSMakeRect(0, tabPageInset, NSWidth(self.bounds), 1));
}
@end
