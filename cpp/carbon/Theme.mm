#import "Browser.h"
#include <algorithm>
#include <filesystem>
#include <mach-o/dyld.h>

namespace {
constexpr NSUInteger hexColorLength = 7;
constexpr unsigned redShift = 16, greenShift = 8, blueShift = 0;
constexpr int hexBase = 16;
constexpr CGFloat selectionTint = 0.45, backgroundTint = 0.12;
CGFloat component(unsigned rgb, unsigned shift) { return ((rgb >> shift) & UINT8_MAX) / CGFloat(UINT8_MAX); }
} // namespace
static NSMutableDictionary *colors;
static BOOL gruvbox;

NSArray<NSString *> *CarbonThemes() { return @[ @"Follow System", @"Light", @"Dark", @"Gruvbox Dark Medium" ]; }
static NSArray<NSString *> *themeNames() {
    return @[ @"", NSAppearanceNameAqua, NSAppearanceNameDarkAqua, @"gruvbox" ];
}
NSInteger CarbonThemeIndex() {
    NSString *saved = carbon::Preferences()[@"CarbonAppearance"];
    NSUInteger index = [themeNames() indexOfObject:saved ?: @""];
    return index == NSNotFound ? 0 : index;
}
void ApplyCarbonTheme(NSInteger index) {
    NSString *name = themeNames()[index];
    carbon::SetPreference(@"CarbonAppearance", name);
    /* Gruvbox uses dark AppKit controls with the WTL palette and icons. */
    gruvbox = [name isEqual:@"gruvbox"];
    [colors removeAllObjects];
    NSApp.appearance =
        name.length ? [NSAppearance appearanceNamed:gruvbox ? NSAppearanceNameDarkAqua : name] : nil;
}

static NSString *paletteName(NSAppearance *appearance) {
    if (gruvbox) {
        return @"gruvbox";
    }
    NSString *match =
        [appearance bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    return [match isEqual:NSAppearanceNameDarkAqua] ? @"dark" : @"light";
}

static NSString *themeDirectory(NSAppearance *appearance) {
    static NSString *root = [] {
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::string path(size, '\0');
        _NSGetExecutablePath(path.data(), &size);
        auto dir = std::filesystem::canonical(path.c_str()).parent_path();
        return Text(
            (dir.filename() == "MacOS" ? dir.parent_path() / "Resources/themes" : dir / "resources/wtl/themes")
                .string());
    }();
    return [root stringByAppendingPathComponent:paletteName(appearance)];
}
NSColor *CarbonTint() {
    NSArray *rgb = carbon::Preferences()[@"CarbonTint"];
    if (rgb.count != 3) {
        return nil;
    }
    return [NSColor colorWithSRGBRed:[rgb[0] doubleValue]
                               green:[rgb[1] doubleValue]
                                blue:[rgb[2] doubleValue]
                               alpha:1];
}
void SetCarbonTint(NSColor *color) {
    NSColor *rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (rgb) {
        carbon::SetPreference(@"CarbonTint",
                              @[ @(rgb.redComponent), @(rgb.greenComponent), @(rgb.blueComponent) ]);
    } else {
        carbon::SetPreference(@"CarbonTint", nil);
    }
    [colors removeAllObjects];
}
NSColor *ThemeColor(NSString *key) {
    if (!colors) {
        colors = [NSMutableDictionary dictionary];
    }
    if (colors[key]) {
        return colors[key];
    }
    NSColor *tint = CarbonTint();
    colors[key] = [NSColor colorWithName:nil
                         dynamicProvider:^NSColor *(NSAppearance *appearance) {
                             static NSMutableDictionary *palettes = [NSMutableDictionary dictionary];
                             NSString *dir = themeDirectory(appearance);
                             NSDictionary *palette = palettes[dir];
                             if (!palette) {
                                 NSData *data = [NSData
                                     dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"theme.json"]];
                                 palette = data ? [NSJSONSerialization JSONObjectWithData:data
                                                                                  options:0
                                                                                    error:nil][@"colors"] : @{};
                                 palettes[dir] = palette;
                             }
                             NSString *value = palette[key];
                             if (value.length != hexColorLength) {
                                 return NSColor.windowBackgroundColor;
                             }
                             unsigned rgb = (unsigned)strtoul(value.UTF8String + 1, nullptr, hexBase);
                             NSColor *base = [NSColor colorWithSRGBRed:component(rgb, redShift)
                                                                 green:component(rgb, greenShift)
                                                                  blue:component(rgb, blueShift)
                                                                 alpha:1];
                             if (!tint || [key isEqual:@"foreground"] || [key isEqual:@"headingText"]) {
                                 return base;
                             }
                             BOOL strong = [key isEqual:@"heading"] || [key isEqual:@"categoryHeading"] ||
                                           [key isEqual:@"selection"];
                             CGFloat amount = [key isEqual:@"accent"] ? 1
                                              : strong                ? selectionTint
                                                                      : backgroundTint;
                             return [base blendedColorWithFraction:amount ofColor:tint];
                         }];
    return colors[key];
}

