#import "Browser.h"
#include <cstdio>
#include <cstdlib>

@interface TestDrop : NSObject
@property(nonatomic, strong) NSPasteboard *draggingPasteboard;
@end
@implementation TestDrop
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
static NSStackView *serverForm(NSView *view) {
    if ([view isKindOfClass:NSStackView.class]) {
        for (NSView *child in ((NSStackView *)view).arrangedSubviews) {
            if ([child isKindOfClass:NSSecureTextField.class]) {
                return (NSStackView *)view;
            }
        }
    }
    for (NSView *child in view.subviews) {
        if (auto *form = serverForm(child)) {
            return form;
        }
    }
    return nil;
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
static bool rowHasColor(NSTableView *table, NSInteger row, NSString *key, NSInteger x = 4) {
    NSRect rect = [table rectOfRow:row];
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
    __block NSColor *expected;
    [table.effectiveAppearance performAsCurrentDrawingAppearance:^{
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
        NSAffineTransform *transform = [NSAffineTransform transform];
        [transform translateXBy:0 yBy:-NSMinY(rect)];
        [transform concat];
        [table drawRow:row clipRect:rect];
        expected = [ThemeColor(key) colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        [NSGraphicsContext restoreGraphicsState];
    }];
    NSColor *actual =
        [[bitmap colorAtX:x y:bitmap.pixelsHigh / 2] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return actual && expected && std::abs(actual.redComponent - expected.redComponent) < .02 &&
           std::abs(actual.greenComponent - expected.greenComponent) < .02 &&
           std::abs(actual.blueComponent - expected.blueComponent) < .02;
}

static void dragDivider(Browser *app, NSSplitView *split) {
    NSView *first = split.arrangedSubviews.firstObject;
    auto edge = [&] { return split.vertical ? NSMaxX(first.frame) : NSMaxY(first.frame); };
    auto before = edge();
    check(split.dividerThickness >= 5, "splitter has a usable gutter");
    NSPoint start = split.vertical ? NSMakePoint(before + split.dividerThickness / 2, NSMidY(split.bounds))
                                   : NSMakePoint(NSMidX(split.bounds), before + split.dividerThickness / 2);
    NSPoint finish = start;
    if (split.vertical) {
        finish.x += 28;
    } else {
        finish.y += 28;
    }
    auto event = [&](NSEventType type, NSPoint point) {
        return [NSEvent mouseEventWithType:type
                                  location:[split convertPoint:point toView:nil]
                             modifierFlags:0
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:app->window.windowNumber
                                   context:nil
                               eventNumber:1
                                clickCount:1
                                  pressure:1];
    };
    [NSApp postEvent:event(NSEventTypeLeftMouseUp, finish) atStart:YES];
    [NSApp postEvent:event(NSEventTypeLeftMouseDragged, finish) atStart:YES];
    NSEvent *down = event(NSEventTypeLeftMouseDown, start);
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
int main(int argc, const char **argv) {
    @autoreleasepool {
        check(argc == 2, "fixture directory required");
        /* divider drags and column widths from a previous fixture affect this window. */
        [NSUserDefaults.standardUserDefaults
            removePersistentDomainForName:NSProcessInfo.processInfo.processName];
        NSApplication *application = NSApplication.sharedApplication;
        [application setActivationPolicy:NSApplicationActivationPolicyRegular];
        [application finishLaunching];
        [NSUserDefaults.standardUserDefaults setVolatileDomain:@{
            @"SourcesPosition" : @0,
            @"PlayerPosition" : @0,
            @"CategoryOrder" : @[ @0, @1, @2 ],
            @"CarbonAppearance" : @""
        }
                                                       forName:NSArgumentDomain];
        Browser *app = [Browser new];
        [app applicationDidFinishLaunching:[NSNotification
                                               notificationWithName:NSApplicationDidFinishLaunchingNotification
                                                             object:application]];
        NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
        [prefs setObject:@"carbon-check.invalid" forKey:@"ServerHost"];
        NSURLProtectionSpace *space =
            [[NSURLProtectionSpace alloc] initWithHost:@"carbon-check.invalid"
                                                  port:7905
                                              protocol:@"ws"
                                                 realm:@"musikcore-carbon"
                                  authenticationMethod:NSURLAuthenticationMethodDefault];
        NSURLCredentialStorage *storage = NSURLCredentialStorage.sharedCredentialStorage;
        NSURLCredential *credential = [NSURLCredential credentialWithUser:@"musikcube"
                                                                 password:@"test-only"
                                                              persistence:NSURLCredentialPersistenceForSession];
        [storage setCredential:credential forProtectionSpace:space];
        [app connectServer:nil];
        NSWindow *connectionSheet = app->window.attachedSheet;
        [connectionSheet layoutIfNeeded];
        NSStackView *form = serverForm(connectionSheet.contentView);
        check(form != nil, "server settings sheet opens");
        NSStackView *ports = (NSStackView *)form.arrangedSubviews[2];
        CGFloat wsWidth = NSWidth(ports.arrangedSubviews[1].frame);
        check(wsWidth >= 64 && std::abs(wsWidth - NSWidth(ports.arrangedSubviews[3].frame)) < 1,
              "both port fields have equal usable widths");
        check([[(NSSecureTextField *)form.arrangedSubviews[1] stringValue] isEqual:@"test-only"],
              "server sheet restores the password for this endpoint");
        NSTextField *port = (NSTextField *)ports.arrangedSubviews[1];
        port.stringValue = @"7907";
        [NSApp sendAction:port.action to:port.target from:port];
        check(![(NSSecureTextField *)form.arrangedSubviews[1] stringValue].length,
              "changing endpoint clears the previous password");
        [app->window endSheet:connectionSheet returnCode:NSAlertSecondButtonReturn];
        [storage removeCredential:credential forProtectionSpace:space];
        [app showAppearance:nil];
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
        for (NSView *view in app->eqButton.superview.subviews) {
            if ([view isKindOfClass:NSButton.class]) {
                check(((NSButton *)view).action != app->visualizerButton.action,
                      "toolbar does not duplicate the transport visualizer");
            }
        }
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
        [app librarySettings:nil];
        check([app->settingsPanel.title isEqual:@"Library Settings"], "library dialog opens");
        [app->settingsPanel close];
        [app->eqButton performClick:nil];
        check(app->equalizer.window == app->window && app->eqSliders.count == MC_EQUALIZER_BAND_COUNT,
              "equalizer pane opens");
        [app->eqPreset selectItemAtIndex:2];
        [NSApp sendAction:app->eqPreset.action to:app from:app->eqPreset];
        check(api::ReadEqualizer(*app->core)->bands[0].gain > 4, "preset updates DSP");
        [app->eqButton performClick:nil];
        check(!app->equalizer, "equalizer pane closes");
        check(app->core && app->library, "local library opens");
        check(app->indexer->AddPath(argv[1]) == MC_OK, "folder accepted");
        check(app->indexer->Schedule(MC_INDEXER_SCAN_LOCAL) == MC_OK, "scan scheduled");
        waitFor(app, "150 indexed tracks", ^{
            return app->tracks.numberOfRows == 150;
        });
        [app->window layoutIfNeeded];
        [application activate];
        [app->window makeKeyAndOrderFront:nil];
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
        waitForKey(app->window);
        auto checkFocus = [&](NSView *focused) {
            for (NSTableView *list in
                 @[ app->tracks, app->sidebar, app->panes[0], app->panes[1], app->panes[2] ]) {
                check(list.enclosingScrollView.layer.borderWidth == (list == focused ? 1 : 0),
                      "only the focused list in the key window has a border");
            }
        };
        for (NSView *target in @[ app->tracks, app->panes[1], app->sidebar, app->search, app->tracks ]) {
            check([app->window makeFirstResponder:target], "focus moves to requested control");
            checkFocus(target);
        }
        NSWindow *other = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 200, 100)
                                                      styleMask:NSWindowStyleMaskTitled
                                                        backing:NSBackingStoreBuffered
                                                          defer:NO];
        [other makeKeyAndOrderFront:nil];
        waitForKey(other);
        checkFocus(nil);
        [app->window makeKeyAndOrderFront:nil];
        waitForKey(app->window);
        [other orderOut:nil];
        checkFocus(app->tracks);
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
        if (const char *path = getenv("CARBON_WINDOW_PNG")) {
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
        for (NSSplitView *split in @[ app->horizontal, app->vertical, app->categories ]) {
            dragDivider(app, split);
        }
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
        [app->window makeKeyAndOrderFront:nil];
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
        [app updateViewport];
        waitFor(app, "last visible track has metadata", ^{
            return (bool)app->rows->CachedTrack(149);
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
        NSData *idle = pixels();
        [app playSelection:nil];
        waitFor(app, "PCM tone changes analyzer pixels", ^{
            return app->spectrumTimer && ![pixels() isEqual:idle];
        });
        waitFor(app, "elapsed time and seek slider advance during playback", ^{
            return app->seek.doubleValue >= 1 && ![app->clockLabel.stringValue isEqual:@"0:00"];
        });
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
        [stop performClick:nil];
        check(stop.state == NSControlStateValueOff, "Stop releases after a click");
        waitFor(app, "stop reaches transport", ^{
            return app->playButton.state == NSControlStateValueOff;
        });
        check(!rowHasColor(app->tracks, 0, @"playing"), "stop clears the track highlight");
        for (NSTableView *pane in app->panes) {
            check(!rowHasColor(pane, 1, @"playing"), "stop clears the category highlight");
        }
        check(app->spectrumTimer && ![pixels() isEqual:idle], "stopped analyzer has a visible decay tail");
        waitFor(app, "idle analyzer clears", ^{
            return !app->spectrumTimer && [pixels() isEqual:idle];
        });
        auto trackId = app->rows->Result().Id(0);
        app->library->SavePlaylistByIds(*app->core, 0, "Encore", {trackId, trackId},
            [](mc_result r, int64_t, std::string_view) { check(r == MC_OK, "playlist write"); });
        waitFor(app, "sidebar receives playlist", ^{
            return app->playlists.size() == 1;
        });
        auto playlistRow = app->sidebar.numberOfRows - 1;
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
        check(app->rows->Result().PlaylistTrackId(0) != app->rows->Result().PlaylistTrackId(1),
              "distinct entry identity");
        [app->tracks selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        [app removeRows:nil];
        waitFor(app, "remove only selected occurrence", ^{
            return app->tracks.numberOfRows == 2 && !app->editing;
        });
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
        selectSource(1);
        [app->sourcePlaylistAdd performClick:nil];
        [inlineEditor() setString:@"  "];
        [inlineEditor() doCommandBySelector:@selector(insertNewline:)];
        check(inlineEditor() && !app->editing, "blank name keeps draft open");
        [inlineEditor() setString:@"Clicked away"];
        [app->window makeFirstResponder:app->tracks];
        check(!app->playlistEditor && !app->editing && !visible(@"Clicked away"),
              "leaving field discards draft");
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
        [app->visualizerButton performClick:nil];
        check(app->visualizerButton.state, "transport visualizer button shows active");
        check(api::HideVisualizer(*app->core) == MC_OK, "visualizer closes independently of Carbon");
        waitFor(app, "transport visualizer button clears after external close", ^{
            return !app->visualizerButton.state;
        });
        const auto windowNumber = app->window.windowNumber;
        auto onScreen = [windowNumber] {
            NSArray *windows = CFBridgingRelease(
                CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
            for (NSDictionary *info in windows) {
                if ([info[(__bridge NSString *)kCGWindowNumber] integerValue] == windowNumber) {
                    return true;
                }
            }
            return false;
        };
        check(onScreen(), "the library is on screen before quit");
        [app
            applicationWillTerminate:[NSNotification notificationWithName:NSApplicationWillTerminateNotification
                                                                   object:application]];
        check(!onScreen(), "quit removes the library window from the screen");
        puts("Carbon native library checks passed");
    }
}
