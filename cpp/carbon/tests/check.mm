#import "Browser.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

constexpr int scrollPlaylistCount = 24;

/* the background window is always transparent. simulate exposure without taking focus. */
@interface TestBrowser : Browser
@property(nonatomic) BOOL obscured;
@property(nonatomic) NSUInteger sidebarReloads;
@end
@implementation TestBrowser
- (void)reloadSidebar {
    ++_sidebarReloads;
    [super reloadSidebar];
}
- (BOOL)spectrumVisible {
    return !self.obscured;
}
@end

@interface TestDrop : NSObject
@property(nonatomic, strong) NSPasteboard *draggingPasteboard;
@end
@implementation TestDrop
@end
@interface TrackResults (SummaryTests)
+ (NSString *)summaryForCount:(size_t)count seconds:(double)seconds bytes:(uint64_t)bytes;
@end

@interface Browser (TransportTests)
- (NSMenu *)settingsMenu;
- (void)displayArtwork:(NSImage *)image;
- (void)displayTrack:(mc_playback_transport_state)state stream:(mc_playback_stream_state)stream;
@end
@interface Browser (DockTests)
- (void)floatPane:(NSString *)part at:(NSPoint)point;
@end

static void check(bool condition, const char *why) {
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", why);
        fflush(stderr);
        /* a check can fail inside a callback. running static destructors with
        live workers can unload plugins before their last use. */
        std::_Exit(EXIT_FAILURE);
    }
}

bool PrepareBackgroundWindow(NSWindow *window) {
    if (NSApp.activationPolicy == NSApplicationActivationPolicyRegular) {
        return false;
    }

    /* AppKit needs ordered windows for layout and sheets. keep them invisible and out of input routing. */
    window.animationBehavior = NSWindowAnimationBehaviorNone;
    window.ignoresMouseEvents = YES;
    window.alphaValue = 0;
    return true;
}

static bool centered(NSWindow *dialog, NSWindow *owner) {
    CGFloat dx = NSMidX(dialog.frame) - NSMidX(owner.frame);
    CGFloat dy = NSMidY(dialog.frame) - NSMidY(owner.frame);
    if (std::abs(dx) > 1 || std::abs(dy) > 1) {
        fprintf(stderr, "dialog offset %.1f %.1f, height %.1f\n", dx, dy, NSHeight(dialog.frame));
        return false;
    }
    return true;
}

static NSControl *findControl(NSView *view, NSString *identifier) {
    if ([view isKindOfClass:NSControl.class] && [view.identifier isEqual:identifier]) {
        return (NSControl *)view;
    }
    for (NSView *child in view.subviews) {
        if (NSControl *found = findControl(child, identifier)) {
            return found;
        }
    }
    return nil;
}

/* keep inspection of private application state in the native test target. */
@implementation Browser (NativeChecks)
static void checkServerSettings(Browser *app) {
    NSMenuItem *entry =
        [[NSApp.mainMenu itemWithTitle:@"Library"].submenu itemWithTitle:@"Local Server Settings…"];
    auto open = [&] {
        [NSApp sendAction:entry.action to:entry.target from:entry];
        [app->settingsPanel layoutIfNeeded];
        check([app->settingsPanel.title isEqual:@"Local Server Settings"] &&
                  centered(app->settingsPanel, app->window),
              "open local server settings from a remote library");
    };
    auto field = [&](NSString *key) {
        NSControl *control = findControl(app->settingsPanel.contentView, key);
        check(control != nil, key.UTF8String);
        return control;
    };
    open();
    auto bounds = [&](NSString *key) {
        NSControl *control = field(key);
        return [control convertRect:control.bounds toView:nil];
    };
    auto incoming = [&] { return (NSButton *)field(@"allowIncoming"); };
    check([incoming().title isEqual:@"Allow incoming remote connections"] &&
              NSMinY(bounds(@"allowIncoming")) > NSMaxY(bounds(@"websocket_server_port")) &&
              NSMaxY(bounds(@"use_ipv6")) < NSMinY(bounds(@"transcoder_max_active_count")) &&
              NSMinY(bounds(@"transcoder_synchronous")) > NSMaxY(bounds(@"apply")),
          "one checkbox above the ports controls incoming connections and the other options stay below");
    check([field(@"password") isKindOfClass:NSSecureTextField.class] &&
              [field(@"password").stringValue isEqual:@"example"] && incoming().state == NSControlStateValueOff,
          "server settings show the local plugin's masked password and disabled listeners");
    field(@"password").stringValue = @"draft";
    [incoming() performClick:nil];
    field(@"http_server_port").stringValue = field(@"websocket_server_port").stringValue;
    [field(@"apply") performClick:nil];
    check(app->settingsPanel.visible && [field(@"serverError").stringValue containsString:@"different ports"],
          "enabled listeners cannot share a port");
    [field(@"cancel") performClick:nil];
    open();
    check([field(@"password").stringValue isEqual:@"example"] && incoming().state == NSControlStateValueOff,
          "a rejected batch and Cancel leave the local server untouched");
    for (NSString *key in @[ @"websocket_server_port", @"transcoder_max_active_count" ]) {
        NSString *original = field(key).stringValue;
        field(key).stringValue = @"100001";
        [field(@"apply") performClick:nil];
        check(app->settingsPanel.visible && [field(@"serverError").stringValue containsString:@"whole number"],
              "port and transcode limits honor the plugin's ranges");
        field(key).stringValue = original;
    }
    field(@"transcoder_cache_count").stringValue = @"37";
    field(@"transcoder_max_active_count").stringValue = @"2";
    [field(@"transcoder_synchronous") performClick:nil];
    int synchronous = field(@"transcoder_synchronous").intValue;
    [field(@"apply") performClick:nil];
    check(!app->settingsPanel.visible && [app browsingRemote],
          "applying local settings keeps the remote selected");
    open();
    check(field(@"transcoder_cache_count").intValue == 37 &&
              field(@"transcoder_max_active_count").intValue == 2 &&
              field(@"transcoder_synchronous").intValue == synchronous,
          "the local server plugin returns the applied transcoding settings");
    [field(@"apply") performClick:nil];
    check(!app->settingsPanel.visible, "unchanged settings close cleanly");

    /* simulate a profile that enabled only the metadata server through Plugins. */
    check(api::WritePluginSetting(*app->core, "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9",
                                  "websocket_server_enabled", true) == MC_OK,
          "prepare independently configured listeners");
    open();
    check(incoming().state == NSControlStateValueMixed, "a partially enabled server is shown as mixed");
    [field(@"apply") performClick:nil];
    open();
    check(incoming().state == NSControlStateValueMixed, "Apply preserves untouched independent settings");
    [incoming() performClick:nil];
    check(incoming().state == NSControlStateValueOn, "the first click enables both listeners");
    field(@"password").stringValue = NSUUID.UUID.UUIDString;
    [field(@"apply") performClick:nil];
    check(!app->settingsPanel.visible, "start both local listeners on the test ports");
    open();
    check(incoming().state == NSControlStateValueOn, "both listeners are enabled after reopening");
    [incoming() performClick:nil];
    field(@"password").stringValue = @"example";
    [field(@"apply") performClick:nil];
    check(!app->settingsPanel.visible, "stop both local listeners");
    open();
    check(incoming().state == NSControlStateValueOff, "both listeners are disabled after reopening");
    [field(@"cancel") performClick:nil];
}

static void checkPluginSettings(Browser *app) {
    auto control = [&](NSString *key) {
        NSControl *view = findControl(app->settingsPanel.contentView, key);
        check(view != nil, key.UTF8String);
        return view;
    };
    NSPopUpButton *picker = (NSPopUpButton *)control(@"pluginPicker");
    auto select = [&](NSString *name) {
        [picker selectItemWithTitle:name];
        check([picker.titleOfSelectedItem isEqual:name], "plugin is listed");
        [picker sendAction:picker.action to:picker.target];
        [app->settingsPanel layoutIfNeeded];
        check(centered(app->settingsPanel, app->window), "resized plugin settings stay centered");
    };
    auto edit = [&](NSTextField *field, NSString *valid, NSString *invalid) {
        check([app->settingsPanel makeFirstResponder:field], "plugin field accepts keyboard focus");
        NSTextView *editor = (NSTextView *)field.currentEditor;
        check(editor != nil, "plugin field has an active editor");
        [editor insertText:valid replacementRange:NSMakeRange(0, editor.string.length)];
        check([editor.string isEqual:valid], "field accepts input of its declared type");
        [editor insertText:invalid replacementRange:NSMakeRange(0, editor.string.length)];
        check([editor.string isEqual:valid], "invalid pasted text leaves a valid edit intact");
        [app->settingsPanel makeFirstResponder:nil];
    };
    select(@"Remote Server");
    CGFloat largeHeight = NSHeight(app->settingsPanel.frame);
    NSControl *password = control(@"password");
    NSScrollView *scroll = password.enclosingScrollView;
    check(scroll.hasVerticalScroller && NSHeight(scroll.documentView.frame) > scroll.contentSize.height,
          "large plugin forms scroll instead of expanding the panel");
    check(!NSIsEmptyRect(control(@"websocket_server_port").visibleRect), "long form opens at the first row");
    [password scrollRectToVisible:password.bounds];
    check(!NSIsEmptyRect(password.visibleRect), "the password is reachable");
    NSControl *option = control(@"websocket_server_enabled");
    check(NSMaxY([option convertRect:option.bounds toView:nil]) < NSMinY([password convertRect:password.bounds
                                                                                        toView:nil]),
          "the plugin form groups checkboxes after text and numeric fields");
    check([password isKindOfClass:NSSecureTextField.class] && [password.stringValue isEqual:@"example"],
          "server password is masked");
    password.stringValue = @"";
    [password sendAction:password.action to:password.target];
    select(@"GME decoder");
    NSButton *loop = (NSButton *)control(@"always_loop_forever");
    [loop performClick:nil];
    NSTextField *fade = (NSTextField *)control(@"track_fade_out_length_secs");
    edit(fade, @"-2.75", @"1.2.3");
    fade.stringValue = @"2.75";
    [fade sendAction:fade.action to:fade.target];
    for (NSString *invalid in @[ @"-", @"", @"NaN", @"Inf", @"1e9999", @"2.75x" ]) {
        fade.stringValue = invalid;
        [fade sendAction:fade.action to:fade.target];
        check([fade.stringValue isEqual:@"2.75"], "invalid decimals preserve the last saved value");
    }

    select(@"HTTP stream");
    check([control(@"precache_buffer_size_bytes").stringValue isEqual:@"524288"],
          "numeric fields show editable numbers without grouping separators");
    NSTextField *timeout = (NSTextField *)control(@"connection_timeout_seconds");
    auto save = (NSButton *)control(@"set.connection_timeout_seconds");
    edit(timeout, @"22", @"7.5");
    edit(timeout, @"22", @"-1");
    edit(timeout, @"22", @"1,200");
    timeout.stringValue = @"22";
    [save performClick:nil];
    for (NSString *invalid in @[ @"", @"0", @"7.5", @"12abc", @" 13", @"9999999999999999999999" ]) {
        timeout.stringValue = invalid;
        [save performClick:nil];
        check([timeout.stringValue isEqual:@"22"], "invalid integers preserve the last saved value");
    }

    check(control(@"pluginError").stringValue.length, "invalid input shows feedback");
    select(@"libopenmpt decoder");
    CGFloat smallHeight = NSHeight(app->settingsPanel.frame);
    check(smallHeight < largeHeight && !NSIsEmptyRect(control(@"default_artist_name").visibleRect),
          "a short form fits in a smaller panel");
    NSTextField *title = (NSTextField *)control(@"default_album_name");
    title.stringValue = @"Fallback %s";
    [title sendAction:title.action to:title.target];

    select(@"Null Output");
    check(NSHeight(app->settingsPanel.frame) < smallHeight, "no settings leaves only the empty message");
    check(!findControl(app->settingsPanel.contentView, @"default_album_name"),
          "switching to a plugin without settings clears the form");
    NSButton *enabled = (NSButton *)control(@"pluginEnabled");
    [enabled performClick:nil];
    select(@"Remote Server");
    check(!control(@"password").stringValue.length, "server password can be cleared");
    check(!NSIsEmptyRect(control(@"websocket_server_port").visibleRect), "switching resets scrolling");
    select(@"GME decoder");
    check(((NSButton *)control(@"always_loop_forever")).state == NSControlStateValueOn &&
              [control(@"track_fade_out_length_secs").stringValue isEqual:@"2.75"],
          "checkbox and decimal edits survive a schema reload");
    select(@"HTTP stream");
    check([control(@"connection_timeout_seconds").stringValue isEqual:@"22"], "integer edit persisted");
    select(@"libopenmpt decoder");
    check([control(@"default_album_name").stringValue isEqual:@"Fallback %s"], "text edit persisted");
    title = (NSTextField *)control(@"default_album_name");
    title.stringValue = @"";
    [title sendAction:title.action to:title.target];
    check([title.stringValue isEqual:@"Fallback %s"], "blank edits restore the previous required value");
    [app plugins:nil];
    picker = (NSPopUpButton *)control(@"pluginPicker");
    select(@"libopenmpt decoder");
    check([control(@"default_album_name").stringValue isEqual:@"Fallback %s"], "rejected edit was not saved");
    select(@"Null Output");
    enabled = (NSButton *)control(@"pluginEnabled");
    check(enabled.state == NSControlStateValueOff, "enablement persists by filename when reopening");
    [enabled performClick:nil];
}