/* tint the material once, below all the controls in the pane. */
@interface GlassPanelTint : NSView
@property(nonatomic, copy) NSString *colorKey;
@end

@implementation GlassPanelTint
- (NSView *)hitTest:(NSPoint)point {
    return nil;
}
- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    if (![paletteName(self.effectiveAppearance) isEqual:@"light"]) {
        return;
    }
    NSColor *base = [ThemeColor(self.colorKey) colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    /* WTL adds 15 to each premultiplied channel at alpha 128. AppKit takes
    straight RGB, so add 15/128 and stop before any channel clips. */
    CGFloat lift = std::min(15.0 / 128, 1.0 - base.brightnessComponent);
    [[NSColor colorWithSRGBRed:base.redComponent + lift
                         green:base.greenComponent + lift
                          blue:base.blueComponent + lift
                         alpha:128.0 / 255] setFill];
    NSRectFillUsingOperation(dirty, NSCompositingOperationSourceOver);
}
@end

NSVisualEffectView *GlassBackdrop(NSRect frame, NSString *colorKey) {
    NSVisualEffectView *backdrop = [[NSVisualEffectView alloc] initWithFrame:frame];
    backdrop.material = NSVisualEffectMaterialSidebar;
    backdrop.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    backdrop.state = NSVisualEffectStateActive;
    backdrop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    GlassPanelTint *tint = [[GlassPanelTint alloc] initWithFrame:backdrop.bounds];
    tint.identifier = @"glassPanelTint";
    tint.colorKey = colorKey;
    tint.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [backdrop addSubview:tint];
    return backdrop;
}

NSColor *ListHeaderColor(ListHeader header) {
    BOOL dark = [paletteName(NSAppearance.currentDrawingAppearance) isEqual:@"dark"];
    if (header == ListHeader::Category) {
        return ThemeColor(dark ? @"categoryHeading" : @"heading");
    }
    return ThemeColor(dark ? @"listHeader" : @"surfaceAlt");
}
NSImage *ThemeIcon(NSString *name) {
    static NSMutableDictionary *icons = [NSMutableDictionary dictionary];
    if (!icons[name]) {
        icons[name] =
            [NSImage imageWithSize:NSMakeSize(carbon::iconSize, carbon::iconSize)
                           flipped:NO
                    drawingHandler:^BOOL(NSRect rect) {
                        static NSMutableDictionary *images = [NSMutableDictionary dictionary];
                        NSString *file = [themeDirectory(NSAppearance.currentDrawingAppearance)
                            stringByAppendingPathComponent:[NSString stringWithFormat:@"icons/%@.ico", name]];
                        NSImage *image = images[file];
                        if (!image) {
                            image = [[NSImage alloc] initWithContentsOfFile:file];
                            images[file] = image;
                        }
                        [image drawInRect:rect];
                        return image != nil;
                    }];
    }
    return icons[name];
}
