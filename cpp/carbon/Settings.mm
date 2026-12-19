#import "Browser.h"

static NSPopUpButton *choices(NSArray<NSString *> *names, id owner, SEL action) {
    NSPopUpButton *view = [NSPopUpButton new];
    [view addItemsWithTitles:names];
    view.target = owner;
    view.action = action;
    return view;
}
static NSArray *row(NSString *name, NSView *control) {
    return @[ [NSTextField labelWithString:name], control ];
}
static void redraw(NSView *view) {
    view.needsDisplay = YES;
    for (NSView *child in view.subviews) {
        redraw(child);
    }
}
@implementation Browser (Settings)
- (void)settings:(NSString *)name fields:(NSArray *)fields {
    if (!settingsPanel) {
        settingsPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 400, 200)
                                                   styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
        settingsPanel.releasedWhenClosed = NO;
    }
    settingsPanel.title = [name stringByAppendingString:@" Settings"];
    NSGridView *grid = [NSGridView gridViewWithViews:fields];
    grid.rowSpacing = 10;
    grid.columnSpacing = 12;
    grid.yPlacement = NSGridCellPlacementCenter;
    [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    [grid columnAtIndex:1].xPlacement = NSGridCellPlacementLeading;
    NSView *content = [NSView new];
    [content addSubview:grid];
    grid.translatesAutoresizingMaskIntoConstraints = NO;
    [NSLayoutConstraint activateConstraints:@[
        [grid.topAnchor constraintEqualToAnchor:content.topAnchor constant:18],
        [grid.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:20]
    ]];
    NSSize fit = grid.fittingSize;
    [settingsPanel setContentSize:NSMakeSize(std::max(320., fit.width + 40), fit.height + 36)];
    settingsPanel.contentView = content;
    if (!settingsPanel.visible) {
        [settingsPanel center];
    }
    ShowWindow(settingsPanel);
}
- (void)showAppearance:(id)sender {
    appearanceChoice = choices(@[ @"Follow System", @"Light", @"Dark" ], self, @selector(themeChanged:));
    [appearanceChoice selectItemAtIndex:!NSApp.appearance                                      ? 0
                                        : [NSApp.appearance.name isEqual:NSAppearanceNameAqua] ? 1
                                                                                               : 2];
    NSColorWell *well = [NSColorWell new];
    well.color = CarbonTint() ?: ThemeColor(@"accent");
    well.target = self;
    well.action = @selector(tintChanged:);
    NSButton *reset = [NSButton buttonWithTitle:@"Reset" target:self action:@selector(resetTint:)];
    NSStackView *tint = [NSStackView stackViewWithViews:@[ well, reset ]];
    [well.widthAnchor constraintEqualToConstant:52].active = YES;
    [well.heightAnchor constraintEqualToConstant:25].active = YES;
    visualizerChoice = choices(@[], self, @selector(providerChanged:));
    for (auto &name : api::ListVisualizers(*core)) {
        [visualizerChoice addItemWithTitle:Text(name)];
    }
    NSString *saved = [NSUserDefaults.standardUserDefaults stringForKey:@"CarbonVisualizer"];
    if (saved) {
        [visualizerChoice selectItemWithTitle:saved];
    }
    visualizerChoice.enabled = visualizerChoice.numberOfItems > 0;
    [self settings:@"Appearance"
            fields:@[
                row(@"Theme", appearanceChoice), row(@"Color tint", tint), row(@"Visualizer", visualizerChoice)
            ]];
}
- (void)themeChanged:(NSPopUpButton *)sender {
    NSString *name = @[ @"", NSAppearanceNameAqua, NSAppearanceNameDarkAqua ][sender.indexOfSelectedItem];
    [NSUserDefaults.standardUserDefaults setObject:name forKey:@"CarbonAppearance"];
    NSApp.appearance = name.length ? [NSAppearance appearanceNamed:name] : nil;
}
- (void)applyTint:(NSColor *)color {
    SetCarbonTint(color);
    window.backgroundColor = ThemeColor(@"background");
    sidebar.backgroundColor = ThemeColor(@"background");
    for (NSWindow *w in NSApp.windows) {
        redraw(w.contentView);
    }
}
- (void)tintChanged:(NSColorWell *)well {
    [self applyTint:well.color];
}
- (void)resetTint:(id)sender {
    [self applyTint:nil];
    [self showAppearance:nil];
}
- (void)providerChanged:(NSPopUpButton *)sender {
    [NSUserDefaults.standardUserDefaults setObject:sender.titleOfSelectedItem forKey:@"CarbonVisualizer"];
}
- (void)configureOutput:(id)sender {
    auto output = api::ReadOutputConfiguration(*core);
    NSPopUpButton *driver = choices(@[], self, @selector(driverChanged:));
    for (auto &name : output.drivers) {
        [driver addItemWithTitle:Text(name)];
    }
    [driver selectItemWithTitle:Text(output.selectedDriver)];
    NSPopUpButton *device = choices(@[], self, @selector(deviceChanged:));
    NSMenuItem *selected = [device.menu addItemWithTitle:@"System Default" action:nil keyEquivalent:@""];
    selected.representedObject = @[ Text(output.selectedDriver), @"" ];
    for (auto &d : output.devices) {
        if (d.id.empty()) {
            continue;
        }
        NSMenuItem *entry = [device.menu addItemWithTitle:Text(d.name) action:nil keyEquivalent:@""];
        entry.representedObject = @[ Text(output.selectedDriver), Text(d.id) ];
        if (d.id == output.selectedDevice.id) {
            selected = entry;
        }
    }
    [device selectItem:selected];
    NSPopUpButton *mode = choices(@[ @"Gapless", @"Crossfade" ], self, @selector(modeChanged:));
    [mode selectItemAtIndex:output.transport];
    NSMutableArray *fields =
        [@[ row(@"Driver", driver), row(@"Device", device), row(@"Playback", mode) ] mutableCopy];
    mc_playback_gain_settings gain{};
    if (mc_playback_get_gain_settings(&gain) == MC_OK) {
        NSPopUpButton *replay = choices(@[ @"Off", @"Track", @"Album" ], self, @selector(replayChanged:));
        [replay selectItemAtIndex:gain.replay_gain];
        NSSlider *pre = [NSSlider sliderWithValue:gain.preamp_db
                                         minValue:-20
                                         maxValue:20
                                           target:self
                                           action:@selector(preampChanged:)];
        [pre.widthAnchor constraintEqualToConstant:160].active = YES;
        [fields addObject:row(@"ReplayGain", replay)];
        [fields addObject:row(@"Preamp (dB)", pre)];
    }
    [self settings:@"Audio" fields:fields];
}
- (void)reloadOutput:(mc_result)result {
    [self report:result == MC_OK ? api::ReloadOutput(*core) : result];
    [self configureOutput:nil];
}
- (void)driverChanged:(NSPopUpButton *)v {
    [self reloadOutput:api::SelectOutputDriver(*core, v.titleOfSelectedItem.UTF8String)];
}
- (void)deviceChanged:(NSPopUpButton *)v {
    NSArray *info = v.selectedItem.representedObject;
    [self reloadOutput:api::SelectOutputDevice(*core, [info[0] UTF8String], [info[1] UTF8String])];
}
- (void)modeChanged:(NSPopUpButton *)v {
    [self reloadOutput:api::SetOutputTransport((mc_output_transport)v.indexOfSelectedItem)];
}
- (void)replayChanged:(NSPopUpButton *)v {
    [self report:api::SetReplayGain(static_cast<mc_replay_gain_mode>(v.indexOfSelectedItem))];
}
- (void)preampChanged:(NSSlider *)v {
    [self report:mc_playback_set_preamp(v.doubleValue)];
}
- (void)plugins:(id)sender {
    NSMutableArray *fields = [NSMutableArray array];
    for (auto &p : api::ListPlugins(*core)) {
        NSButton *button = [NSButton checkboxWithTitle:Text(p.name.empty() ? p.filename : p.name)
                                                target:self
                                                action:@selector(pluginChanged:)];
        button.identifier = Text(p.filename);
        button.state = p.enabled;
        [fields addObject:row(fields.count ? @"" : @"Enabled", button)];
    }
    if (!fields.count) {
        [fields addObject:row(@"Plugins", [NSTextField labelWithString:@"None installed"])];
    }
    [self settings:@"Plugin" fields:fields];
}
- (void)pluginChanged:(NSButton *)v {
    auto result = api::SetPluginEnabled(*core, v.identifier.UTF8String, v.state == NSControlStateValueOn);
    if (result != MC_OK) {
        v.state = !v.state;
        [self report:result];
    }
}
- (void)librarySettings:(id)sender {
    NSButton *add = [NSButton buttonWithTitle:@"Add folders…" target:self action:@selector(addFolders:)];
    NSPopUpButton *paths = choices(@[], nil, nil);
    if (indexer) {
        for (auto &path : indexer->Paths()) {
            [paths addItemWithTitle:Text(path)];
        }
    }
    NSButton *remove = [NSButton buttonWithTitle:@"Remove" target:self action:@selector(removeSelectedFolder:)];
    remove.identifier = paths.titleOfSelectedItem;
    paths.target = self;
    paths.action = @selector(folderSelected:);
    NSStackView *folderControls = [NSStackView stackViewWithViews:@[ paths, remove ]];
    NSButton *scan = [NSButton buttonWithTitle:@"Rescan" target:self action:@selector(rescan:)];
    NSButton *stop = [NSButton buttonWithTitle:@"Stop" target:self action:@selector(cancelScan:)];
    const BOOL local = ![self browsingRemote];
    for (NSButton *button in @[ add, scan, stop ]) {
        button.enabled = local;
    }
    remove.enabled = local && paths.numberOfItems;
    [self settings:@"Library"
            fields:@[
                row(@"Music folders", folderControls), row(@"", add),
                row(@"Indexing", [NSStackView stackViewWithViews:@[ scan, stop ]])
            ]];
}
- (void)folderSelected:(NSPopUpButton *)paths {
    NSStackView *group = (NSStackView *)paths.superview;
    group.arrangedSubviews.lastObject.identifier = paths.titleOfSelectedItem;
}
- (void)removeSelectedFolder:(NSButton *)button {
    if (indexer && button.identifier && ![self browsingRemote]) {
        [self report:indexer->RemovePath(button.identifier.UTF8String)];
        [self rescan:nil];
        [self librarySettings:nil];
    }
}
@end
