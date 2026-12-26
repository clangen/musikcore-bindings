#import "Browser.h"
#include "SidebarMotion.h"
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
        NSColor *fill = ThemeColor(row.heading ? @"panel" : row.selected ? @"surface" : @"background");
        if (!row.selected && row.hover) {
            fill = [fill blendedColorWithFraction:row.hover ofColor:ThemeColor(@"hover")];
        }
        [fill setFill];
        NSRectFill(rect);
        if (!row.dropTarget && (row.selected || row.hover)) {
            NSColor *border = ThemeColor(@"sidebarSelectionBorder");
            if (!row.selected) {
                border = [fill blendedColorWithFraction:row.hover ofColor:ThemeColor(@"border")];
            }
            [border setFill];
            NSFrameRectWithWidth(rect, 1);
            if (row.selected) {
                [ThemeColor(@"accent") setFill];
                NSRectFill(NSMakeRect(NSMinX(rect), NSMinY(rect), row.bandWidth, NSHeight(rect)));
            }
        }
        return row.heading ? 8 : row.bandWidth + row.iconGap;
    }
};

bool darkAppearance() {
    NSString *appearance = [NSAppearance.currentDrawingAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
    return [appearance isEqual:NSAppearanceNameDarkAqua];
}

NSBezierPath *sidebarPill(NSRect bounds, CGFloat inset = 0) {
    return [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(bounds, inset, 1) xRadius:9 yRadius:9];
}

class GlassStyle final : public carbon::ControlStyle {
  public:
    GlassStyle() : ControlStyle(5, carbon::selectionDuration) {}

    void drawButton(NSButton *button, BOOL hovering) const override {
        BOOL active = button.state == NSControlStateValueOn;
        if (active || (button.enabled && (hovering || button.highlighted))) {
            BOOL pressed = active || button.highlighted;
            [[ThemeColor(pressed ? @"accent" : @"foreground") colorWithAlphaComponent:pressed ? 0.22 : 0.10]
                setFill];
            [[NSBezierPath bezierPathWithRoundedRect:button.bounds xRadius:9 yRadius:9] fill];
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
        if (!row.dropTarget && (row.hover > 0 || row.selection > 0)) {
            rect.origin.x += row.indent;
            rect.size.width -= row.indent;
            NSBezierPath *pill = sidebarPill(rect, this->sidebarInset);
            CGFloat hover = row.hover * (1 - row.selection);
            if (hover > 0) {
                [[ThemeColor(@"foreground") colorWithAlphaComponent:0.04 * hover] setFill];
                [pill fill];
            }
            if (row.selection > 0) {
                bool dark = darkAppearance();
                NSColor *base = dark ? ThemeColor(@"accent") : NSColor.whiteColor;
                [[base colorWithAlphaComponent:(dark ? 0.30 : 0.90) * row.selection] setFill];
                [pill fill];
            }
        }
        return 12;
    }

    NSColor *sidebarText(bool selected) const override {
        if (selected && darkAppearance()) {
            return [NSColor colorWithWhite:0.98 alpha:1];
        }
        return ThemeColor(@"foreground");
    }
};
} // namespace

NSColor *carbon::ControlStyle::sidebarText(bool) const { return ThemeColor(@"foreground"); }

void carbon::ControlStyle::drawAcceptedSearch(NSRect bounds) const {
    NSColor *fill = ThemeColor(darkAppearance() ? @"mutedForeground" : @"surface");
    [[fill colorWithAlphaComponent:0.5] setFill];
    [sidebarPill(bounds) fill];
}

void carbon::ControlStyle::drawSidebarButton(NSRect bounds, SidebarGlyph glyph, CGFloat hover,
                                             bool pressed) const {
    constexpr CGFloat diameter = 18, arm = 3.25, offset = arm / 2;
    CGFloat x = NSMidX(bounds), y = NSMidY(bounds);
    NSColor *ink = ThemeColor(@"foreground");
    [[ink colorWithAlphaComponent:pressed ? 0.23 : 0.055 + 0.095 * hover] setFill];
    NSRect circle = NSMakeRect(x - diameter / 2, y - diameter / 2, diameter, diameter);
    [[NSBezierPath bezierPathWithOvalInRect:circle] fill];

    NSBezierPath *path = [NSBezierPath bezierPath];
    path.lineWidth = 2;
    path.lineJoinStyle = NSLineJoinStyleRound;
    path.lineCapStyle = NSLineCapStyleRound;
    if (glyph == SidebarGlyph::Add) {
        [path moveToPoint:NSMakePoint(x - arm, y)];
        [path lineToPoint:NSMakePoint(x + arm, y)];
        [path moveToPoint:NSMakePoint(x, y - arm)];
        [path lineToPoint:NSMakePoint(x, y + arm)];
    } else if (glyph == SidebarGlyph::Right) {
        [path moveToPoint:NSMakePoint(x - offset, y - arm)];
        [path lineToPoint:NSMakePoint(x + offset, y)];
        [path lineToPoint:NSMakePoint(x - offset, y + arm)];
    } else {
        [path moveToPoint:NSMakePoint(x - arm, y - offset)];
        [path lineToPoint:NSMakePoint(x, y + offset)];
        [path lineToPoint:NSMakePoint(x + arm, y - offset)];
    }
    [[ink colorWithAlphaComponent:0.59 + 0.27 * hover] setStroke];
    [path stroke];
}

const carbon::ControlStyle &carbon::ControlStyle::current() {
    static const SolidStyle solid;
    static const GlassStyle glass;
    if (CarbonLiquidGlass()) {
        return glass;
    }
    return solid;
}
