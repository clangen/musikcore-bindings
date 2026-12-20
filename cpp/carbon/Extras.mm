#import "Browser.h"

static constexpr NSTimeInterval spectrumInterval = 1. / 15;
static constexpr NSInteger maxBands = 64;
static constexpr int spectrumRows = 8;

static int litRows(float level) { return std::clamp(int(std::ceil(level * spectrumRows)), 0, spectrumRows); }

@interface Spectrum : NSView {
    std::array<float, maxBands> levels;
    NSInteger bands;
    NSTimeInterval lastUpdate;
}
- (BOOL)updateFrame:(BOOL)playing context:(const mc_context *)context;
- (void)clear;
@end
@implementation Spectrum
- (void)clear {
    levels.fill(0);
    lastUpdate = 0;
    self.needsDisplay = YES;
}
- (BOOL)updateFrame:(BOOL)playing context:(const mc_context *)context {
    std::array<float, MC_VISUALIZER_SPECTRUM_BINS> bins{};
    uint32_t rate = 0;
    auto result =
        playing ? mc_visualizer_read_spectrum(context, bins.data(), bins.size(), &rate) : MC_ERROR_NOT_FOUND;
    if (result == MC_ERROR_BUSY) {
        return YES;
    }
    bool available = result == MC_OK && rate;
    NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    double elapsed = lastUpdate ? std::clamp(now - lastUpdate, 0., 1.) : spectrumInterval;
    float attack = -std::expm1(-elapsed / 0.033);
    float fall = elapsed * (0.044 / 0.045);
    lastUpdate = now;
    NSInteger count = std::clamp((NSInteger)NSWidth(self.bounds) / 12, 8L, maxBands);
    bool changed = count != bands;
    bands = count;
    int lower = 1, upper = available ? std::clamp(int(11050. * 512 / rate), int(bands + 1), 256) : 256;
    for (int band = 0; band < bands; ++band) {
        float peak = 0;
        if (available) {
            int next = band + 1 == bands
                           ? upper
                           : std::clamp(int(65. * std::pow(170., double(band + 1) / bands) * 512 / rate),
                                        lower + 1, upper - int(bands - band - 1));
            for (int i = lower; i < next; ++i) {
                peak = std::max(peak, std::clamp((bins[i] - 26.f) / 59.f, 0.f, 1.f));
            }
            lower = next;
        }
        float previous = levels[band];
        levels[band] =
            peak > previous ? previous + attack * (peak - previous) : std::max(peak, previous - fall);
        if (litRows(previous) != litRows(levels[band])) {
            changed = true;
        }
    }
    if (changed) {
        self.needsDisplay = YES;
    }
    return std::any_of(levels.begin(), levels.begin() + bands, [](float level) { return level > 0; });
}
- (void)drawRect:(NSRect)dirty {
    [ThemeColor(@"background") setFill];
    NSRectFill(dirty);
    [ThemeColor(@"spectrumBackground") setFill];
    NSRect cells[maxBands * spectrumRows];
    NSInteger count = 0;
    CGFloat width = NSWidth(self.bounds);
    CGFloat h = (NSHeight(self.bounds) - 2) / spectrumRows;
    for (NSInteger band = 0; band < bands; ++band) {
        CGFloat x = std::floor(band * width / bands);
        CGFloat next = std::floor((band + 1) * width / bands);
        int rows = litRows(levels[band]);
        for (int row = 0; row < rows; ++row) {
            cells[count++] = NSMakeRect(x, 1 + row * h, next - x - 2, std::max(1., h - 1));
        }
    }
    if (count) {
        NSRectFillList(cells, count);
    }
}
@end

