// make-pictures WINDOW.png OUT.png [OLD.png]: a picture of a window, with its glass, on a blurred desktop. With OLD, says
// whether that shows another look: exit code 3.
#import <AppKit/AppKit.h>

#define AROUND 40

static NSColor *color(int rgb, double alpha) { return [NSColor colorWithDeviceRed:(rgb >> 16 & 255) / 255.0 green:(rgb >> 8 & 255) / 255.0 blue:(rgb & 255) / 255.0 alpha:alpha]; }

static NSBitmapImageRep *on_desktop(NSBitmapImageRep *window) {
    const NSInteger w = window.pixelsWide + 2 * AROUND, h = window.pixelsHigh + 2 * AROUND;
    NSBitmapImageRep *out = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:out];
    const CGFloat stops[] = {0, 0.45, 1};
    [[[NSGradient alloc] initWithColors:@[color(0x5A1F5E, 1), color(0x6B1640, 1), color(0x24081F, 1)] atLocations:stops colorSpace:NSColorSpace.deviceRGBColorSpace] drawInRect:NSMakeRect(0, 0, w, h) angle:-25];
    const struct { double x, y, wide; int rgb; double alpha; } glows[] = {{0.55, 1.02, 0.5, 0xD8443F, 0.95}, {0.68, 1.03, 0.24, 0xF6C48A, 0.95}, {0, 0.78, 0.3, 0x6A2C80, 0.8}, {0.12, 0.05, 0.35, 0x8A1A48, 0.7}};
    for (size_t i = 0; i < sizeof glows / sizeof *glows; i++) {
        const NSPoint at = NSMakePoint(w * glows[i].x, h * glows[i].y);
        [[[NSGradient alloc] initWithStartingColor:color(glows[i].rgb, glows[i].alpha) endingColor:color(glows[i].rgb, 0)] drawFromCenter:at radius:0 toCenter:at radius:w * glows[i].wide options:0];
    }
    NSShadow *shadow = [NSShadow new];
    shadow.shadowColor = color(0, 0.5);
    shadow.shadowBlurRadius = 22;
    shadow.shadowOffset = NSMakeSize(0, -8);
    [shadow set];
    [window drawInRect:NSMakeRect(AROUND, AROUND, window.pixelsWide, window.pixelsHigh) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:NO hints:nil];
    [NSGraphicsContext.currentContext flushGraphics];
    return out;
}

// Whether more than one pixel in 300 is clearly another one. Two runs of the same version differ by less.
static bool differs(NSBitmapImageRep *a, NSBitmapImageRep *b) {
    if (!b || a.pixelsWide != b.pixelsWide || a.pixelsHigh != b.pixelsHigh) return true;
    long others = 0;
    for (NSInteger y = 0; y < a.pixelsHigh; y++) for (NSInteger x = 0; x < a.pixelsWide; x++) {
        NSUInteger p[5] = {0}, q[5] = {0};
        [a getPixel:p atX:x y:y];
        [b getPixel:q atX:x y:y];
        for (int i = 0; i < 3; i++) if (labs((long)p[i] - (long)q[i]) > 24) { others++; break; }
    }
    return others * 300 > a.pixelsWide * a.pixelsHigh;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 3) return 2;
        NSBitmapImageRep *window = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[1])]];
        if (!window) return 1;
        NSData *png = [on_desktop(window) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (![png writeToFile:@(argv[2]) atomically:YES]) return 1;
        if (argc < 4) return 0;
        return differs([NSBitmapImageRep imageRepWithData:png], [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[3])]]) ? 3 : 0;
    }
}
