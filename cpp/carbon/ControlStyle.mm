#import "Browser.h"
#include <algorithm>

namespace {
constexpr CGFloat hoverOpacity = 0.12, disabledOpacity = 0.4;

void drawIcon(NSButton *button, BOOL tinted) {
    NSRect icon =
        NSMakeRect(floor(NSMidX(button.bounds)) - carbon::iconSize / 2,
                   floor(NSMidY(button.bounds)) - carbon::iconSize / 2, carbon::iconSize, carbon::iconSize);
    /* tint only the icon's opaque pixels, leaving the shared theme image unchanged. */
    CGContextRef context = NSGraphicsContext.currentContext.CGContext;
    if (tinted) {
        CGContextBeginTransparencyLayer(context, nullptr);
    }
    [button.image drawInRect:icon
                    fromRect:NSZeroRect
                   operation:NSCompositingOperationSourceOver
                    fraction:button.enabled ? 1 : disabledOpacity
              respectFlipped:YES
                       hints:nil];
    if (tinted) {
        [NSColor.whiteColor setFill];
        NSRectFillUsingOperation(icon, NSCompositingOperationSourceIn);
        CGContextEndTransparencyLayer(context);
    }
}

/* keep the endpoints fixed even when AppKit changes the native knob width. */
NSRect trackBounds(NSRect bounds, CGFloat height) {
    return NSInsetRect(bounds, 9, (NSHeight(bounds) - height) / 2);
}

void drawProgress(NSRect bar, CGFloat center, BOOL enabled) {
    bar.size.width = std::clamp(center - NSMinX(bar), 0., NSWidth(bar));
    [ThemeColor(enabled ? @"accent" : @"border") setFill];
    NSRectFill(bar);
}

class SolidStyle final : public carbon::ControlStyle {
  public:
    SolidStyle() : ControlStyle(0) {}

    void drawButton(NSButton *button, BOOL hovering) const override {
        BOOL active = button.state == NSControlStateValueOn;
        NSString *key = active                       ? @"selection"
                        : button.highlighted         ? @"controlPressed"
                        : hovering && button.enabled ? @"controlHover"
                                                     : @"control";
        [ThemeColor(key) setFill];
        NSRectFill(button.bounds);
        if (active && button.enabled && (button.highlighted || hovering)) {
            NSColor *overlay = button.highlighted ? NSColor.blackColor : NSColor.whiteColor;
            [[overlay colorWithAlphaComponent:hoverOpacity] setFill];
            NSRectFillUsingOperation(button.bounds, NSCompositingOperationSourceOver);
        }
        [ThemeColor(active ? @"accent" : @"border") setFill];
        NSFrameRectWithWidth(button.bounds, 1);
        drawIcon(button, active);
    }

    void drawTrack(NSRect bounds, CGFloat center, BOOL enabled) const override {
        [ThemeColor(@"background") setFill];
        NSRectFill(bounds);
        NSRect bar = trackBounds(bounds, 10);
        if (NSIsEmptyRect(bar)) {
            return;
        }
        drawProgress(bar, center, enabled);
        [ThemeColor(@"border") setFill];
        NSFrameRectWithWidth(bar, 1);
    }

    void drawThumb(NSRect thumb, BOOL dark, BOOL pressed) const override {
        NSString *color = dark ? @"mutedForeground" : @"surface";
        if (pressed) {
            color = dark ? @"foreground" : @"hover";
        }
        [ThemeColor(color) setFill];
        NSRectFill(thumb);
        [ThemeColor(@"border") setFill];
        NSFrameRectWithWidth(thumb, 1);
    }

    CGFloat drawRow(NSRect rect, const SidebarRow &row) const override {
        [ThemeColor(row.heading    ? @"panel"
                    : row.selected ? @"surface"
                    : row.hovered  ? @"hover"
                                   : @"background") setFill];
        NSRectFill(rect);
        if (!row.dropTarget && (row.selected || row.hovered)) {
            [ThemeColor(@"sidebarSelectionBorder") setFill];
            NSFrameRectWithWidth(rect, 1);
            if (row.selected) {
                [ThemeColor(@"accent") setFill];
                NSRectFill(NSMakeRect(NSMinX(rect), NSMinY(rect), row.bandWidth, NSHeight(rect)));
            }
        }
        return row.heading ? 8 : row.bandWidth + row.iconGap;
    }
};

enum class Highlight { Hover, Pressed, Selection };

NSColor *highlightColor(Highlight highlight) {
    if (highlight == Highlight::Hover) {
        return [ThemeColor(@"foreground") colorWithAlphaComponent:0.10];
    }
    if (highlight == Highlight::Selection) {
        NSString *appearance = [NSAppearance.currentDrawingAppearance
            bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
        if ([appearance isEqual:NSAppearanceNameAqua]) {
            return [ThemeColor(@"surface") colorWithAlphaComponent:0.80];
        }
    }
    return [ThemeColor(@"accent") colorWithAlphaComponent:0.22];
}

void DrawGlassHighlight(NSRect rect, Highlight highlight) {
    [highlightColor(highlight) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:9 yRadius:9] fill];
}

class GlassStyle final : public carbon::ControlStyle {
  public:
    GlassStyle() : ControlStyle(5) {}

    void drawButton(NSButton *button, BOOL hovering) const override {
        BOOL active = button.state == NSControlStateValueOn;
        if (active || (button.enabled && (hovering || button.highlighted))) {
            DrawGlassHighlight(button.bounds,
                               active || button.highlighted ? Highlight::Pressed : Highlight::Hover);
        }
        drawIcon(button, NO);
    }

    void drawTrack(NSRect bounds, CGFloat center, BOOL enabled) const override {
        constexpr CGFloat height = 5;
        NSRect bar = trackBounds(bounds, height);
        if (NSIsEmptyRect(bar)) {
            return;
        }
        [NSGraphicsContext saveGraphicsState];
        [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:height / 2 yRadius:height / 2] addClip];
        [[ThemeColor(@"foreground") colorWithAlphaComponent:0.18] setFill];
        NSRectFill(bar);
        drawProgress(bar, center, enabled);
        [NSGraphicsContext restoreGraphicsState];
    }

    void drawThumb(NSRect thumb, BOOL dark, BOOL) const override {
        /* keep the light handle distinct from a bright window behind the material. */
        CGFloat line = dark ? 0 : 1;
        NSRect bounds = NSInsetRect(thumb, line / 2, line / 2);
        CGFloat radius = NSWidth(bounds) / 2;
        NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:radius yRadius:radius];
        [ThemeColor(dark ? @"foreground" : @"surface") setFill];
        [path fill];
        if (line) {
            [ThemeColor(@"border") setStroke];
            path.lineWidth = line;
            [path stroke];
        }
    }

    CGFloat drawRow(NSRect rect, const SidebarRow &row) const override {
        if (!row.dropTarget && (row.selected || row.hovered)) {
            DrawGlassHighlight(NSInsetRect(rect, sidebarInset, 1),
                               row.selected ? Highlight::Selection : Highlight::Hover);
        }
        return 12;
    }
};
} // namespace

const carbon::ControlStyle &carbon::ControlStyle::current() {
    static const SolidStyle solid;
    static const GlassStyle glass;
    if (CarbonLiquidGlass()) {
        return glass;
    }
    return solid;
}