@implementation Browser (Extras)
- (void)startSpectrum {
    spectrumView = [Spectrum new];
    spectrumView.translatesAutoresizingMaskIntoConstraints = NO;
    [summaryPanel addSubview:spectrumView positioned:NSWindowBelow relativeTo:status];
    [NSLayoutConstraint activateConstraints:@[
        [spectrumView.leadingAnchor constraintEqualToAnchor:summaryPanel.leadingAnchor],
        [spectrumView.trailingAnchor constraintEqualToAnchor:summaryPanel.trailingAnchor],
        [spectrumView.topAnchor constraintEqualToAnchor:summaryPanel.topAnchor],
        [spectrumView.bottomAnchor constraintEqualToAnchor:summaryPanel.bottomAnchor]
    ]];
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(spectrumVisibilityChanged:)
                                               name:NSWindowDidChangeOcclusionStateNotification
                                             object:window];
}
- (BOOL)spectrumVisible {
    return window.visible && (window.occlusionState & NSWindowOcclusionStateVisible);
}
- (void)spectrumVisibilityChanged:(NSNotification *)note {
    if (!closing && playback) {
        auto state = playback->State();
        [self setSpectrumPlaying:state && state->transport_state == MC_PLAYBACK_PLAYING];
    }
}
- (void)setSpectrumPlaying:(BOOL)playing {
    Spectrum *view = (Spectrum *)spectrumView;
    BOOL visible = !horizontal.hidden && [self spectrumVisible];
    BOOL capture = playing && visible;
    if (spectrumCapturing != capture) {
        if (mc_visualizer_set_spectrum_enabled(core->Get(), capture) != MC_OK) {
            return;
        }
        spectrumCapturing = capture;
    }
    /* let the bars fade on pause or stop, but discard the tail when nobody can see it. */
    if (!visible && spectrumTimer) {
        [spectrumTimer invalidate];
        spectrumTimer = nil;
        [view clear];
    }
    if (!capture || spectrumTimer) {
        return;
    }
    spectrumTimer = [NSTimer timerWithTimeInterval:spectrumInterval
                                           repeats:YES
                                             block:^(NSTimer *timer) {
                                                 BOOL active = [view updateFrame:spectrumCapturing
                                                                         context:core->Get()];
                                                 if (!spectrumCapturing && !active) {
                                                     [timer invalidate];
                                                     spectrumTimer = nil;
                                                 }
                                             }];
    [NSRunLoop.mainRunLoop addTimer:spectrumTimer forMode:NSRunLoopCommonModes];
}
- (void)record:(NSString *)line {
    if (activity.count == 512) {
        [activity removeObjectAtIndex:0];
    }
    [activity addObject:line];
    if (activityPanel.visible) {
        [activityTable reloadData];
    }
}
- (void)showActivity:(id)sender {
    if (!activityPanel) {
        activityPanel = [[NSPanel alloc]
            initWithContentRect:NSMakeRect(0, 0, 680, 320)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        activityPanel.title = @"Activity Log";
        NSScrollView *scroll = [NSScrollView new];
        scroll.hasVerticalScroller = YES;
        scroll.hasHorizontalScroller = YES;
        activityTable = [NSTableView new];
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"Message"];
        column.title = @"Message";
        column.width = 1100;
        [activityTable addTableColumn:column];
        activityTable.dataSource = self;
        scroll.documentView = activityTable;
        activityPanel.contentView = scroll;
    }
    [activityTable reloadData];
    CenterDialog(activityPanel, window, activityPanel.frame.size);
    ShowWindow(activityPanel);
}
- (void)openURI:(id)sender {
    NSAlert *dialog = [NSAlert new];
    dialog.messageText = @"Play audio file or URL";
    NSTextField *path = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 400, 24)];
    dialog.accessoryView = path;
    [dialog addButtonWithTitle:@"Play"];
    [dialog addButtonWithTitle:@"Cancel"];
    if (uriPlayer) {
        [dialog addButtonWithTitle:@"Stop"];
    }
    dialog.window.initialFirstResponder = path;
#ifdef CARBON_TEST
    PrepareBackgroundWindow(dialog.window);
#endif
    [dialog beginSheetModalForWindow:window
                   completionHandler:^(NSModalResponse result) {
                       if (result == NSAlertThirdButtonReturn) {
                           [self report:uriPlayer->Stop()];
                       } else if (result == NSAlertFirstButtonReturn && path.stringValue.length) {
                           if (!uriPlayer) {
                               uriPlayer = std::make_unique<api::Player>(*core);
                           }
                           [self report:uriPlayer->Play(path.stringValue.UTF8String)];
                       }
                   }];
}
@end