static void waitFor(Browser *app, const char *what, bool (^ready)(void)) {
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:8];
    while (limit.timeIntervalSinceNow > 0) {
        if (ready()) {
            return;
        }
        [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode
                            beforeDate:[NSDate dateWithTimeIntervalSinceNow:.025]];
    }
    if (!ready()) {
        fprintf(stderr, "Carbon status: %s; tracks: %ld\n", app->status.stringValue.UTF8String,
                app->tracks.numberOfRows);
        check(false, what);
    }
}
static bool matchesColor(NSColor *actual, NSColor *expected) {
    actual = [actual colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    expected = [expected colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return actual && expected && std::abs(actual.redComponent - expected.redComponent) < .02 &&
           std::abs(actual.greenComponent - expected.greenComponent) < .02 &&
           std::abs(actual.blueComponent - expected.blueComponent) < .02;
}

static NSBitmapImageRep *render(NSView *view, NSRect rect, void (^draw)(void)) {
    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
                                                                       pixelsWide:NSWidth(rect)
                                                                       pixelsHigh:NSHeight(rect)
                                                                    bitsPerSample:8
                                                                  samplesPerPixel:4
                                                                         hasAlpha:YES
                                                                         isPlanar:NO
                                                                   colorSpaceName:NSCalibratedRGBColorSpace
                                                                      bytesPerRow:0
                                                                     bitsPerPixel:0];
    [view.effectiveAppearance performAsCurrentDrawingAppearance:^{
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
        NSAffineTransform *transform = [NSAffineTransform transform];
        [transform translateXBy:0 yBy:-NSMinY(rect)];
        [transform concat];
        draw();
        [NSGraphicsContext restoreGraphicsState];
    }];
    return bitmap;
}

static bool rowHasColor(NSTableView *table, NSInteger row, NSString *key, NSInteger x = 4) {
    NSRect rect = [table rectOfRow:row];
    __block NSColor *expected;
    NSBitmapImageRep *bitmap = render(table, rect, ^{
        [table drawRow:row clipRect:rect];
        expected = [ThemeColor(key) colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    });
    return matchesColor([bitmap colorAtX:x y:bitmap.pixelsHigh / 2], expected);
}

static NSSegmentedControl *libraryTabs(Browser *app) {
    return (NSSegmentedControl *)findControl(app->libraryBar, @"libraryTabs");
}

static NSButton *toolbarButton(Browser *app, NSString *identifier) {
    return (NSButton *)findControl(app->libraryBar, identifier);
}

static void checkLibraryTabs(Browser *app) {
    NSView *bar = app->root.arrangedSubviews.firstObject;
    NSSegmentedControl *tabs = libraryTabs(app);
    [app->window layoutIfNeeded];
    NSButton *add = toolbarButton(app, @"addTab");
    check(!toolbarButton(app, @"connectionsButton") && add.action == @selector(showConnections:) &&
              add.toolTip.length && add.accessibilityLabel.length,
          "the tab strip opens Connections and replaces the toolbar shortcut");
    check([tabs imageForSegment:1] == ThemeIcon(@"network-server") &&
              [tabs imageForSegment:0] == ThemeIcon(@"computer"),
          "remote tabs and Local retain their distinct icons");
    check(toolbarButton(app, @"previousTabPage").hidden && toolbarButton(app, @"nextTabPage").hidden &&
              NSMinX([add convertRect:add.bounds
                               toView:bar]) == NSMaxX([tabs convertRect:tabs.bounds toView:bar]) + 3,
          "only the add button follows the tabs when they fit");
    NSRect frame = [tabs convertRect:tabs.bounds toView:bar];
    constexpr CGFloat halfTab = 65;
    CGFloat local = NSMidX(frame) - halfTab;
    CGFloat remote = NSMidX(frame) + halfTab;
    for (NSInteger selected : {1, 0}) {
        tabs.selectedSegment = selected;
        NSBitmapImageRep *bitmap = [bar bitmapImageRepForCachingDisplayInRect:bar.bounds];
        [bar cacheDisplayInRect:bar.bounds toBitmapImageRep:bitmap];
        auto pixel = [&](CGFloat x, CGFloat fromBottom) {
            NSInteger y = bitmap.pixelsHigh - 1 - fromBottom * bitmap.pixelsHigh / NSHeight(bar.bounds);
            return [bitmap colorAtX:x * bitmap.pixelsWide / NSWidth(bar.bounds) y:y];
        };
        NSColor *page = pixel(NSMidX(bar.bounds), 2);
        NSColor *edge = pixel(NSMidX(bar.bounds), 4);
        check(![page isEqual:edge] && [pixel(selected ? remote : local, 4) isEqual:page] &&
                  [pixel(selected ? local : remote, 4) isEqual:edge],
              "only the selected library tab opens into the page across the toolbar divider");
        CGFloat center = selected ? remote : local;
        check([pixel(center, NSMaxY(frame) - 1) isEqual:edge] &&
                  [pixel(center - halfTab + 1, NSMidY(frame)) isEqual:edge],
              "the active tab uses a continuous outline across the top, sides and divider");
    }
}

static bool hasWhiteIcon(NSButton *button) {
    NSBitmapImageRep *bitmap = [button bitmapImageRepForCachingDisplayInRect:button.bounds];
    [button cacheDisplayInRect:button.bounds toBitmapImageRep:bitmap];
    NSInteger white = 0;
    for (NSInteger y = 2; y < bitmap.pixelsHigh - 2; ++y) {
        for (NSInteger x = 2; x < bitmap.pixelsWide - 2; ++x) {
            NSColor *color = [[bitmap colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            if (std::min({color.redComponent, color.greenComponent, color.blueComponent}) > 0.95) {
                ++white;
            }
        }
    }
    return white >= 5;
}

static NSEvent *mouseEvent(NSView *view, NSEventType type, NSPoint point) {
    return [NSEvent mouseEventWithType:type
                              location:[view convertPoint:point toView:nil]
                         modifierFlags:0
                             timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:view.window.windowNumber
                               context:nil
                           eventNumber:1
                            clickCount:1
                              pressure:1];
}

static void click(NSView *view, NSPoint point) {
    [view.window layoutIfNeeded];
    [view.window displayIfNeeded];
    [NSApp postEvent:mouseEvent(view, NSEventTypeLeftMouseUp, point) atStart:YES];
    [view.window sendEvent:mouseEvent(view, NSEventTypeLeftMouseDown, point)];
    if (NSEvent *up = [NSApp nextEventMatchingMask:NSEventMaskLeftMouseUp
                                         untilDate:nil
                                            inMode:NSDefaultRunLoopMode
                                           dequeue:YES]) {
        [view.window sendEvent:up];
    }
}

static void dragLibraryTab(Browser *app, NSInteger from, NSInteger to) {
    [app->window layoutIfNeeded];
    NSSegmentedControl *tabs = libraryTabs(app);
    auto center = [&](NSInteger index) {
        CGFloat width = (NSWidth(tabs.bounds) - 8) / tabs.segmentCount;
        return NSMakePoint(4 + (index + 0.5) * width, NSMidY(tabs.bounds));
    };
    [NSApp postEvent:mouseEvent(tabs, NSEventTypeLeftMouseUp, center(to)) atStart:YES];
    [NSApp postEvent:mouseEvent(tabs, NSEventTypeLeftMouseDragged, center(to)) atStart:YES];
    [tabs.window sendEvent:mouseEvent(tabs, NSEventTypeLeftMouseDown, center(from))];
}

static void dragDivider(Browser *app, NSSplitView *split) {
    NSView *first = split.arrangedSubviews.firstObject;
    auto edge = [&] { return split.vertical ? NSMaxX(first.frame) : NSMaxY(first.frame); };
    auto before = edge();
    check(split.dividerThickness >= 5, "splitter has a usable gutter");
    NSPoint start = split.vertical ? NSMakePoint(before + split.dividerThickness / 2, NSMidY(split.bounds))
                                   : NSMakePoint(NSMidX(split.bounds), before + split.dividerThickness / 2);
    NSRect sample = NSMakeRect(start.x - 2, start.y - 2, 4, 4);
    NSBitmapImageRep *gap = [split bitmapImageRepForCachingDisplayInRect:sample];
    [split cacheDisplayInRect:sample toBitmapImageRep:gap];
    NSColor *background = [gap colorAtX:0 y:0];
    for (NSInteger x = 0; x < gap.pixelsWide; ++x) {
        for (NSInteger y = 0; y < gap.pixelsHigh; ++y) {
            check([background isEqual:[gap colorAtX:x y:y]], "the resize gap has no divider line");
        }
    }
    NSPoint finish = start;
    if (split.vertical) {
        finish.x += 28;
    } else {
        finish.y += 28;
    }
    [NSApp postEvent:mouseEvent(split, NSEventTypeLeftMouseUp, finish) atStart:YES];
    [NSApp postEvent:mouseEvent(split, NSEventTypeLeftMouseDragged, finish) atStart:YES];
    NSEvent *down = mouseEvent(split, NSEventTypeLeftMouseDown, start);
    NSView *hit = [app->root hitTest:[app->root.superview convertPoint:down.locationInWindow fromView:nil]];
    check(hit == split, "splitter owns divider hits");
    [hit mouseDown:down];
    [app->window layoutIfNeeded];
    if (std::abs(edge() - before - 28) > 2) {
        fprintf(stderr, "split %s before %.1f after %.1f min %.1f max %.1f\n", split.autosaveName.UTF8String,
                before, edge(), [split minPossiblePositionOfDividerAtIndex:0],
                [split maxPossiblePositionOfDividerAtIndex:0]);
    }
    check(std::abs(edge() - before - 28) <= 2, "drag moves divider and retains new size");
}

static NSString *sidebarTitle(Browser *app, NSInteger row) {
    return [app tableView:app->sidebar objectValueForTableColumn:app->sidebar.tableColumns.firstObject row:row];
}

static void typeCategory(NSTableView *table, NSString *text, NSEventModifierFlags flags = 0,
                         unsigned short keyCode = 0)
{
    check([table.window makeFirstResponder:table], "category accepts focus before typing");
    NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:flags
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:table.window.windowNumber
                                       context:nil
                                    characters:text
                   charactersIgnoringModifiers:text
                                     isARepeat:NO
                                       keyCode:keyCode];
    [table.window sendEvent:event];
}

static void checkCategoryFiltering(Browser *app) {
    NSTableView *artists = app->panes[1], *albums = app->panes[2];
    typeCategory(artists, @"Artist");
    waitFor(app, "matching artists beyond the visible page contribute to the result", ^bool {
        return app->rows.count == 149 && artists.numberOfRows == 150;
    });
    typeCategory(artists, @" ");
    typeCategory(artists, @"1");
    typeCategory(artists, @"2");
    check(app->categoryStates[1].nameFilter == "Artist 12", "typing filters the focused category");
    waitFor(app, "artist filter narrows albums and tracks", ^bool {
        return artists.numberOfRows == 11 && albums.numberOfRows == 11 && app->rows.count == 10;
    });
    typeCategory(artists, @"3");
    typeCategory(artists, @"e\u0301");
    waitFor(app, "the latest filter with no matches empties every result", ^bool {
        return artists.numberOfRows == 1 && albums.numberOfRows == 1 && !app->rows.count;
    });
    typeCategory(artists, @"\x7f");
    waitFor(app, "backspace restores just the matching artist", ^bool {
        return artists.numberOfRows == 2 && app->rows.count == 1;
    });
    typeCategory(albums, @"Album 12");
    typeCategory(artists, @"\e");
    waitFor(app, "Escape clears only the focused filter", ^bool {
        return app->categoryStates[1].nameFilter.empty() && app->categoryStates[2].nameFilter == "Album 12" &&
               artists.numberOfRows == 11 && app->rows.count == 10;
    });
    [artists selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    waitFor(app, "an explicit selection further narrows a typed filter", ^bool {
        return app->rows.count == 1 && albums.numberOfRows == 2;
    });
    [albums selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    waitFor(app, "the selected album limits the artist pane", ^bool {
        return artists.numberOfRows == 2;
    });
    typeCategory(artists, @"Artist 12");
    waitFor(app, "typing replaces the artist and subsequent album selections but keeps the album filter",
            ^bool {
                return artists.numberOfRows == 11 && !artists.numberOfSelectedRows &&
                       !albums.numberOfSelectedRows && app->categoryStates[2].nameFilter == "Album 12" &&
                       app->rows.count == 10;
            });
    NSRect all = [artists rectOfRow:0];
    click(artists, NSMakePoint(NSMidX(all), NSMidY(all)));
    waitFor(app, "All clears typed filters and selections", ^bool {
        return app->categoryStates[2].nameFilter.empty() && app->rows.count == 150 &&
               artists.numberOfRows >= 150;
    });
}

static void checkLibraryScrolling(Browser *app) {
    auto choose = [&](NSInteger index) {
        NSSegmentedControl *tabs = libraryTabs(app);
        tabs.selectedSegment = index;
        [app chooseLibrary:tabs];
    };
    auto waitForHome = [&] {
        waitFor(app, "Home has scrollable sources, categories and tracks", ^bool {
            return app->playlists.size() == scrollPlaylistCount && app->rows.count == 150 &&
                   app->categoryStates[0].count >= 20 && app->categoryStates[1].count >= 149 &&
                   app->categoryStates[2].count >= 15;
        });
        [app->window layoutIfNeeded];
    };
    auto atTop = [](NSTableView *table) {
        NSRect header = [table.headerView convertRect:table.headerView.bounds toView:table];
        return NSMaxY(header) == NSMinY([table rectOfRow:0]);
    };
    waitForHome();
    for (NSTableView *table in [app->panes arrayByAddingObject:app->tracks]) {
        check(atTop(table), "the first row of a new library is visible below the header");
    }
    NSTableColumn *title = [app->tracks tableColumnWithIdentifier:@"Title"];
    CGFloat width = title.width;
    title.width = NSWidth(app->tracks.enclosingScrollView.bounds) + 100;
    [app->tracks.enclosingScrollView tile];
    NSArray<NSTableView *> *tables =
        @[ app->sidebar, app->panes[0], app->panes[1], app->panes[2], app->tracks ];
    [app->sidebar scrollPoint:NSMakePoint(0, 79)];
    [app->panes[0] scrollPoint:NSMakePoint(0, 42)];
    [app->panes[1] scrollPoint:NSMakePoint(0, 1705)];
    [app->panes[2] scrollPoint:NSMakePoint(0, 73)];
    [app->tracks scrollPoint:NSMakePoint(87, 1667)];
    std::vector<NSPoint> saved;
    for (NSTableView *table in tables) {
        saved.push_back(table.visibleRect.origin);
        check(saved.back().y > 0, "each library table has been scrolled");
    }
    check(saved.back().x > 0, "tracks also scroll horizontally");

    choose(1);
    waitFor(app, "Office replaces the longer Home lists", ^bool {
        return app->rows.list && !app->rows.count && !app->sources.empty() &&
               app->categoryStates[1].pages.count(0);
    });
    [app->window layoutIfNeeded];
    check(NSMinX(app->tracks.visibleRect) == 0, "Office does not inherit Home's horizontal scroll");
    [app->tracks scrollPoint:NSMakePoint(27, 0)];
    choose(0);
    waitFor(app, "Local loads its track list", ^bool {
        return app->rows.list && !app->rows.pending;
    });
    check(NSMinX(app->tracks.visibleRect) == 0, "Local has a separate track position");
    [app->tracks scrollPoint:NSMakePoint(51, 0)];
    choose(1);
    waitFor(app, "Office reloads its tracks", ^bool {
        return app->rows.list && !app->rows.pending;
    });
    check(NSMinX(app->tracks.visibleRect) == 27, "Office remembers its own horizontal position");

    /* leave before any of Home's asynchronous requests can complete. */
    choose(2);
    choose(1);
    choose(2);
    waitForHome();
    [app->window displayIfNeeded];
    NSTableView *artists = app->panes[1];
    NSInteger artist = [artists rowsInRect:artists.visibleRect].location;
    NSInteger track = [app->tracks rowsInRect:app->tracks.visibleRect].location;
    waitFor(app, "restored pages have artist and track metadata", ^bool {
        return [app->rows trackAtRow:track].has_value() &&
               [[app tableView:artists objectValueForTableColumn:artists.tableColumns.firstObject
                                         row:artist] length];
    });
    for (NSUInteger i = 0; i < tables.count; ++i) {
        check(NSEqualPoints(tables[i].visibleRect.origin, saved[i]),
              "switching back restores each library table's scroll position");
    }

    NSTableView *genres = app->panes[0], *albums = app->panes[2];
    [genres scrollRowToVisible:0];
    [genres selectRowIndexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(1, 16)]
        byExtendingSelection:NO];
    waitFor(app, "filtered genres leave scrollable results", ^bool {
        return app->rows.count > 100 && app->rows.count < 150 && app->categoryStates[1].count > 100 &&
               app->categoryStates[2].count >= 15;
    });
    auto scrollResults = [&] {
        [artists scrollPoint:NSMakePoint(0, 210)];
        [albums scrollPoint:NSMakePoint(0, 73)];
        [app->tracks scrollPoint:saved.back()];
        check(NSMinY(artists.visibleRect) > 0 && NSMinY(albums.visibleRect) > 0 &&
                  NSMinY(app->tracks.visibleRect) > 0,
              "all related lists are scrolled");
    };
    auto checkTop = [&](const char *why) {
        check(atTop(genres) && atTop(artists) && atTop(albums) && atTop(app->tracks), why);
        check(NSEqualPoints(app->sidebar.visibleRect.origin, saved.front()) &&
                  NSMinX(app->tracks.visibleRect) == saved.back().x,
              "All Genres preserves sources and horizontal scrolling");
    };
    scrollResults();
    [genres selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    waitForHome();
    checkTop("All Genres scrolls other categories and tracks to the top");
    check(!genres.numberOfSelectedRows, "All Genres resets without remaining selected");

    scrollResults();
    NSRect allGenres = [genres rectOfRow:0];
    click(genres, NSMakePoint(NSMidX(allGenres), NSMidY(allGenres)));
    checkTop("clicking All Genres again returns the related lists to the top");

    app->search.stringValue = @"Song 123";
    typeCategory(artists, @"Artist 123");
    waitFor(app, "search and category filters narrow Home to one song", ^bool {
        return app->rows.count == 1 && app->categoryStates[1].count == 1 && app->categoryStates[2].count == 1;
    });
    [artists selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    waitFor(app, "the selected artist has one album", ^bool {
        return app->categoryStates[2].count == 1 && [artists isRowSelected:1];
    });
    [albums selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    waitFor(app, "Genres stays unselected with artist and album filters", ^bool {
        return !app->rows.pending && app->categoryStates[0].count == 1 && !genres.numberOfSelectedRows &&
               [artists isRowSelected:1] && [albums isRowSelected:1];
    });
    [app->tracks selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    click(genres, NSMakePoint(NSMidX(allGenres), NSMidY(allGenres)));
    check(!app->search.stringValue.length, "clicking All clears the track search");
    waitForHome();
    for (NSTableView *table in app->panes) {
        check(!table.numberOfSelectedRows, "All leaves every category deselected after loading");
        check(rowHasColor(table, 0, @"surface", 0), "All has no selection highlight");
    }
    check(!app->tracks.numberOfSelectedRows, "All clears the previous track selection");
    checkTop("All returns all three categories and the full track list to the top");
    title.width = width;
}

static void checkTheme(Browser *app) {
    [app->window layoutIfNeeded];
    [app->window displayIfNeeded];
    NSTableHeaderView *header = app->tracks.headerView;
    NSRect frame = [header headerRectOfColumn:1];
    NSTableHeaderView *categories = app->panes[1].headerView;
    NSBitmapImageRep *categoryHeading = render(categories, categories.bounds, ^{
        [categories drawRect:categories.bounds];
    });
    NSBitmapImageRep *heading = render(header, header.bounds, ^{
        [header drawRect:header.bounds];
    });
    [header.effectiveAppearance performAsCurrentDrawingAppearance:^{
        check(
            matchesColor([categoryHeading colorAtX:2 y:categoryHeading.pixelsHigh / 2], ThemeColor(@"heading")),
            "category headings use the standard theme heading color");
        check(
            matchesColor([heading colorAtX:NSMidX(frame) y:heading.pixelsHigh / 2], ThemeColor(@"surfaceAlt")),
            "track column headings use a neutral theme surface");
    }];
    for (NSTableView *table in [app->panes arrayByAddingObject:app->tracks]) {
        check(table.rowHeight >= 18, "track and category rows have room above and below the text");
    }
    for (NSSlider *slider in @[ app->seek, app->volume ]) {
        double value = slider.doubleValue;
        BOOL enabled = slider.enabled;
        slider.enabled = YES;
        slider.doubleValue = 0.5;
        NSBitmapImageRep *bitmap = render(slider, slider.bounds, ^{
            [slider drawRect:slider.bounds];
        });
        [slider.effectiveAppearance performAsCurrentDrawingAppearance:^{
            check(matchesColor([bitmap colorAtX:bitmap.pixelsWide / 4 y:bitmap.pixelsHigh / 2],
                               ThemeColor(@"accent")),
                  "transport slider uses the theme accent for progress");
            check(matchesColor([bitmap colorAtX:3 * bitmap.pixelsWide / 4 y:bitmap.pixelsHigh / 2],
                               ThemeColor(@"background")),
                  "transport slider uses the theme background for the unfilled bar");
        }];
        NSSliderCell *cell = slider.cell;
        NSInteger center = NSMidX([cell knobRectFlipped:slider.flipped]);
        [slider.effectiveAppearance performAsCurrentDrawingAppearance:^{
            NSString *thumb = CarbonThemeIndex() == 1 ? @"surface" : @"mutedForeground";
            check(matchesColor([bitmap colorAtX:center y:bitmap.pixelsHigh / 2], ThemeColor(thumb)) &&
                      matchesColor([bitmap colorAtX:center + 3 y:bitmap.pixelsHigh / 2 + 5], ThemeColor(thumb)),
                  "rectangular slider thumbs stay light in all themes");
        }];
        for (double fraction : {0.1, 0.9}) {
            slider.doubleValue = slider.minValue + fraction * (slider.maxValue - slider.minValue);
            NSBitmapImageRep *bar = render(slider, slider.bounds, ^{
                [cell drawBarInside:cell.trackRect flipped:slider.flipped];
            });
            NSInteger center = NSMidX([cell knobRectFlipped:slider.flipped]);
            [slider.effectiveAppearance performAsCurrentDrawingAppearance:^{
                check(
                    matchesColor([bar colorAtX:center - 2 y:bar.pixelsHigh / 2], ThemeColor(@"accent")) &&
                        matchesColor([bar colorAtX:center + 2 y:bar.pixelsHigh / 2], ThemeColor(@"background")),
                    "the progress boundary stays underneath the slider thumb");
            }];
        }
        slider.doubleValue = value;
        slider.enabled = enabled;
    }
    for (NSTextField *label in
         @[ app->song, app->credits, app->clockLabel, app->durationLabel, app->volumePercent, app->status ]) {
        check(matchesColor(label.textColor, ThemeColor(@"foreground")), "readouts use the theme foreground");
    }
}

static void checkSettingsMenu(Browser *app) {
    NSMenu *menu = [app settingsMenu];
    [menu update];
    for (NSString *name in @[ @"Music Folders…", @"Scan Library", @"Stop Scan" ]) {
        NSMenuItem *entry = [menu itemWithTitle:name];
        check(entry && entry.enabled == ![app browsingRemote], "library commands follow the selected library");
    }
    check([menu itemWithTitle:@"Server Settings…"].enabled && [menu itemWithTitle:@"Connections…"].enabled &&
              [[menu itemWithTitle:@"Connections…"].keyEquivalent isEqual:@"k"],
          "local server settings and Connections are available from any library");
    if ([app browsingRemote]) {
        return;
    }
    auto entry = [&](NSString *section, NSString *name) {
        NSMenu *submenu = [[app settingsMenu] itemWithTitle:section].submenu;
        [submenu update];
        NSMenuItem *item = [submenu itemWithTitle:name];
        check(item.enabled, name.UTF8String);
        return item;
    };
    auto choose = [&](NSString *section, NSString *name) {
        NSMenuItem *item = entry(section, name);
        check([NSApp sendAction:item.action to:item.target from:item], "perform settings menu command");
        [app->window layoutIfNeeded];
    };
    choose(@"Layout", @"Dock Sources on Right");
    choose(@"Layout", @"Dock Playback at Top");
    [app dock:@"category0" index:1];
    choose(@"Layout", @"Genre Pane");
    check(app->horizontal.arrangedSubviews.lastObject == app->sideView &&
              app->root.arrangedSubviews[1] == app->transport && app->panes[0].enclosingScrollView.hidden &&
              entry(@"Layout", @"Dock Sources on Right").state &&
              entry(@"Layout", @"Dock Playback at Top").state && !entry(@"Layout", @"Genre Pane").state,
          "layout checkmarks reflect the current dock positions and genre visibility");
    NSScrollView *artists = app->panes[1].enclosingScrollView;
    NSScrollView *albums = app->panes[2].enclosingScrollView;
    check(NSMinX(albums.frame) - NSMaxX(artists.frame) == app->categories.dividerThickness,
          "hiding a reordered genre pane leaves one divider between artists and albums");
    dragDivider(app, app->categories);
    [app dock:@"category1" index:2];
    choose(@"Layout", @"Genre Pane");
    check(app->categories.arrangedSubviews[1] == app->panes[0].enclosingScrollView &&
              app->categories.arrangedSubviews.firstObject == albums,
          "restoring Genres preserves its slot and the new order of the other categories");
    check(NSWidth(app->panes[0].enclosingScrollView.frame) > 90, "restored genre pane has usable width");
    [app floatPane:@"category1" at:NSMakePoint(100, 500)];
    choose(@"Layout", @"Reset Layout");
    check(!app->floating.count && app->horizontal.arrangedSubviews.firstObject == app->sideView &&
              app->root.arrangedSubviews.lastObject == app->transport && entry(@"Layout", @"Genre Pane").state,
          "reset returns floating panes and restores the default dock positions");
    for (NSUInteger i = 0; i < app->panes.count; ++i) {
        check(app->categories.arrangedSubviews[i] == app->panes[i].enclosingScrollView &&
                  NSWidth(app->categories.arrangedSubviews[i].frame) > 90,
              "reset restores the category order and widths");
    }
    choose(@"Appearance", @"Light");
    checkTheme(app);
    choose(@"Appearance", @"Dark");
    checkTheme(app);
    NSColor *dark = [ThemeColor(@"background") colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    choose(@"Appearance", @"Gruvbox Dark Medium");
    check(![dark isEqual:[ThemeColor(@"background") colorUsingColorSpace:NSColorSpace.sRGBColorSpace]],
          "switching between dark themes loads a different palette");
    check([NSApp.appearance.name isEqual:NSAppearanceNameDarkAqua] &&
              entry(@"Appearance", @"Gruvbox Dark Medium").state &&
              app->appearanceChoice.indexOfSelectedItem == 3,
          "the menu and appearance panel share the selected theme");
    checkTheme(app);
    choose(@"Appearance", @"Follow System");
    check(!NSApp.appearance && app->appearanceChoice.indexOfSelectedItem == 0, "restore the system theme");
}

static void checkTabPaging(Browser *app) {
    std::vector<LibraryTab> overflow;
    for (NSString *title in @[
             @"Local", @"One", @"Two", @"Three", @"Four", @"Five", @"Six", @"Seven", @"Eight",
             @"Long label that should be truncated"
         ]) {
        overflow.push_back({title, title});
    }
    [app->libraryBar displayTabs:overflow selected:9];
    [app->window layoutIfNeeded];
    NSButton *back = toolbarButton(app, @"previousTabPage");
    NSButton *next = toolbarButton(app, @"nextTabPage");
    NSButton *add = toolbarButton(app, @"addTab");
    auto visible = [&] { return libraryTabs(app).visibleRect; };
    NSRect lastPage = visible();
    check(NSMaxX(lastPage) == NSWidth(libraryTabs(app).bounds) && NSMinX(lastPage) > 0 &&
              fmod(NSWidth(lastPage) - 8, 130) == 0 && !back.hidden && !next.hidden && back.enabled &&
              !next.enabled && NSMaxX(add.frame) == NSMinX(back.frame) &&
              NSMaxX(back.frame) == NSMinX(next.frame),
          "overflow reveals the last tab and groups the pager after the add button");
    NSRect group = add.frame;
    [back performClick:nil];
    waitFor(app, "paging moves one whole tab", ^bool {
        return NSMinX(libraryTabs(app).visibleRect) == NSMinX(lastPage) - 130;
    });
    overflow[9].title = @"Renamed";
    [app->libraryBar displayTabs:overflow selected:9];
    check(NSMinX(visible()) == NSMinX(lastPage) - 130 && libraryTabs(app).selectedSegment == 9 &&
              NSEqualRects(group, add.frame) && next.enabled,
          "paging and a background refresh preserve selection and the visible page");
    [next performClick:nil];
    waitFor(app, "paging forward stops at the last tab", ^bool {
        return NSEqualRects(libraryTabs(app).visibleRect, lastPage) && !next.enabled;
    });
    [app->libraryBar displayTabs:overflow selected:0];
    check(NSMinX(visible()) == 0 && !back.enabled && next.enabled, "selection reveals the first page");
    NSRect original = app->window.frame;
    NSRect narrow = original;
    narrow.size.width = app->window.minSize.width;
    [app->libraryBar displayTabs:overflow selected:9];
    [app->window setFrame:narrow display:YES];
    [app->window layoutIfNeeded];
    check(NSWidth(visible()) < NSWidth(lastPage) && NSMaxX(visible()) == NSMaxX(lastPage) && !next.enabled,
          "resizing keeps the selected last tab fully visible");
    [app->window setFrame:original display:YES];
    [app->window layoutIfNeeded];
    check(NSEqualRects(visible(), lastPage), "growing the window fills empty tab slots");
    [app->libraryBar displayTabs:overflow selected:0];
    [next performClick:nil];
    waitFor(app, "scroll one tab away from Local", ^bool {
        return NSMinX(libraryTabs(app).visibleRect) == 130;
    });
    overflow.erase(overflow.begin() + 2);
    [app->libraryBar displayTabs:overflow selected:0];
    check(NSMinX(visible()) == 130, "closing a background tab keeps the page being browsed");
    [app syncTabs];
    check(back.hidden && next.hidden && NSMinX(visible()) == 0, "the pager retires when all tabs fit");
}

static void checkConnections(TestBrowser *test, bool interactive) {
    Browser *app = test;
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    auto field = [&](NSString *key) {
        NSControl *control = findControl(app->window.attachedSheet.contentView, key);
        check(control != nil, key.UTF8String);
        return control;
    };
    auto list = [&] { return (NSTableView *)field(@"connections"); };
    auto openEditor = [&] {
        [toolbarButton(app, @"addTab") performClick:nil];
        NSWindow *sheet = app->window.attachedSheet;
        [sheet layoutIfNeeded];
        check([sheet.title isEqual:@"Connections"] && centered(sheet, app->window),
              "open the Connections editor");
        check(interactive || sheet.alphaValue == 0, "background sheet stays invisible");
        auto bounds = [&](NSView *view) { return [view convertRect:view.bounds toView:nil]; };
        CGFloat gap = NSMinY(bounds(field(@"playback"))) - NSMaxY(bounds(field(@"apply")));
        check(gap >= 4 && gap <= 20, "the action row sits just below the playback option");
    };
    auto press = [&](NSString *key) { [field(key) performClick:nil]; };
    auto popup = [&](NSString *key) { return (NSPopUpButton *)field(key); };
    auto choose = [&](NSString *key, NSString *title) {
        auto *button = popup(key);
        check(button.enabled && [button itemWithTitle:title], "streaming option is available");
        [button selectItemWithTitle:title];
        [button sendAction:button.action to:button.target];
    };
    auto finish = [&](NSString *key) {
        NSWindow *sheet = app->window.attachedSheet;
        press(key);
        waitFor(app, "close connection editor", ^bool {
            return app->window.attachedSheet != sheet;
        });
    };
    auto respond = [&](NSWindow *parent, NSModalResponse response) {
        check(parent.attachedSheet != nil, "confirmation sheet is present");
        [parent endSheet:parent.attachedSheet returnCode:response];
        waitFor(app, "close confirmation sheet", ^bool {
            return !parent.attachedSheet;
        });
    };
    auto select = [&](NSInteger row) {
        [list() selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    };
    auto toggle = [&](NSInteger row) {
        NSButton *box = [list() viewAtColumn:0 row:row makeIfNecessary:YES];
        check([box isKindOfClass:NSButton.class], "connection has an independent checkbox");
        NSInteger before = box.state;
        click(box, NSMakePoint(NSMidX(box.bounds), NSMidY(box.bounds)));
        check(box.state != before, "one click toggles the checkbox");
    };
    auto type = [&](NSString *key, NSString *value) {
        NSTextField *input = (NSTextField *)field(key);
        check([input.window makeFirstResponder:input], "focus connection field");
        NSTextView *editor = (NSTextView *)input.currentEditor;
        check(editor != nil, "connection field accepts edits");
        [editor insertText:value replacementRange:NSMakeRange(0, editor.string.length)];
        [input.window makeFirstResponder:nil];
    };
    check(libraryTabs(app).selectedSegment == 0 && libraryTabs(app).segmentCount == 1 &&
              !app->window.attachedSheet,
          "a saved server does not override Local on startup");
    NSArray *saved = [prefs arrayForKey:@"CarbonConnections"];
    check(saved.count == 1 && [saved[0][@"password"] isEqual:@"test-only"] &&
              ![prefs objectForKey:@"ServerPassword"],
          "the original server and password migrate into a single saved profile");
    openEditor();
    check(list().numberOfRows == 1 && [field(@"password").stringValue isEqual:@"test-only"],
          "the saved server can be edited without connecting");
    check(NSWidth(field(@"ws").frame) >= 64 && NSWidth(field(@"http").frame) == NSWidth(field(@"ws").frame),
          "both port fields have usable widths");
    check(popup(@"transcode").selectedTag == MC_REMOTE_TRANSCODE_ORIGINAL && !field(@"format").enabled,
          "existing profiles stream original files by default");
    choose(@"transcode", @"Transcode unrecognized formats");
    choose(@"bitrate", @"96 kbps");
    choose(@"format", @"Opus");
    check([field(@"password").stringValue isEqual:@"test-only"], "encoding changes preserve credentials");
    type(@"ws", @"7907");
    check(!field(@"password").stringValue.length, "changing endpoint clears the previous password");
    type(@"password", @"discard");
    toggle(0);
    finish(@"cancel");
    check(!app->remoteTabs.count && [saved isEqual:[prefs arrayForKey:@"CarbonConnections"]],
          "cancel discards connection and credential changes");
    openEditor();
    toggle(0);
    finish(@"apply");
    waitFor(app, "failed attempt completes", ^bool {
        return !app->pendingRemote;
    });
    check(!app->window.attachedSheet && ![prefs objectForKey:@"SelectedConnectionID"] &&
              libraryTabs(app).segmentCount == 2 && libraryTabs(app).selectedSegment == 0,
          "a failed connection keeps its tab and leaves Local usable");
    auto offline = [&](NSInteger index) {
        NSImage *icon = [libraryTabs(app) imageForSegment:index];
        NSString *hint = [libraryTabs(app) toolTipForSegment:index];
        return icon && icon != ThemeIcon(@"network-server") && [hint containsString:@"Offline"] &&
               [hint containsString:@"retry"];
    };
    check(offline(1) && [[libraryTabs(app) labelForSegment:1] isEqual:@"127.0.0.1"],
          "an offline tab keeps its name and shows a distinct icon and retry hint");
    RemoteTab *failed = app->remoteTabs.firstObject;
    check(!app->horizontal.hidden, "a background failure leaves the selected library visible");
    click(libraryTabs(app), NSMakePoint(NSMaxX(libraryTabs(app).bounds) - 70, 13));
    check(app->pendingRemote == failed && !offline(1) && libraryTabs(app).selectedSegment == 1,
          "click selects the offline tab immediately while retrying");
    waitFor(app, "retry completes", ^bool {
        return !app->pendingRemote;
    });
    check(offline(1) && app->remoteTabs.count == 1 && app->remoteTabs.firstObject == failed &&
              !app->window.attachedSheet,
          "a repeated failure keeps one editable tab");
    check(libraryTabs(app).selectedSegment == 1 && app->activeRemote == failed && [app browsingRemote] &&
              !app->rows.list && !app->library,
          "the disconnected tab stays selected without exposing the previous library");
    [app->window layoutIfNeeded];
    auto message = (NSTextField *)findControl(app->root, @"connectionMessage");
    NSString *detail = [[libraryTabs(app) toolTipForSegment:1] componentsSeparatedByString:@"\n"].lastObject;
    check(message && !message.hiddenOrHasHiddenAncestor && [message.stringValue containsString:detail] &&
              app->sidebar.hiddenOrHasHiddenAncestor && app->tracks.hiddenOrHasHiddenAncestor &&
              app->categories.hiddenOrHasHiddenAncestor,
          "the selected server's connection error replaces the library panes");
    NSRect messageFrame = [message convertRect:message.bounds toView:nil];
    NSRect bar = [app->libraryBar convertRect:app->libraryBar.bounds toView:nil];
    NSRect player = [app->transport convertRect:app->transport.bounds toView:nil];
    check(std::abs(NSMidX(messageFrame) - NSMidX(bar)) < 1 &&
              std::abs(NSMidY(messageFrame) - (NSMinY(bar) + NSMaxY(player)) / 2) < 1,
          "the connection error is centered between the tab bar and transport");
    NSAttributedString *formatted = [message.attributedStringValue copy];
    click(message, NSMakePoint(NSMidX(message.bounds), NSHeight(message.bounds) * 0.75));
    [app->window displayIfNeeded];
    check(!message.selectable && !message.currentEditor, "the connection error cannot be selected");
    check([message.attributedStringValue isEqualToAttributedString:formatted],
          "clicking the connection error preserves its formatting");
    /* a centered field can still draw its attributed text flush left. */
    NSBitmapImageRep *bitmap = [message bitmapImageRepForCachingDisplayInRect:message.bounds];
    [message cacheDisplayInRect:message.bounds toBitmapImageRep:bitmap];
    NSInteger left = bitmap.pixelsWide, right = 0;
    for (NSInteger y = 0; y < bitmap.pixelsHigh; y += 2) {
        for (NSInteger x = 0; x < bitmap.pixelsWide; x += 2) {
            if ([bitmap colorAtX:x y:y].alphaComponent > 0.3) {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
    }
    check(left < right && left > 0 && std::abs(left + right - bitmap.pixelsWide) <= 8,
          "the rendered error text has equal margins");
    auto reconnect = (NSButton *)findControl(app->root, @"reconnectButton");
    check(reconnect && !reconnect.hiddenOrHasHiddenAncestor && [reconnect.title isEqual:@"Reconnect"],
          "a disconnected library offers Reconnect");
    NSRect buttonFrame = [reconnect convertRect:reconnect.bounds toView:nil];
    check(NSMaxY(buttonFrame) < NSMinY(messageFrame) && std::abs(NSMidX(buttonFrame) - NSMidX(bar)) < 1,
          "Reconnect is centered below the error");
    click(reconnect, NSMakePoint(NSMidX(reconnect.bounds), NSMidY(reconnect.bounds)));
    check(app->pendingRemote == failed && reconnect.hidden && !message.hidden &&
              [message.stringValue containsString:@"Connecting"],
          "Reconnect retries the selected server and hides the button during the attempt");
    waitFor(app, "button retry completes", ^bool {
        return !app->pendingRemote;
    });
    check(!reconnect.hidden && offline(1) && app->activeRemote == failed && app->remoteTabs.count == 1,
          "failed retry restores Reconnect on the same tab");
    openEditor();
    check([field(@"password").stringValue isEqual:@"test-only"], "failed profile remains editable");
    toggle(0);
    type(@"password", @"");
    finish(@"apply");
    check([[[prefs arrayForKey:@"CarbonConnections"] firstObject][@"password"] length] == 0 &&
              !app->remoteTabs.count,
          "save credentials without connecting");
    check(message.hidden && reconnect.hidden && !app->sidebar.hiddenOrHasHiddenAncestor &&
              !app->tracks.hiddenOrHasHiddenAncestor,
          "returning to Local restores the library panes");
    openEditor();
    press(@"remove");
    respond(app->window.attachedSheet, NSAlertSecondButtonReturn);
    check(list().numberOfRows == 1, "cancel deletion keeps the connection");
    press(@"remove");
    respond(app->window.attachedSheet, NSAlertFirstButtonReturn);
    check(list().numberOfRows == 0 && !field(@"host").enabled, "removing the last row clears the editor");
    finish(@"apply");
    check(![prefs arrayForKey:@"CarbonConnections"].count, "apply removes the saved profile");

    auto configure = [&](NSString *name, const char *portKey, const char *passwordKey) {
        type(@"name", name);
        type(@"host", @"127.0.0.1");
        type(@"password", Text(getenv(passwordKey)));
        type(@"ws", Text(getenv(portKey)));
        check([field(@"password").stringValue isEqual:Text(getenv(passwordKey))],
              "a new connection can be filled in from top to bottom");
    };
    openEditor();
    configure(@"Studio", "CARBON_TEST_STUDIO_PORT", "CARBON_TEST_STUDIO_PASSWORD");
    press(@"playback");
    check(!field(@"transcode").enabled && !field(@"bitrate").enabled && !field(@"format").enabled,
          "controlling server playback disables stream settings");
    press(@"new");
    configure(@"studio", "CARBON_TEST_HOME_PORT", "CARBON_TEST_HOME_PASSWORD");
    check(!field(@"apply").enabled, "duplicate names disable saving");
    type(@"name", @"Home");
    type(@"http", Text(getenv("CARBON_TEST_HOME_AUDIO_PORT")));
    check(field(@"transcode").enabled && popup(@"transcode").selectedTag == MC_REMOTE_TRANSCODE_ORIGINAL,
          "new profiles default to streaming original files");
    toggle(1);
    select(0);
    check([field(@"name").stringValue isEqual:@"Studio"] &&
              [field(@"password").stringValue isEqual:Text(getenv("CARBON_TEST_STUDIO_PASSWORD"))],
          "selecting another row preserves edits and keeps credentials separate");
    finish(@"apply");
    waitFor(app, "connect only the checked server", ^bool {
        return !app->pendingRemote && [app browsingRemote] && app->rows.list && !app->sources.empty();
    });
    check(app->remoteTabs.count == 1 && [prefs arrayForKey:@"CarbonConnections"].count == 2 &&
              app->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE,
          "Studio controls its server");
    for (NSString *name in @[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]) {
        app->window.appearance = [NSAppearance appearanceNamed:name];
        checkLibraryTabs(app);
    }
    app->window.appearance = nil;
    RemoteTab *studio = app->activeRemote;
    openEditor();
    check(field(@"host").enabled && [field(@"name").stringValue isEqual:@"Studio"], "edit an open connection");
    type(@"name", @"Office");
    finish(@"apply");
    check(app->activeRemote == studio && [[libraryTabs(app) labelForSegment:1] isEqual:@"Office"],
          "renaming an open connection preserves its session and updates the tab");
    openEditor();
    type(@"http", @"7999");
    check(!field(@"password").stringValue.length, "changing a live endpoint clears its password");
    type(@"password", Text(getenv("CARBON_TEST_STUDIO_PASSWORD")));
    finish(@"apply");
    waitFor(app, "reconnect the edited endpoint", ^bool {
        return !app->pendingRemote && app->activeRemote && app->activeRemote != studio;
    });
    RemoteTab *updated = app->activeRemote;
    check(app->remoteTabs.count == 1, "an edited endpoint replaces its old tab");
    openEditor();
    toggle(1);
    type(@"ws", @"1");
    finish(@"apply");
    waitFor(app, "Home fails alongside Office", ^bool {
        return !app->pendingRemote;
    });
    check(libraryTabs(app).segmentCount == 3 && offline(2) && app->activeRemote == updated &&
              libraryTabs(app).selectedSegment == 1 && app->playbackRemote == updated,
          "a failed tab leaves the active server and playback alone");
    dragLibraryTab(app, 2, 1);
    check([[libraryTabs(app) labelForSegment:1] isEqual:@"Home"] && offline(1) &&
              libraryTabs(app).selectedSegment == 2 && !app->pendingRemote && app->activeRemote == updated &&
              app->playbackRemote == updated,
          "dragging an offline tab moves its badge without retrying or switching libraries");
    dragLibraryTab(app, 1, 2);
    openEditor();
    select(1);
    type(@"ws", Text(getenv("CARBON_TEST_HOME_PORT")));
    type(@"password", Text(getenv("CARBON_TEST_HOME_PASSWORD")));
    finish(@"apply");
    waitFor(app, "connect Home", ^bool {
        return !app->pendingRemote && libraryTabs(app).selectedSegment == 2 && app->rows.list;
    });
    check([libraryTabs(app) imageForSegment:2] == ThemeIcon(@"network-server") &&
              [[libraryTabs(app) toolTipForSegment:2] isEqual:@"Home"],
          "correcting the offline server restores its regular icon and tooltip");
    check(app->playback->Status().destination == MC_PLAYBACK_DESTINATION_LOCAL, "Home streams locally");
    check(libraryTabs(app).segmentCount == 3 && app->remoteTabs.firstObject == updated,
          "both server tabs stay open alongside Local");
    openEditor();
    check([(NSButton *)[list() viewAtColumn:0 row:0 makeIfNecessary:YES] state] &&
              [(NSButton *)[list() viewAtColumn:0 row:1 makeIfNecessary:YES] state],
          "the editor shows both connected servers checked");
    choose(@"transcode", @"Always transcode");
    choose(@"bitrate", @"128 kbps");
    choose(@"format", @"FLAC (lossless)");
    check(field(@"bitrate").hidden, "FLAC has no target bitrate control");
    select(0);
    check(!field(@"bitrate").enabled && popup(@"transcode").selectedTag == MC_REMOTE_TRANSCODE_ORIGINAL,
          "Office keeps its own options");
    select(1);
    check(popup(@"format").selectedTag == MC_REMOTE_TRANSCODER_FLAC && popup(@"bitrate").selectedTag == 128,
          "each draft retains its streaming options");
    finish(@"apply");
    waitFor(app, "Home reconnects after changing encoding", ^bool {
        return !app->pendingRemote && libraryTabs(app).selectedSegment == 2 && app->rows.count == 150 &&
               !app->rows.pending;
    });
    openEditor();
    check(popup(@"format").selectedTag == MC_REMOTE_TRANSCODER_FLAC && popup(@"bitrate").selectedTag == 128,
          "saved stream options reopen with Home");
    finish(@"cancel");
    checkLibraryScrolling(app);

    /* editing the background stream must leave the controlling server selected. */
    libraryTabs(app).selectedSegment = 1;
    [app chooseLibrary:libraryTabs(app)];
    check(app->activeRemote == updated, "Office is selected before editing Home");
    openEditor();
    select(1);
    choose(@"transcode", @"Original");
    check(!field(@"format").enabled, "turning off transcoding disables the format picker");
    finish(@"apply");
    waitFor(app, "Home reconnects in the background", ^bool {
        return [libraryTabs(app) imageForSegment:2] == ThemeIcon(@"network-server") &&
               [[libraryTabs(app) labelForSegment:2] isEqual:@"Home"] && !app->pendingRemote;
    });
    check(app->activeRemote == updated && app->playbackRemote == updated,
          "changing Home's stream leaves Office selected and in control");
    openEditor();
    select(1);
    choose(@"transcode", @"Transcode unrecognized formats");
    check(popup(@"format").selectedTag == MC_REMOTE_TRANSCODER_FLAC, "Original retains the preferred encoder");
    finish(@"apply");
    waitFor(app, "Home restores its preferred encoder", ^bool {
        return [[libraryTabs(app) labelForSegment:2] isEqual:@"Home"] && !app->pendingRemote;
    });
    libraryTabs(app).selectedSegment = 2;
    [app chooseLibrary:libraryTabs(app)];
    auto closeTab = [&](NSInteger index) {
        NSSegmentedControl *tabs = libraryTabs(app);
        NSButton *button = nil;
        for (NSView *view in tabs.superview.subviews) {
            if ([view isKindOfClass:NSButton.class] &&
                [view.toolTip isEqual:[@"Close " stringByAppendingString:[tabs labelForSegment:index]]]) {
                button = (NSButton *)view;
            }
        }
        check(button != nil, "remote tab has a close button");
        click(button, NSMakePoint(NSMidX(button.bounds), NSMidY(button.bounds)));
        check(app->window.attachedSheet != nil, "clicking the close button asks for confirmation");
    };
    click(libraryTabs(app), NSMakePoint(NSMidX(libraryTabs(app).bounds), 13));
    check(libraryTabs(app).selectedSegment == 1 &&
              app->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE,
          "clicking Office restores its playback destination");
    click(libraryTabs(app), NSMakePoint(NSMaxX(libraryTabs(app).bounds) - 70, 13));
    check(libraryTabs(app).segmentCount == 3 && libraryTabs(app).selectedSegment == 2,
          "choosing an open profile focuses the existing tab");
    auto middleClick = [&](CGFloat x) {
        auto *tabs = libraryTabs(app);
        for (auto type : {NSEventTypeOtherMouseDown, NSEventTypeOtherMouseUp}) {
            NSEvent *mouse = mouseEvent(tabs, type, NSMakePoint(x, 13));
            CGEventRef event = mouse.CGEvent;
            CGEventSetIntegerValueField(event, kCGMouseEventButtonNumber, kCGMouseButtonCenter);
            [app->window sendEvent:[NSEvent eventWithCGEvent:event]];
        }
    };
    middleClick(65);
    check(!app->window.attachedSheet, "middle click never closes Local");
    dragLibraryTab(app, 1, 0);
    middleClick(65);
    check(app->window.attachedSheet && libraryTabs(app).selectedSegment == 2,
          "middle click asks before closing a reordered background tab without selecting it");
    respond(app->window, NSAlertSecondButtonReturn);
    closeTab(0);
    check(libraryTabs(app).selectedSegment == 2,
          "clicking the moved close button leaves Home selected");
    respond(app->window, NSAlertSecondButtonReturn);
    dragLibraryTab(app, 0, 1);
    check(libraryTabs(app).segmentCount == 3 && libraryTabs(app).selectedSegment == 2,
          "cancel keeps both tabs and leaves Home selected");
    closeTab(1);
    respond(app->window, NSAlertFirstButtonReturn);
    check(libraryTabs(app).segmentCount == 2 && libraryTabs(app).selectedSegment == 1 &&
              [[libraryTabs(app) labelForSegment:1] isEqual:@"Home"] && [app browsingRemote],
          "closing a background tab leaves Home connected");
    closeTab(1);
    respond(app->window, NSAlertFirstButtonReturn);
    check(![app browsingRemote] && libraryTabs(app).segmentCount == 1 &&
              [prefs arrayForKey:@"CarbonConnections"].count == 2,
          "closing the active tab returns to Local and preserves saved servers");
    openEditor();
    toggle(0);
    toggle(1);
    finish(@"apply");
    waitFor(app, "open both checked tabs", ^bool {
        return app->remoteTabs.count == 2 && !app->pendingRemote && [app browsingRemote];
    });
    openEditor();
    toggle(1);
    finish(@"apply");
    waitFor(app, "unchecking Home leaves Office open", ^bool {
        return app->remoteTabs.count == 1 && !app->pendingRemote;
    });
    click(libraryTabs(app), NSMakePoint(NSMaxX(libraryTabs(app).bounds) - 70, 13));
    waitFor(app, "select Office", ^bool {
        return [app browsingRemote] && !app->pendingRemote && !app->sources.empty();
    });
    checkSettingsMenu(app);
    checkServerSettings(app);
    [app openURI:nil];
    check(app->window.attachedSheet && centered(app->window.attachedSheet, app->window),
          "open audio dialog centers over the library");
    respond(app->window, NSAlertSecondButtonReturn);
    __weak RemoteTab *session = app->activeRemote;
    auto firstSource = std::find_if(app->sourcePaneRows.begin(), app->sourcePaneRows.end(),
                                    [](const auto &row) { return row.kind == SourcePaneRow::Source; });
    check(firstSource != app->sourcePaneRows.end(), "the remote sidebar shows a source");
    NSInteger sourceRow = firstSource - app->sourcePaneRows.begin();
    NSString *sourceTitle = sidebarTitle(app, sourceRow);
    NSInteger count = app->sidebar.numberOfRows;
    test.sidebarReloads = 0;
    [app localLibrary:nil];
    check(session && libraryTabs(app).selectedSegment == 0 && libraryTabs(app).segmentCount == 2,
          "browsing Local keeps the remote session alive without selecting Remote");
    check(![prefs objectForKey:@"SelectedConnectionID"], "choosing Local saves the library selection");
    for (const auto &entry : app->sourcePaneRows) {
        check(entry.kind != SourcePaneRow::Source && entry.kind != SourcePaneRow::Playlist,
              "switching libraries retires old source and playlist actions immediately");
    }
    check(app->sidebar.numberOfRows == count && [sidebarTitle(app, sourceRow) isEqual:sourceTitle] &&
              ![app tableView:app->sidebar shouldSelectRow:sourceRow],
          "the previous source stays visible and inert while the library loads");
    waitFor(app, "source rows become selectable again", ^bool {
        return !app->sources.empty() && [app tableView:app->sidebar shouldSelectRow:sourceRow];
    });
    check(test.sidebarReloads == 1, "sources and playlists replace the sidebar together");
    check(app->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE,
          "browsing Local leaves server playback attached");
    closeTab(1);
    respond(app->window, NSAlertFirstButtonReturn);
    check(![prefs arrayForKey:@"OpenConnectionIDs"].count, "closing a tab also unchecks it for startup");
    check(!app->remoteTabs.count && app->playback->Status().destination == MC_PLAYBACK_DESTINATION_LOCAL,
          "closing the controlling server from Local restores the local transport");
    checkTabPaging(app);
}

+ (int)checkApplication:(const char *)fixture {
    @autoreleasepool {
        const bool restoreRemote = std::string_view(fixture) == "--restore-remote";
        const bool restoreLocal = std::string_view(fixture) == "--restore-local";
        if (!restoreRemote && !restoreLocal) {
            /* divider drags and column widths from a previous fixture affect this window. */
            [NSUserDefaults.standardUserDefaults
                removePersistentDomainForName:NSProcessInfo.processInfo.processName];
        }
        NSApplication *application = NSApplication.sharedApplication;
        const bool interactive = [NSProcessInfo.processInfo.environment[@"CARBON_TEST_INTERACTIVE"] boolValue];
        const auto policy =
            interactive ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyProhibited;
        [application setActivationPolicy:policy];
        check(application.activationPolicy == policy, "set test activation policy");
        if (!interactive) {
            [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidBecomeActiveNotification
                                                            object:application
                                                             queue:nil
                                                        usingBlock:^(NSNotification *) {
                                                            check(false, "background test took focus");
                                                        }];
        }
        [application finishLaunching];
        NSString *summary = @"song count: 2  ·  running time: 1:05";
        check([[TrackResults summaryForCount:2 seconds:65 bytes:0] isEqual:summary],
              "a zero byte total leaves only the song count and running time");
        check([[TrackResults summaryForCount:2 seconds:65
                                       bytes:1] hasPrefix:[summary stringByAppendingString:@"  ·  size: "]],
              "a nonzero total includes the size");
        /* an unused loopback endpoint lets the real session fail without a server. */
        NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
        if (!restoreRemote && !restoreLocal) {
            [prefs setObject:@"127.0.0.1" forKey:@"ServerHost"];
            [prefs setBool:NO forKey:@"RemoteLibrarySelected"];
            [prefs setObject:@"1" forKey:@"WebSocketPort"];
            [prefs setObject:@"test-only" forKey:@"ServerPassword"];
        }
        TestBrowser *test = [TestBrowser new];
        Browser *app = test;
        [app applicationDidFinishLaunching:[NSNotification
                                               notificationWithName:NSApplicationDidFinishLaunchingNotification
                                                             object:application]];
        if (restoreRemote || restoreLocal) {
            waitFor(app, "Office starts offline", ^bool {
                return libraryTabs(app).segmentCount == 3 && !app->pendingRemote &&
                       [[libraryTabs(app) toolTipForSegment:1] containsString:@"Offline"] &&
                       libraryTabs(app).selectedSegment == (restoreRemote ? 1 : 2) &&
                       app->horizontal.hidden == restoreRemote;
            });
            puts("offline");
            fflush(stdout);
            waitFor(app, "recover Office without clicking its tab", ^bool {
                return libraryTabs(app).segmentCount == 3 &&
                       [[libraryTabs(app) labelForSegment:1] isEqual:@"Office"] &&
                       [[libraryTabs(app) labelForSegment:0] isEqual:@"Home"] &&
                       [libraryTabs(app) imageForSegment:1] == ThemeIcon(@"network-server") &&
                       [libraryTabs(app) imageForSegment:0] == ThemeIcon(@"network-server") &&
                       !app->pendingRemote && app->rows.list && !app->sources.empty();
            });
            check(libraryTabs(app).selectedSegment == (restoreRemote ? 1 : 2) &&
                      [app browsingRemote] == restoreRemote,
                  "background connections preserve the last active tab");
            [app->window layoutIfNeeded];
            check(app->horizontal.arrangedSubviews.lastObject == app->sideView &&
                      NSWidth(app->sideView.frame) < NSWidth(app->vertical.frame),
                  "Sources restores on the right with its own width");
            dragDivider(app, app->horizontal);
            /* switching to the second server after launch must reuse its live session. */
            libraryTabs(app).selectedSegment = 0;
            [app chooseLibrary:libraryTabs(app)];
            waitFor(app, "select Home", ^bool {
                return !app->pendingRemote && libraryTabs(app).selectedSegment == 0 &&
                       app->activeRemote == app->remoteTabs.lastObject;
            });
            app->search.stringValue = @"Song 123";
            [app refresh];
            waitFor(app, "Home has the tone fixture", ^bool {
                return !app->rows.pending && app->rows.count == 1;
            });
            [app playSelection:nil];
            waitFor(app, "the remote track plays through local output", ^bool {
                auto state = app->playback->State();
                return state && state->stream == MC_PLAYBACK_STREAM_PLAYING;
            });
            check(app->playback->Control(MC_PLAYBACK_STOP) == MC_OK && app->playback->ClearQueue() == MC_OK,
                  "stop remote streaming");

            if (restoreRemote) {
                [app showConnections:nil];
                NSWindow *sheet = app->window.attachedSheet;
                auto *mode = (NSPopUpButton *)findControl(sheet.contentView, @"transcode");
                check(mode && mode.selectedTag == MC_REMOTE_TRANSCODE_UNRECOGNIZED,
                      "Home reopens in automatic mode");
                [mode selectItemWithTag:MC_REMOTE_TRANSCODE_ALWAYS];
                [mode sendAction:mode.action to:mode.target];
                [findControl(sheet.contentView, @"apply") performClick:nil];
                waitFor(app, "Home applies always transcode", ^bool {
                    return !app->window.attachedSheet && !app->pendingRemote && app->rows.list &&
                           libraryTabs(app).selectedSegment == 0;
                });
            }
            libraryTabs(app).selectedSegment = 2;
            [app chooseLibrary:libraryTabs(app)];
            check(![app browsingRemote] && libraryTabs(app).selectedSegment == 2,
                  "selecting the moved Local tab opens the local library");
            [app applicationWillTerminate:[NSNotification
                                              notificationWithName:NSApplicationWillTerminateNotification
                                                            object:application]];
            if (restoreLocal) {
                [prefs removePersistentDomainForName:NSProcessInfo.processInfo.processName];
            }
            [prefs synchronize];
            return 0;
        }
        check([app->window.title isEqual:@"musikcube"] &&
                  [NSApp.mainMenu.itemArray.firstObject.submenu itemWithTitle:@"Quit musikcube"],
              "the main window and application menu use the musikcube name");
        checkConnections(test, interactive);
        [app showAppearance:nil];
        check(centered(app->settingsPanel, app->window), "settings open centered over the library");
        checkSettingsMenu(app);
        check(app->appearanceChoice.window == app->settingsPanel, "theme control in settings dialog");
        check(NSApp.appearance == nil && app->appearanceChoice.indexOfSelectedItem == 0,
              "default follows system theme");
        for (NSInteger i : {2, 1, 0}) {
            [app->appearanceChoice selectItemAtIndex:i];
            [NSApp sendAction:app->appearanceChoice.action to:app from:app->appearanceChoice];
            check(i == 0 ? NSApp.appearance == nil
                         : [NSApp.appearance.name
                               isEqual:i == 2 ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua],
                  "toolbar switches appearance");
        }
        check(app->visualizerChoice.numberOfItems == api::ListVisualizers(*app->core).size(),
              "visualizer selector lists installed providers");
        check(app->sidebar.rowHeight == 26, "source rows match WTL height");
        check(NSHeight(app->summaryPanel.frame) == 26, "spectrum strip matches WTL height");
        check(NSHeight(app->transport.frame) == 64, "transport height includes vertical padding");
        auto top = (NSStackView *)app->shuffleButton.superview;
        auto bottom = (NSStackView *)app->playButton.superview;
        check(top.arrangedSubviews.count == 4 && bottom.arrangedSubviews.count == 4 &&
                  top.arrangedSubviews.lastObject == app->visualizerButton,
              "two rows of four transport buttons");
        [app->window layoutIfNeeded];
        NSRect previousTool = NSZeroRect;
        for (NSView *tool in app->libraryBar.arrangedSubviews) {
            if ([tool isKindOfClass:NSButton.class]) {
                check(((NSButton *)tool).action != app->visualizerButton.action,
                      "toolbar does not duplicate the transport visualizer");
                NSRect frame = tool.frame;
                check(NSEqualSizes(frame.size, NSMakeSize(24, 24)),
                      "toolbar buttons draw in equal 24-point squares");
                if (!NSIsEmptyRect(previousTool)) {
                    check(NSMinY(frame) == NSMinY(previousTool) && NSMinX(frame) - NSMaxX(previousTool) == 3,
                          "toolbar buttons align with uniform three-point gaps");
                }
                previousTool = frame;
            }
        }
        /* compare the drawn frames. AppKit can inset the alignment rectangles used by the stacks. */
        CGFloat rowGap = NSMinY([app->shuffleButton convertRect:app->shuffleButton.bounds toView:nil]) -
                         NSMaxY([app->playButton convertRect:app->playButton.bounds toView:nil]);
        for (NSStackView *row in @[ top, bottom ]) {
            CGFloat right = NSMaxX(row.arrangedSubviews.firstObject.frame);
            for (NSUInteger i = 1; i < row.arrangedSubviews.count; ++i) {
                NSRect frame = row.arrangedSubviews[i].frame;
                check(rowGap > 0 && NSMinX(frame) - right == rowGap,
                      "transport buttons have equal horizontal and vertical gaps");
                right = NSMaxX(frame);
            }
        }
        /* exercise AppKit clicks without opening menus or launching the visualizer. a click alone
        must never change a button's state, even when a command fails or is still pending. */
        for (NSView *group in @[ toolbarButton(app, @"equalizerButton").superview, top, bottom ]) {
            for (NSView *view in group.subviews) {
                if (![view isKindOfClass:NSButton.class]) {
                    continue;
                }
                NSButton *button = (NSButton *)view;
                SEL action = button.action;
                button.action = nil;
                [button performClick:nil];
                check(button.state == NSControlStateValueOff && !button.highlighted,
                      [NSString stringWithFormat:@"%@ releases after a click", button.toolTip].UTF8String);
                button.action = action;
            }
        }
        [app->shuffleButton performClick:nil];
        check(!app->shuffleButton.state, "shuffle stays off for an empty queue");
        for (NSString *name in @[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]) {
            app->window.appearance = [NSAppearance appearanceNamed:name];
            for (NSButton *button in top.arrangedSubviews) {
                button.state = NSControlStateValueOn;
                check(hasWhiteIcon(button), "selected mode icons are white in both themes");
                button.state = NSControlStateValueOff;
                if ([name isEqual:NSAppearanceNameAqua]) {
                    check(!hasWhiteIcon(button), "deselected light theme icons return to dark");
                }
            }
        }
        app->window.appearance = nil;
        [app configureOutput:nil];
        check([app->settingsPanel.title isEqual:@"Audio Settings"], "audio dialog opens");
        auto deviceConfig = api::ReadOutputConfiguration(*app->core);
        check(api::SelectOutputDevice(*app->core, deviceConfig.selectedDriver, "") == MC_OK, "select system default");
        auto devicePicker = [&]() -> NSPopUpButton * {
            [app configureOutput:nil];
            NSGridView *grid = (NSGridView *)app->settingsPanel.contentView.subviews.firstObject;
            return (NSPopUpButton *)[grid cellAtColumnIndex:1 rowIndex:1].contentView;
        };
        NSPopUpButton *picker = devicePicker();
        check([picker.selectedItem.title isEqual:@"System Default"] &&
                  [picker.selectedItem.representedObject[1] isEqual:@""],
              "default output is displayed explicitly");
        auto concrete = std::find_if(deviceConfig.devices.rbegin(), deviceConfig.devices.rend(),
                                     [](const auto &d) { return !d.id.empty(); });
        check(concrete != deviceConfig.devices.rend(), "test driver has a named device");
        check(api::SelectOutputDevice(*app->core, deviceConfig.selectedDriver, concrete->id) == MC_OK, "pin named device");
        picker = devicePicker();
        check([picker.selectedItem.representedObject[1] isEqual:Text(concrete->id)],
              "named device selected by ID");
        [picker selectItemWithTitle:@"System Default"];
        [NSApp sendAction:picker.action to:app from:picker];
        check(api::ReadOutputConfiguration(*app->core).selectedDevice.id.empty(), "picker restores system default");
        [app plugins:nil];
        check([app->settingsPanel.title isEqual:@"Plugin Settings"], "plugin dialog opens");
        checkPluginSettings(app);
        [app librarySettings:nil];
        check(centered(app->settingsPanel, app->window), "reused settings panel centers after resizing");
        check([app->settingsPanel.title isEqual:@"Library Settings"], "library dialog opens");
        [app->settingsPanel close];
        [app showActivity:nil];
        check(centered(app->activityPanel, app->window), "activity log centers over the library");
        [app->activityPanel close];
        [toolbarButton(app, @"equalizerButton") performClick:nil];
        check(app->equalizer.window == app->window && app->eqSliders.count == MC_EQUALIZER_BAND_COUNT,
              "equalizer pane opens");
        check(!toolbarButton(app, @"equalizerButton").state,
              "the Equalizer toolbar button releases while the pane is open");
        [app->eqPreset selectItemAtIndex:2];
        [NSApp sendAction:app->eqPreset.action to:app from:app->eqPreset];
        check(api::ReadEqualizer(*app->core)->bands[0].gain > 4, "preset updates DSP");
        [toolbarButton(app, @"equalizerButton") performClick:nil];
        check(!app->equalizer, "equalizer pane closes");
        check(app->core && app->library, "local library opens");
        check(app->indexer->AddPath(fixture) == MC_OK, "folder accepted");
        check(app->indexer->Schedule(MC_INDEXER_SCAN_LOCAL) == MC_OK, "scan scheduled");
        waitFor(app, "150 indexed tracks", ^{
            return app->tracks.numberOfRows == 150;
        });
        [app->window layoutIfNeeded];
        auto waitForKey = [&](NSWindow *window) {
            waitFor(app, "window receives key status", ^{
                NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                    untilDate:nil
                                                       inMode:NSDefaultRunLoopMode
                                                      dequeue:YES];
                if (event) {
                    [NSApp sendEvent:event];
                }
                return window.keyWindow;
            });
        };
        if (interactive) {
            [application activate];
            [app->window makeKeyAndOrderFront:nil];
            waitForKey(app->window);
        }
        auto checkPaneBorders = [&] {
            for (NSTableView *list in
                 @[ app->tracks, app->sidebar, app->panes[0], app->panes[1], app->panes[2] ]) {
                NSScrollView *scroll = list.enclosingScrollView;
                check(scroll.borderType == NSNoBorder, "library panes have no outer border");
                check(list.focusRingType == NSFocusRingTypeNone &&
                          scroll.focusRingType == NSFocusRingTypeNone && scroll.layer.borderWidth == 0,
                      "keyboard focus leaves the library panes without a highlighted border");
            }
        };
        for (NSView *target in @[ app->tracks, app->panes[1], app->sidebar, app->search, app->tracks ]) {
            check([app->window makeFirstResponder:target], "focus moves to requested control");
            if (!interactive) {
                /* exercise window activation without taking keyboard focus from the desktop. */
                [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidBecomeKeyNotification
                                                                  object:app->window];
            }
            checkPaneBorders();
        }
        if (interactive) {
            NSWindow *other = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 200, 100)
                                                          styleMask:NSWindowStyleMaskTitled
                                                            backing:NSBackingStoreBuffered
                                                              defer:NO];
            [other makeKeyAndOrderFront:nil];
            waitForKey(other);
            checkPaneBorders();
            [app->window makeKeyAndOrderFront:nil];
            waitForKey(app->window);
            [other orderOut:nil];
            checkPaneBorders();
        } else {
            check(!application.active && !app->window.keyWindow && app->window.alphaValue == 0 &&
                      app->window.ignoresMouseEvents,
                  "library stays in the background");
        }
        auto rowHeightOnScreen = [&] {
            return NSHeight([app->tracks convertRect:[app->tracks rectOfRow:0] toView:nil]);
        };
        auto checkEdges = [&] {
            NSRect viewport = [app->window contentRectForFrameRect:app->window.frame];
            NSRect transport =
                [app->window convertRectToScreen:[app->transport convertRect:app->transport.bounds toView:nil]];
            NSView *toolbar = app->root.arrangedSubviews.firstObject;
            NSRect tools = [app->window convertRectToScreen:[toolbar convertRect:toolbar.bounds toView:nil]];
            NSView *list = app->tracks.enclosingScrollView;
            NSRect listFrame = [app->window convertRectToScreen:[list convertRect:list.bounds toView:nil]];
            check(NSContainsRect(NSInsetRect(viewport, -1, -1), listFrame) &&
                      NSMinY(listFrame) >= NSMaxY(transport) - 1,
                  "track viewport stays above transport");
            check(std::abs(NSMinX(transport) - NSMinX(viewport)) <= 1 &&
                      std::abs(NSMinY(transport) - NSMinY(viewport)) <= 1 &&
                      std::abs(NSMaxX(transport) - NSMaxX(viewport)) <= 1 &&
                      std::abs(NSMaxY(tools) - NSMaxY(viewport)) <= 1,
                  "transport and toolbar fit physical window");
        };
        auto zoomKey = [&](NSString *key) {
            NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                              location:NSZeroPoint
                                         modifierFlags:NSEventModifierFlagCommand
                                             timestamp:0
                                          windowNumber:app->window.windowNumber
                                               context:nil
                                            characters:key
                           charactersIgnoringModifiers:key
                                             isARepeat:NO
                                               keyCode:0];
            check([NSApp.mainMenu performKeyEquivalent:event], "zoom shortcut handled");
            [app->window layoutIfNeeded];
            checkEdges();
        };
        CGFloat actualWidth = NSWidth(app->window.frame);
        CGFloat actualHeight = rowHeightOnScreen();
        zoomKey(@"+");
        check(NSWidth(app->window.frame) > actualWidth + 1, "zoom enlarges window");
        check(rowHeightOnScreen() > actualHeight + 1, "zoom in enlarges track rows");
        zoomKey(@"-");
        zoomKey(@"-");
        check(NSWidth(app->window.frame) < actualWidth - 1, "zoom shrinks window");
        check(rowHeightOnScreen() < actualHeight - 1, "zoom out shrinks track rows");
        zoomKey(@"0");
        check(std::abs(rowHeightOnScreen() - actualHeight) < 0.01, "actual size restores track rows");
        check(std::abs(NSWidth(app->window.frame) - actualWidth) <= 1, "actual size restores window width");
        NSRect originalWindow = app->window.frame;
        for (int step = 0; step < 5; ++step) {
            zoomKey(@"+");
        }
        NSRect resized = app->window.frame;
        resized.size.width -= 80;
        resized.size.height -= 40;
        [app->window setFrame:resized display:YES];
        [app->window layoutIfNeeded];
        checkEdges();
        for (int step = 0; step < 8; ++step) {
            zoomKey(@"-");
        }
        zoomKey(@"0");
        [app->window setFrame:originalWindow display:YES];
        [app->window layoutIfNeeded];
        checkEdges();
        auto volumeFrame = [app->volumePercent convertRect:app->volumePercent.bounds toView:app->root];
        auto bold = [](NSTextField *field, NSString *part) {
            auto index = [field.stringValue rangeOfString:part].location;
            NSFont *font = [field.attributedStringValue attribute:NSFontAttributeName
                                                          atIndex:index
                                                   effectiveRange:nil];
            return [NSFontManager.sharedFontManager traitsOfFont:font] & NSBoldFontMask;
        };
        auto songFrame = [app->song convertRect:app->song.bounds toView:app->root];
        check([app->song.stringValue isEqual:@"Nothing playing"] && !bold(app->song, @"Nothing playing") &&
                  app->credits.hidden && std::abs(NSMidY(songFrame) - NSMidY(volumeFrame)) <= 1,
              "idle transport centers the title beside the volume controls");
        [app displayTrack:MC_PLAYBACK_STOPPED stream:MC_PLAYBACK_STREAM_BUFFERING];
        [app->window layoutIfNeeded];
        auto titleY = [&] { return NSMidY([app->song convertRect:app->song.bounds toView:app->transport]); };
        auto pendingTitleY = titleY();
        check([app->song.stringValue isEqual:@"Loading…"] && !app->credits.hidden &&
                  !app->credits.stringValue.length,
              "loading reserves the credits line before metadata arrives");
        [app displayTrack:MC_PLAYBACK_PLAYING stream:MC_PLAYBACK_STREAM_PLAYING];
        check([app->song.stringValue isEqual:@"Loading…"], "late metadata does not flash the idle title");
        [app displayTrack:MC_PLAYBACK_STOPPED stream:MC_PLAYBACK_STREAM_OPEN_FAILED];
        check([app->song.stringValue isEqual:@"Nothing playing"], "failed open clears loading");
        NSSlider *volume = app->volume;
        double savedVolume = volume.doubleValue;
        volume.doubleValue = volume.maxValue;
        check([app->window makeFirstResponder:volume] && volume.focusRingType == NSFocusRingTypeNone,
              "full volume accepts keyboard focus without the native slider ring");
        NSBitmapImageRep *fullVolume = render(volume, volume.bounds, ^{
            [volume drawRect:volume.bounds];
        });
        /* vary native knob metrics without resizing the view, then repaint just AppKit's narrow track. */
        NSControlSize size = volume.controlSize;
        NSBitmapImageRep *partial = render(volume, volume.bounds, ^{
            volume.controlSize = NSControlSizeLarge;
            [volume drawRect:volume.bounds];
            volume.controlSize = size;
            NSRect strip = NSInsetRect(volume.bounds, 0, (NSHeight(volume.bounds) - 4) / 2);
            [NSBezierPath clipRect:strip];
            [volume drawRect:strip];
        });
        for (NSInteger x = 0; x < fullVolume.pixelsWide / 2; ++x) {
            for (NSInteger y = 0; y < fullVolume.pixelsHigh; ++y) {
                check(matchesColor([partial colorAtX:x y:y], [fullVolume colorAtX:x y:y]),
                      "a partial volume redraw keeps the left edge identical to a full redraw");
            }
        }
        [volume.effectiveAppearance performAsCurrentDrawingAppearance:^{
            check(matchesColor([fullVolume colorAtX:5 y:fullVolume.pixelsHigh / 2], ThemeColor(@"background")),
                  "the left edge of the focused volume slider is clear at full volume");
        }];
        volume.doubleValue = savedVolume;
        [app->window makeFirstResponder:app->tracks];
        auto *volumeGroup = (NSStackView *)app->volume.superview;
        auto *label = (NSTextField *)volumeGroup.arrangedSubviews.firstObject;
        auto labelFrame = [label convertRect:label.bounds toView:app->transport];
        auto sliderFrame = [app->volume convertRect:app->volume.bounds toView:app->transport];
        check(std::abs(NSWidth([label alignmentRectForFrame:labelFrame]) - label.intrinsicContentSize.width) <
                      1 &&
                  std::abs(NSMinX([app->volume alignmentRectForFrame:sliderFrame]) -
                           NSMaxX([label alignmentRectForFrame:labelFrame]) - 5) < 1,
              "volume caption sits beside its slider");
        auto *previous = ((NSStackView *)app->playButton.superview).arrangedSubviews.firstObject;
        check(NSMinX([previous convertRect:previous.bounds toView:app->transport]) >= 12,
              "previous button clears the rounded window corner");
        auto durationFrame = [app->durationLabel convertRect:app->durationLabel.bounds toView:app->root];
        auto *display = app->transport.arrangedSubviews.lastObject;
        check(std::abs(NSWidth(app->transport.bounds) - NSMaxX(display.frame) - 12) <= 1,
              "readout has the same outer inset as playback buttons");
        check(std::abs(NSMinX(display.frame) - NSMaxX(app->transport.arrangedSubviews.firstObject.frame) -
                       12) <= 1,
              "button group has breathing room before the readout when artwork is hidden");
        check(std::abs(NSMaxX(volumeFrame) - NSMaxX(durationFrame)) <= 1 &&
                  NSMinY(volumeFrame) > NSMinY(durationFrame),
              "volume sits above the right end of the timeline");
        check(std::abs(NSWidth(app->sidebar.enclosingScrollView.frame) / NSWidth(app->root.bounds) - 0.17) <
                  0.02,
              "default sidebar uses seventeen percent of the window");
        check(app->sidebar.headerView == nil, "Library opens the sidebar");
        NSRect selectedRow = [app->sidebar rectOfRow:app->sidebar.selectedRow];
        NSBitmapImageRep *stripe = [app->sidebar bitmapImageRepForCachingDisplayInRect:selectedRow];
        [app->sidebar cacheDisplayInRect:selectedRow toBitmapImageRep:stripe];
        NSInteger middle = stripe.pixelsHigh / 2;
        NSColor *accent = [stripe colorAtX:0 y:middle];
        check([accent isEqual:[stripe colorAtX:11 y:middle]] && ![accent isEqual:[stripe colorAtX:12 y:middle]],
              "the source selection band spans exactly 12 display pixels");
        const char *path = getenv("CARBON_WINDOW_PNG");
        if (path && !interactive) {
            NSView *view = app->window.contentView;
            NSBitmapImageRep *bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
            [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
            NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            check([png writeToFile:Text(path) atomically:YES], "capture background window content");
        } else if (path) {
            [app->window display];
            NSTask *capture = [NSTask new];
            capture.executableURL = [NSURL fileURLWithPath:@"/usr/sbin/screencapture"];
            capture.arguments = @[ @"-x", @"-o", @"-l", [@(app->window.windowNumber) stringValue], Text(path) ];
            check([capture launchAndReturnError:nil], "launch window capture");
            [capture waitUntilExit];
            check(capture.terminationStatus == 0, "capture window");
        }
        [app->horizontal setPosition:175 ofDividerAtIndex:0];
        [app->vertical setPosition:120 ofDividerAtIndex:0];
        [app->window layoutIfNeeded];
        CGFloat categoryWidth = NSWidth(app->categories.bounds);
        [app->categories setPosition:categoryWidth / 3 ofDividerAtIndex:0];
        [app->categories setPosition:2 * categoryWidth / 3 ofDividerAtIndex:1];
        [app->window layoutIfNeeded];
        NSSize playSize = app->playButton.frame.size;
        NSSize shuffleSize = app->shuffleButton.frame.size;
        for (NSInteger dock : {0, 1, 0}) {
            CGFloat width = NSWidth(app->sideView.frame);
            [app dock:@"sources" index:dock];
            [app->window layoutIfNeeded];
            check(app->horizontal.arrangedSubviews[dock] == app->sideView &&
                      std::abs(NSWidth(app->sideView.frame) - width) <= 1,
                  "moving Sources between docks preserves its width");
            dragDivider(app, app->horizontal);
            check(dock ? NSWidth(app->sideView.frame) < width : NSWidth(app->sideView.frame) > width,
                  "dragging the divider resizes Sources on either side");
            check(NSEqualSizes(app->playButton.frame.size, playSize) &&
                      NSEqualSizes(app->shuffleButton.frame.size, shuffleSize),
                  "resizing Sources leaves both transport rows unchanged");
        }
        dragDivider(app, app->vertical);
        dragDivider(app, app->categories);
        NSScrollView *scroll = app->tracks.enclosingScrollView;
        check(scroll.autohidesScrollers, "tracks hide the horizontal scrollbar when columns fit");
        NSTableColumn *title = [app->tracks tableColumnWithIdentifier:@"Title"];
        std::vector<CGFloat> savedWidths;
        for (NSTableColumn *column in app->tracks.tableColumns) {
            savedWidths.push_back(column.width);
            column.width = column.minWidth;
        }
        [scroll tile];
        check(NSWidth(app->tracks.frame) <= NSWidth(scroll.contentView.bounds) + 1,
              "fitting columns have no horizontal scroll range");
        check(!scroll.hasHorizontalScroller || scroll.horizontalScroller.hidden,
              "fitting columns hide the scrollbar");
        title.width = NSWidth(scroll.contentView.bounds) + 100;

        [scroll tile];
        waitFor(app, "wide columns remain horizontally scrollable", ^{
            return NSWidth(app->tracks.frame) > NSWidth(scroll.contentView.bounds);
        });
        [scroll mouseEntered:[NSEvent enterExitEventWithType:NSEventTypeMouseEntered
                                                    location:NSZeroPoint
                                               modifierFlags:0
                                                   timestamp:0
                                                windowNumber:app->window.windowNumber
                                                     context:nil
                                                 eventNumber:0
                                              trackingNumber:0
                                                    userData:nullptr]];
        check(scroll.hasHorizontalScroller, "pointer enables overflowing track scrollbar");
        [scroll mouseExited:[NSEvent enterExitEventWithType:NSEventTypeMouseExited
                                                   location:NSZeroPoint
                                              modifierFlags:0
                                                  timestamp:0
                                               windowNumber:app->window.windowNumber
                                                    context:nil
                                                eventNumber:1
                                             trackingNumber:0
                                                   userData:nullptr]];
        check(!scroll.hasHorizontalScroller, "overflowing track scrollbar disappears after pointer exits");
        for (NSUInteger i = 0; i < savedWidths.size(); ++i) {
            app->tracks.tableColumns[i].width = savedWidths[i];
        }
        [app->tracks scrollRowToVisible:149];
        [app->rows updateViewport];
        waitFor(app, "last visible track has metadata", ^{
            return (bool)[app->rows trackAtRow:149];
        });
        check(app->tracks.visibleRect.size.height > 40, "tracks visible");
        for (NSTableView *table in app->panes) {
            NSSize size = table.enclosingScrollView.contentView.visibleRect.size;
            check(size.width >= 100 && size.height >= 60 && table.headerView.visibleRect.size.height >= 12,
                  "visible category box with heading and rows");
        }
        [app dock:@"sources" index:0];
        [app->window layoutIfNeeded];
        auto frame = ^(NSView *v) {
            return [v convertRect:v.bounds toView:nil];
        };
        check(std::abs(NSMinY(frame(app->transport)) - NSMinY(frame(app->root))) < 1,
              "transport starts at the bottom edge even with an old top docking preference");
        check(NSMaxX(frame(app->sidebar)) <= NSMinX(frame(app->tracks)) + 1, "sources left of tracks");
        check(NSMinY(frame(app->categories)) >= NSMaxY(frame(app->summaryPanel)) - 1,
              "categories above summary");
        check(NSMinY(frame(app->summaryPanel)) >= NSMaxY(frame(app->tracks.enclosingScrollView)) - 1,
              "summary above tracks");
        check(NSMaxY(frame(app->transport)) <= NSMinY(frame(app->tracks.enclosingScrollView)) + 1,
              "playback below tracks");
        check(NSWidth(app->seek.frame) > NSWidth(app->root.bounds) / 3, "seek spans the playback strip");
        [app floatPane:@"category1" at:NSMakePoint(200, 500)];
        check(app->panes[1].window == app->floating[@"category1"], "category floats with its original table");
        [app->floating[@"category1"] close];
        check(app->panes[1].window == app->window, "closing floating category redocks it");

        for (NSTableView *table in app->panes) {
            NSTableColumn *column = table.tableColumns.firstObject;
            NSTextFieldCell *cell = [NSTextFieldCell new];
            [app tableView:table willDisplayCell:cell forTableColumn:column row:0];
            check([NSFontManager.sharedFontManager traitsOfFont:cell.font] & NSBoldFontMask,
                  "each category's All row is bold");
            [app tableView:table willDisplayCell:cell forTableColumn:column row:1];
            check(!([NSFontManager.sharedFontManager traitsOfFont:cell.font] & NSBoldFontMask),
                  "a reused category cell returns to regular weight");
        }

        NSTableView *artists = app->panes[1];
        waitFor(app, "individual artists are available", ^bool {
            return artists.numberOfRows > 2;
        });
        check(!artists.numberOfSelectedRows, "the initial list has no selected artist");
        [app->window layoutIfNeeded];
        NSPoint headingPoint =
            NSMakePoint(NSMidX(artists.headerView.visibleRect), NSMidY(artists.headerView.visibleRect));
        click(artists.headerView, headingPoint);
        check(!artists.window.attachedSheet && artists.window.firstResponder == artists,
              "clicking a category heading focuses inline filtering without a dialog");
        for (NSInteger index : {1, 2, 3, 0}) {
            [app->appearanceChoice selectItemAtIndex:index];
            [NSApp sendAction:app->appearanceChoice.action to:app from:app->appearanceChoice];
            check(rowHasColor(artists, 0, @"surface", 0), "All Artists stays unhighlighted");
            check(rowHasColor(artists, 1, @"surface", 0), "unselected categories use the theme surface");
            check(rowHasColor(app->tracks, 1, @"surfaceAlt", 0), "alternate tracks use the theme surface");
        }
        checkCategoryFiltering(app);
        auto extendSelection = [&](NSUInteger row) {
            [artists selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:YES];
        };
        [artists selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        extendSelection(2);
        check(artists.numberOfSelectedRows == 2 && [artists isRowSelected:1] && [artists isRowSelected:2],
              "a second artist can join the selection");
        waitFor(app, "both artists filter the track list", ^bool {
            return app->tracks.numberOfRows == 2;
        });
        check(rowHasColor(artists, 1, @"selection", 0), "a selected artist uses the theme selection");
        extendSelection(0);
        check(!artists.numberOfSelectedRows, "adding All Artists clears every selection");
        waitFor(app, "All Artists removes the artist filter", ^bool {
            return app->tracks.numberOfRows == 150;
        });
        typeCategory(artists, @"\uf701", NSEventModifierFlagFunction | NSEventModifierFlagNumericPad, 125);
        check([artists isRowSelected:1], "Down reaches the first artist after resetting the list");
        [artists deselectRow:1];
        check(!artists.numberOfSelectedRows, "clearing the last artist keeps All Artists deselected");

        app->search.stringValue = @"Song 000";
        [app refresh];
        NSArray *unknown = @[ @"[unknown genre]", @"[unknown artist]", @"[unknown album]" ];
        for (NSUInteger i = 0; i < app->panes.count; ++i) {
            NSTableView *table = app->panes[i];
            waitFor(app, "the track without tags has one entry per category", ^bool {
                return table.numberOfRows == 2 && app->categoryStates[i].pages.count(0);
            });
            NSString *label = [app tableView:table
                   objectValueForTableColumn:table.tableColumns.firstObject
                                         row:1];
            check([label isEqual:unknown[i]], "a blank category shows its specific unknown label");
        }
        app->search.stringValue = @"Song 123";
        [app refresh];
        waitFor(app, "search finds exactly one track", ^{
            return app->tracks.numberOfRows == 1;
        });
        waitFor(app, "filtered title matches", ^{
            return [[app tableView:app->tracks
                       objectValueForTableColumn:[app->tracks tableColumnWithIdentifier:@"Title"]
                                             row:0] isEqual:@"Song 123"] == YES;
        });
        NSTableColumn *ratingColumn = [app->tracks tableColumnWithIdentifier:@"Rating"];
        auto ratingText = ^NSString * {
            return [app tableView:app->tracks objectValueForTableColumn:ratingColumn row:0];
        };
        check([ratingText() isEqual:@"•••••"], "unrated track displays five bullets");
        NSInteger columnIndex = [app->tracks columnWithIdentifier:@"Rating"];
        [app->tracks scrollColumnToVisible:columnIndex];
        NSRect ratingFrame = [app->tracks frameOfCellAtColumn:columnIndex row:0];
        auto clickThird = [&] {
            NSPoint point = NSMakePoint(NSMinX(ratingFrame) + 2.5 * std::min(14., NSWidth(ratingFrame) / 5),
                                        NSMidY(ratingFrame));
            NSEvent *click = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                                location:[app->tracks convertPoint:point toView:nil]
                                           modifierFlags:0
                                               timestamp:0
                                            windowNumber:app->window.windowNumber
                                                 context:nil
                                             eventNumber:0
                                              clickCount:1
                                                pressure:1];
            [app->tracks mouseDown:click];
        };
        clickThird();
        waitFor(app, "click third slot sets three stars", ^{
            return [ratingText() isEqual:@"★★★••"];
        });
        clickThird();
        waitFor(app, "click current rating clears it", ^{
            return [ratingText() isEqual:@"•••••"];
        });
        auto output = api::ReadOutputConfiguration(*app->core);
        auto silent = std::find_if(output.drivers.begin(), output.drivers.end(), [](auto &name) {
            return [Text(name) localizedCaseInsensitiveContainsString:@"null"];
        });
        check(output.drivers.size() == 1 && silent != output.drivers.end() &&
                  api::SelectOutputDriver(*app->core, *silent) == MC_OK && api::ReloadOutput(*app->core) == MC_OK,
              "silent playback device");
        auto pixels = ^NSData * {
            NSView *v = app->spectrumView;
            NSBitmapImageRep *bitmap = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
            [v cacheDisplayInRect:v.bounds toBitmapImageRep:bitmap];
            return [NSData dataWithBytes:bitmap.bitmapData length:bitmap.bytesPerRow * bitmap.pixelsHigh];
        };
        auto timelineY = [&] {
            [app->window layoutIfNeeded];
            return NSMidY([app->seek convertRect:app->seek.bounds toView:app->transport]);
        };
        auto idleTimelineY = timelineY();
        NSData *idle = pixels();
        [app->playButton performClick:nil];
        waitFor(app, "PCM tone changes analyzer pixels", ^{
            return app->spectrumTimer && ![pixels() isEqual:idle];
        });
        auto obscure = [&](BOOL obscured) {
            test.obscured = obscured;
            [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidChangeOcclusionStateNotification
                                                              object:app->window];
        };
        obscure(YES);
        check(!app->spectrumTimer && !app->spectrumCapturing && [pixels() isEqual:idle],
              "covering the window suspends and clears the analyzer");
        obscure(NO);
        waitFor(app, "uncovering resumes the analyzer during playback", ^{
            return app->spectrumCapturing && app->spectrumTimer && ![pixels() isEqual:idle];
        });
        waitFor(app, "elapsed time and seek slider advance during playback", ^{
            return app->seek.doubleValue >= 1 && ![app->clockLabel.stringValue isEqual:@"0:00"];
        });
        check(!app->playButton.state && app->playButton.image == ThemeIcon(@"media-playback-pause"),
              "Play changes to a momentary Pause button while playing");
        obscure(YES);
        [app->playButton performClick:nil];
        waitFor(app, "Pause releases and shows Play", ^bool {
            return !app->playButton.state && app->playButton.image == ThemeIcon(@"media-playback-start");
        });
        obscure(NO);
        check(!app->spectrumTimer && !app->spectrumCapturing,
              "uncovering while paused keeps the analyzer idle");
        [app->playButton performClick:nil];
        waitFor(app, "resume releases and shows Pause", ^bool {
            return !app->playButton.state && app->playButton.image == ThemeIcon(@"media-playback-pause");
        });
        waitFor(app, "resuming playback brings the analyzer back", ^{
            return app->spectrumCapturing && ![pixels() isEqual:idle];
        });
        check([app->song.stringValue isEqual:@"now playing Song 123"] && !app->credits.hidden &&
                  [app->credits.stringValue isEqual:@"by Artist 123  from the album Album 12"],
              "active transport shows the title and credits");
        check(std::abs(timelineY() - idleTimelineY) <= 1 && app->credits.window == app->window,
              "showing credits keeps the seek bar in place");
        check(std::abs(titleY() - pendingTitleY) <= 1, "the title stays in place when credits arrive");
        check(!bold(app->song, @"now playing") && bold(app->song, @"Song 123") && !bold(app->credits, @"by") &&
                  bold(app->credits, @"Artist 123") && !bold(app->credits, @"from the album") &&
                  bold(app->credits, @"Album 12"),
              "only the track, artist and album names are bold");
        auto textColor = [](NSTextField *field, NSUInteger index) {
            return [field.attributedStringValue attribute:NSForegroundColorAttributeName
                                                  atIndex:index
                                           effectiveRange:nil];
        };
        for (NSUInteger i = 0; i < app->credits.stringValue.length; ++i) {
            check([textColor(app->credits, i) isEqual:textColor(app->song, 0)],
                  "all credit text uses the same color as the title");
        }
        /* the fixture has no cover. simulate a previous cover while its lookup is outstanding. */
        CGFloat noArtX = NSMinX(display.frame);
        [app displayArtwork:[NSImage imageNamed:NSImageNameFolder]];
        [app->window layoutIfNeeded];
        NSView *slot = app->transport.arrangedSubviews[1];
        waitFor(app, "the cover is visible", ^bool {
            return NSWidth(slot.bounds) >= NSHeight(slot.bounds) && NSHeight(slot.bounds) > 0;
        });
        CGFloat withArtX = NSMinX(display.frame);
        check(withArtX > noArtX && app->art.contents, "a cover opens space beside the title");

        /* a track change can retire the old stream before the new track has metadata. */
        [app displayTrack:MC_PLAYBACK_STOPPED stream:MC_PLAYBACK_STREAM_DESTROYED];
        [app updateArt];
        [app->window layoutIfNeeded];
        check(NSMinX(display.frame) == withArtX && !app->art.contents,
              "retiring a stream fades out the image and keeps the frame in place");
        NSBitmapImageRep *outline = [slot bitmapImageRepForCachingDisplayInRect:slot.bounds];
        [slot cacheDisplayInRect:slot.bounds toBitmapImageRep:outline];
        check([outline colorAtX:0 y:outline.pixelsHigh / 2].alphaComponent > 0.9 &&
                  [outline colorAtX:outline.pixelsWide / 2 y:outline.pixelsHigh / 2].alphaComponent < 0.1,
              "the artwork border remains visible around an empty center while loading");
        [app displayTrack:MC_PLAYBACK_STOPPED stream:MC_PLAYBACK_STREAM_BUFFERING];
        [app displayArtwork:[NSImage imageNamed:NSImageNameComputer]];
        [app->window layoutIfNeeded];
        check(NSMinX(display.frame) == withArtX && app->art.contents, "swapping covers preserves layout");
        [app updateArt];
        [app->window layoutIfNeeded];
        check(!app->art.contents && NSMinX(display.frame) == withArtX,
              "a new lookup clears only the image even without a stop event");
        waitFor(app, "missing artwork retracts the cover", ^bool {
            [app->window layoutIfNeeded];
            return !app->art.contents && std::abs(NSMinX(display.frame) - noArtX) <= 1;
        });

        /* the same track can change stream state without a metadata change. */
        [app displayTrack:MC_PLAYBACK_PLAYING stream:MC_PLAYBACK_STREAM_BUFFERING];
        check([app->song.stringValue isEqual:@"loading Song 123"] && bold(app->song, @"Song 123") &&
                  [app->credits.stringValue isEqual:@"by Artist 123  from the album Album 12"],
              "buffering keeps the current title and credits");
        [app displayTrack:MC_PLAYBACK_STOPPED stream:MC_PLAYBACK_STREAM_BUFFERED];
        check([app->song.stringValue isEqual:@"loading Song 123"], "loading lasts until playback starts");
        [app displayTrack:MC_PLAYBACK_PREPARED stream:MC_PLAYBACK_STREAM_BUFFERED];
        check([app->song.stringValue isEqual:@"now playing Song 123"], "prepared tracks are no longer loading");
        [app displayTrack:MC_PLAYBACK_PLAYING stream:MC_PLAYBACK_STREAM_BUFFERING];
        [app updateTransport];
        check([app->song.stringValue isEqual:@"now playing Song 123"], "resuming clears loading");
        for (NSString *name in @[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]) {
            app->window.appearance = [NSAppearance appearanceNamed:name];
            [app->tracks deselectAll:nil];
            check(rowHasColor(app->tracks, 0, @"playing", 0), "playing track uses the theme highlight");
            [app->tracks selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
            check(rowHasColor(app->tracks, 0, @"playing") && rowHasColor(app->tracks, 0, @"playingText", 0),
                  "selected playing track keeps the highlight and gains an outline");
            for (NSTableView *pane in app->panes) {
                check(pane.numberOfRows == 2 && rowHasColor(pane, 1, @"playing"),
                      "playing category uses the theme highlight");
                check(!rowHasColor(pane, 0, @"playing"), "all categories stays unhighlighted");
            }
        }
        app->window.appearance = nil;
        auto *stop = (NSButton *)[bottom viewWithTag:MC_PLAYBACK_STOP];
        check(stop != nil, "transport includes Stop");
        [app displayArtwork:[NSImage imageNamed:NSImageNameFolder]];
        [stop performClick:nil];
        check(stop.state == NSControlStateValueOff, "Stop releases after a click");
        waitFor(app, "stop reaches transport", ^{
            return app->playButton.image == ThemeIcon(@"media-playback-start") && !app->activeTrack;
        });
        check([app->song.stringValue isEqual:@"Nothing playing"] && !bold(app->song, @"Nothing playing") &&
                  app->credits.hidden && !app->credits.stringValue.length,
              "stop clears the title and credits even if the queue retains the track");
        check(!app->art.contents, "explicit Stop clears the cover");
        check(!rowHasColor(app->tracks, 0, @"playing"), "stop clears the track highlight");
        for (NSTableView *pane in app->panes) {
            check(!rowHasColor(pane, 1, @"playing"), "stop clears the category highlight");
        }
        check(app->spectrumTimer && ![pixels() isEqual:idle], "stopped analyzer has a visible decay tail");
        waitFor(app, "idle analyzer clears", ^{
            return !app->spectrumTimer && [pixels() isEqual:idle];
        });
        for (NSButton *button in @[ app->shuffleButton, app->muteButton ]) {
            [button performClick:nil];
            waitFor(app, "playback mode turns on", ^bool {
                return button.state == NSControlStateValueOn;
            });
            [button performClick:nil];
            waitFor(app, "playback mode turns off", ^bool {
                return button.state == NSControlStateValueOff;
            });
        }
        for (auto mode : {MC_PLAYBACK_REPEAT_LIST, MC_PLAYBACK_REPEAT_TRACK, MC_PLAYBACK_REPEAT_OFF}) {
            [app->repeatButton performClick:nil];
            waitFor(app, "Repeat stays selected for both repeat modes", ^bool {
                auto state = app->playback->State();
                NSString *icon =
                    mode == MC_PLAYBACK_REPEAT_TRACK ? @"media-playlist-repeat-song" : @"media-playlist-repeat";
                return state && state->repeat == mode &&
                       app->repeatButton.state == (mode != MC_PLAYBACK_REPEAT_OFF) &&
                       app->repeatButton.image == ThemeIcon(icon);
            });
        }
        auto trackId = app->rows.list->Id(0);
        app->library->SavePlaylistByIds(*app->core, 0, "Encore", {trackId, trackId},
            [](mc_result r, int64_t, std::string_view) { check(r == MC_OK, "playlist write"); });
        waitFor(app, "sidebar receives playlist", ^{
            return app->playlists.size() == 1;
        });
        auto playlistRow = app->sidebar.numberOfRows - 1;
        /* append a different song so a title sort moves it ahead of both Song 123 occurrences. */
        app->search.stringValue = @"Song 000";
        test.sidebarReloads = 0;
        [app localLibrary:nil];
        [app localLibrary:nil];
        check(app->sidebar.numberOfRows > playlistRow && [sidebarTitle(app, playlistRow) isEqual:@"Encore"] &&
                  [app playlistIndexAtRow:playlistRow] == -1 && app->playlists.empty(),
              "rapid library switches preserve playlist labels without keeping old drop targets");
        waitFor(app, "latest library supplies the playlist and tracks", ^bool {
            return [app playlistIndexAtRow:playlistRow] >= 0 && app->rows.list && !app->rows.pending;
        });
        check(test.sidebarReloads == 1, "a superseded library cannot repaint the sidebar");
        TestDrop *drop = [TestDrop new];
        drop.draggingPasteboard = [NSPasteboard pasteboardWithUniqueName];
        auto writer = [app tableView:app->tracks pasteboardWriterForRow:0];
        check(writer && [drop.draggingPasteboard writeObjects:@[ writer ]], "track drag payload");
        [app tableView:app->tracks
             draggingSession:nil
            willBeginAtPoint:NSZeroPoint
               forRowIndexes:[NSIndexSet indexSetWithIndex:0]];
        check([app tableView:app->sidebar
                     acceptDrop:(id<NSDraggingInfo>)drop
                            row:playlistRow
                  dropOperation:NSTableViewDropOn],
              "track drop on playlist");
        [app tableView:app->tracks draggingSession:nil endedAtPoint:NSZeroPoint operation:NSDragOperationCopy];
        [drop.draggingPasteboard releaseGlobally];
        waitFor(app, "playlist drop completes", ^{
            return !app->editing;
        });
        [app->sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:playlistRow] byExtendingSelection:NO];
        waitFor(app, "duplicate playlist occurrences preserved", ^{
            return app->tracks.numberOfRows == 3;
        });
        check(app->rows.list->PlaylistTrackId(0) != app->rows.list->PlaylistTrackId(1),
              "distinct entry identity");
        const auto secondOccurrence = app->rows.list->PlaylistTrackId(1);
        app->tracks.sortDescriptors = @[ [NSSortDescriptor sortDescriptorWithKey:@"Title" ascending:YES] ];
        waitFor(app, "playlist sort displays the appended song first", ^bool {
            return !app->rows.sorting && [app->rows sourceRow:0] == 2 && [app->rows sourceRow:1] == 0 &&
                   [app->rows sourceRow:2] == 1;
        });
        [app->tracks selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        [app removeRows:nil];
        waitFor(app, "remove only selected occurrence", ^{
            return app->tracks.numberOfRows == 2 && !app->editing && !app->rows.sorting;
        });
        check(app->rows.list->PlaylistTrackId(0) == secondOccurrence,
              "removing a sorted row preserves the other occurrence");
        auto owner = app->sources.front().id;
        mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
        options.name = "Source test";
        options.ownership = MC_PLAYLIST_SOURCE;
        options.source_id = owner;
        app->library->CreatePlaylist(*app->core, options, {},
                                     [](mc_result r, int64_t, const mc_error *, void *) {
                                         check(r == MC_OK, "source playlist created");
                                     });
        auto selectSource = ^(NSInteger i) {
            for (size_t row = 0; row < app->sourcePaneRows.size(); ++row) {
                auto entry = app->sourcePaneRows[row];
                if ((!i && entry.kind == SourcePaneRow::AllTracks) ||
                    (i && entry.kind == SourcePaneRow::Source && entry.index == size_t(i - 1))) {
                    [app->sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
                    return;
                }
            }
            check(false, "source row present");
        };
        auto visible = ^(NSString *name) {
            for (NSInteger i = 0; i < app->sidebar.numberOfRows; ++i) {
                if ([[app tableView:app->sidebar
                        objectValueForTableColumn:app->sidebar.tableColumns.firstObject
                                              row:i] isEqual:name]) {
                    return true;
                }
            }
            return false;
        };
        selectSource(1);
        waitFor(app, "owner shows its playlist and global playlist", ^{
            return app->source == owner && visible(@"Source test") && visible(@"Encore");
        });
        selectSource(2);
        waitFor(app, "other source hides playlist", ^{
            return app->source != owner && !visible(@"Source test") && visible(@"Encore");
        });
        selectSource(0);
        check(!app->source && visible(@"Encore") && !visible(@"Source test"),
              "all sources shows global playlists");
        [app->globalPlaylistAdd performClick:nil];
        auto inlineEditor = [&]() -> NSTextView * {
            id responder = app->sidebar.window.firstResponder;
            return [responder isKindOfClass:NSTextView.class] && [responder isFieldEditor] &&
                           [responder delegate] != app->search
                       ? responder
                       : nil;
        };
        check(inlineEditor() && !app->window.attachedSheet, "plus edits new playlist inline");
        [inlineEditor() setString:@"Inline playlist"];
        [inlineEditor() doCommandBySelector:@selector(insertNewline:)];
        waitFor(app, "Return creates playlist", ^{
            return visible(@"Inline playlist");
        });
        [app->globalPlaylistAdd performClick:nil];
        [inlineEditor() setString:@"Cancelled"];
        [inlineEditor() doCommandBySelector:@selector(cancelOperation:)];
        check(!inlineEditor() && !visible(@"Cancelled"), "Escape discards draft");
        NSInteger renameRow = -1;
        for (NSInteger row = 0; row < app->sidebar.numberOfRows; ++row) {
            if ([[app tableView:app->sidebar
                    objectValueForTableColumn:app->sidebar.tableColumns.firstObject
                                          row:row] isEqual:@"Inline playlist"]) {
                renameRow = row;
            }
        }
        check(renameRow >= 0, "new playlist in sidebar");
        [app->sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:renameRow] byExtendingSelection:NO];
        NSMenuItem *rename =
            [[NSApp.mainMenu itemWithTitle:@"Library"].submenu itemWithTitle:@"Rename Playlist…"];
        [NSApp sendAction:rename.action to:rename.target from:rename];
        check([inlineEditor().string isEqual:@"Inline playlist"], "rename starts with existing title");
        [inlineEditor() setString:@"Renamed inline"];
        [inlineEditor() doCommandBySelector:@selector(insertNewline:)];
        waitFor(app, "Return renames existing playlist", ^{
            return visible(@"Renamed inline") && !visible(@"Inline playlist");
        });
        NSMenuItem *removePlaylist =
            [[NSApp.mainMenu itemWithTitle:@"Library"].submenu itemWithTitle:@"Delete Playlist…"];
        [NSApp sendAction:removePlaylist.action to:removePlaylist.target from:removePlaylist];
        check(app->window.attachedSheet && visible(@"Renamed inline"), "deleting a playlist asks first");
        [app->window endSheet:app->window.attachedSheet returnCode:NSAlertFirstButtonReturn];
        waitFor(app, "confirmed deletion removes only the selected playlist", ^bool {
            return !app->window.attachedSheet && !visible(@"Renamed inline") && visible(@"Encore");
        });
        selectSource(1);
        [app->sourcePlaylistAdd performClick:nil];
        [inlineEditor() setString:@"  "];
        [inlineEditor() doCommandBySelector:@selector(insertNewline:)];
        check(inlineEditor() && !app->editing, "blank name keeps draft open");
        [inlineEditor() setString:@"Clicked away"];
        [app->window makeFirstResponder:app->tracks];
        check(!inlineEditor() && !app->editing && !visible(@"Clicked away"), "leaving field discards draft");
        [app->sourcePlaylistAdd performClick:nil];
        [inlineEditor() setString:@"Inline source playlist"];
        [inlineEditor() doCommandBySelector:@selector(insertNewline:)];
        waitFor(app, "source plus creates owned playlist", ^{
            return visible(@"Inline source playlist");
        });
        selectSource(0);
        check(!visible(@"Inline source playlist"), "source draft retains ownership");
        [app dock:@"sources" index:1];
        check(app->horizontal.arrangedSubviews[1] == app->sideView, "sidebar dock");
        [app dock:@"category0" index:2];
        [app dock:@"player" index:1];
        check(app->root.arrangedSubviews.lastObject == app->transport, "playback dock");
        /* projectM opens a separate application that can take focus. */
        if (interactive) {
            [app->visualizerButton performClick:nil];
            check(app->visualizerButton.state, "transport visualizer button shows active");
            check(api::HideVisualizer(*app->core) == MC_OK, "visualizer closes independently of Carbon");
            waitFor(app, "transport visualizer button clears after external close", ^{
                return !app->visualizerButton.state;
            });
        }
        const auto windowNumber = app->window.windowNumber;
        auto onScreen = [windowNumber] {
            NSArray *windows =
                CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
            for (NSDictionary *info in windows) {
                if ([info[(__bridge NSString *)kCGWindowNumber] integerValue] == windowNumber) {
                    return true;
                }
            }
            return false;
        };
        check(app->window.visible && (!interactive || onScreen()), "the library window is open before quit");
        [app showConnections:nil];
        NSTableView *servers =
            (NSTableView *)findControl(app->window.attachedSheet.contentView, @"connections");
        check(![(NSButton *)[servers viewAtColumn:0 row:0 makeIfNecessary:YES] state] &&
                  ![(NSButton *)[servers viewAtColumn:0 row:1 makeIfNecessary:YES] state],
              "closed and unchecked connections stay saved without reopening");
        [[servers viewAtColumn:0 row:0 makeIfNecessary:YES] performClick:nil];
        [[servers viewAtColumn:0 row:1 makeIfNecessary:YES] performClick:nil];
        [findControl(app->window.attachedSheet.contentView, @"apply") performClick:nil];
        waitFor(app, "connect before shutdown", ^bool {
            return app->activeRemote && !app->pendingRemote;
        });
        libraryTabs(app).selectedSegment = 1;
        [app chooseLibrary:libraryTabs(app)];
        waitFor(app, "save Office as the active server", ^bool {
            return !app->pendingRemote && libraryTabs(app).selectedSegment == 1;
        });
        [app localLibrary:nil];
        waitFor(app, "local playlists are ready for playback", ^bool {
            return visible(@"Encore") && !app->playlists.empty() && !app->rows.pending;
        });
        for (NSInteger row = 0; row < app->sidebar.numberOfRows; ++row) {
            if ([sidebarTitle(app, row) isEqual:@"Encore"]) {
                [app->sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
                break;
            }
        }
        waitFor(app, "reload the local playlist", ^bool {
            return app->tracks.numberOfRows == 2 && !app->rows.pending;
        });
        check(app->playbackRemote && app->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE,
              "browsing a playlist leaves server playback alone");
        [app playSelection:nil];
        waitFor(app, "play the local selection locally", ^bool {
            return app->playback->Status().destination == MC_PLAYBACK_DESTINATION_LOCAL;
        });
        check(!app->playbackRemote, "explicit local play releases the server playback target");

        /* switch before the dispatcher can deliver the sort page. */
        app->tracks.sortDescriptors = @[ [NSSortDescriptor sortDescriptorWithKey:@"Title" ascending:NO] ];
        check(app->rows.sorting, "sorting a playlist submits a page read");
        libraryTabs(app).selectedSegment = 1;
        [app chooseLibrary:libraryTabs(app)];
        check(!app->rows.sorting, "switching libraries retires the old sort immediately");
        waitFor(app, "the remote library replaces the sorting playlist", ^bool {
            return
                [app browsingRemote] && app->rows.list && !app->rows.pending && app->tracks.numberOfRows == 0;
        });
        check(app->playbackRemote == app->activeRemote &&
                  app->playback->Status().destination == MC_PLAYBACK_DESTINATION_REMOTE,
              "returning to Office restores its playback destination");
        RemoteTab *office = app->activeRemote;
        dragLibraryTab(app, 0, 2);
        check([[libraryTabs(app) labelForSegment:2] isEqual:@"Local"] &&
                  libraryTabs(app).selectedSegment == 0 && app->activeRemote == office &&
                  app->playbackRemote == office,
              "moving Local past both servers keeps Office selected");
        dragLibraryTab(app, 0, 1);
        check([[libraryTabs(app) labelForSegment:1] isEqual:@"Office"] &&
                  libraryTabs(app).selectedSegment == 1 && app->activeRemote == office,
              "dragging the active server moves its selection");
        [prefs synchronize];
        [app
            applicationWillTerminate:[NSNotification notificationWithName:NSApplicationWillTerminateNotification
                                                                   object:application]];
        check(!app->remoteTabs.count && !app->activeRemote && !app->playbackRemote,
              "quit releases remote tabs");
        check(!app->window.visible && !onScreen(), "quit removes the library window from the screen");
        puts("Carbon native library checks passed");
    }
    return 0;
}
@end

int main(int argc, const char **argv) {
    @autoreleasepool {
        if ((argc == 3 || argc == 4) && std::string_view(argv[1]) == "--serve") {
            mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
            options.plugin_directory = argv[2];
            options.flags = MC_CONTEXT_START_LOCAL;
            api::Context context(options);
            if (argc == 4) {
                api::Indexer indexer(context);
                bool scanned = false;
                auto listener = indexer.RegisterListener([&](const mc_indexer_event &event) {
                    if (event.type == MC_INDEXER_FINISHED) {
                        scanned = true;
                    }
                });
                check(indexer.AddPath(argv[3]) == MC_OK && indexer.Schedule(MC_INDEXER_SCAN_LOCAL) == MC_OK,
                      "scan the remote fixture");
                auto library = context.GetLibrary();
                check(library.has_value(), "remote test library available");
                int pending = scrollPlaylistCount;
                for (int i = 0; i < scrollPlaylistCount; ++i) {
                    std::string name = "Playlist " + std::to_string(i);
                    mc_playlist_create_options playlist = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
                    playlist.name = name.c_str();
                    library->CreatePlaylist(
                        context, playlist, {},
                        [](mc_result result, int64_t, const mc_error *, void *data) {
                            check(result == MC_OK, "create remote playlist");
                            --*static_cast<int *>(data);
                        },
                        &pending);
                }
                while (!scanned || pending) {
                    check(context.WaitAndDispatch() == MC_OK, "prepare the remote library");
                }
            }
            bool done = false;
            std::thread input([&] {
                getchar();
                check(context.PostAsync([&] { done = true; }) == MC_OK, "stop test server");
            });
            puts("ready");
            fflush(stdout);
            while (!done) {
                check(context.WaitAndDispatch() == MC_OK, "dispatch test server");
            }
            input.join();
            return 0;
        }
        check(argc == 2, "fixture directory required");
        return [Browser checkApplication:argv[1]];
    }
}
