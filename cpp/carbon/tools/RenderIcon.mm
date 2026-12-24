#import <AppKit/AppKit.h>
#include <initializer_list>

namespace {
NSImageRep *loadArtwork(NSString *base, NSInteger pixels, NSInteger side) {
    if (pixels <= 128) {
        NSString *source = [base stringByAppendingFormat:@"-%ld.svg", (long)pixels];
        return [NSImageRep imageRepWithContentsOfFile:source];
    }

    /* keep the dash pattern in pixel units as the same 128-unit drawing scales to larger sizes. */
    NSURL *source = [NSURL fileURLWithPath:[base stringByAppendingString:@".svg"]];
    NSError *error = nil;
    NSXMLDocument *art = [[NSXMLDocument alloc] initWithContentsOfURL:source options:0 error:&error];
    NSArray<NSXMLNode *> *scale = [art nodesForXPath:@"//*[@id='scanlines']/@transform" error:&error];
    if (scale.count != 1) {
        NSLog(@"Cannot read scanline transform in %@: %@", source.path, error.localizedDescription);
        return nil;
    }
    scale.firstObject.stringValue = [NSString stringWithFormat:@"scale(1 %.10f)", 128.0 / side];
    NSImage *image = [[NSImage alloc] initWithData:art.XMLData];
    return image.representations.firstObject;
}

NSData *renderIcon(NSString *base, NSInteger pixels) {
    /* match the macOS icon inset, rounded down to whole pixels at smaller sizes. */
    NSInteger inset = pixels * 100 / 1024;
    NSInteger side = pixels - 2 * inset;
    NSImageRep *svg = loadArtwork(base, pixels, side);
    if (!svg) {
        return nil;
    }

    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                       pixelsWide:pixels
                                                                       pixelsHigh:pixels
                                                                    bitsPerSample:8
                                                                  samplesPerPixel:4
                                                                         hasAlpha:YES
                                                                         isPlanar:NO
                                                                   colorSpaceName:NSCalibratedRGBColorSpace
                                                                      bytesPerRow:0
                                                                     bitsPerPixel:0];
    NSGraphicsContext *context = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
    if (!context) {
        return nil;
    }

    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = context;
    CGContextClearRect(context.CGContext, CGRectMake(0, 0, pixels, pixels));
    BOOL drawn = [svg drawInRect:NSMakeRect(inset, inset, side, side)];
    [NSGraphicsContext restoreGraphicsState];
    if (!drawn) {
        return nil;
    }
    return [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}
} // namespace

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        if (argc != 3) {
            NSLog(@"usage: carbon-icon-render source-basename output.iconset");
            return 1;
        }
        NSString *base = @(argv[1]);
        NSString *output = @(argv[2]);
        for (int points : {16, 32, 128, 256, 512}) {
            for (int scale : {1, 2}) {
                NSString *name =
                    [NSString stringWithFormat:@"icon_%dx%d%@.png", points, points, scale == 2 ? @"@2x" : @""];
                NSString *path = [output stringByAppendingPathComponent:name];
                NSData *png = renderIcon(base, points * scale);
                if (![png writeToFile:path atomically:YES]) {
                    NSLog(@"Cannot render %@", path);
                    return 1;
                }
            }
        }
    }
    return 0;
}
