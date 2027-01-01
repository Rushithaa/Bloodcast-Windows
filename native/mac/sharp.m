// The icons of apps and files, sharp at any size.
#import "shared.h"
#include <math.h>

// The icon `side` pixels wide as macOS draws it, as premultiplied sRGB RGBA.
static NSData *drawn(NSImage *icon, size_t side) {
    NSMutableData *px = [NSMutableData dataWithLength:side * side * 4];
    CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(px.mutableBytes, side, side, 8, side * 4, colors, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(colors);
    if (!c) return px;
    NSGraphicsContext *before = NSGraphicsContext.currentContext;
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationHigh;
    [icon drawInRect:NSMakeRect(0, 0, side, side) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1];
    NSGraphicsContext.currentContext = before;
    CGContextRelease(c);
    return px;
}

// How wide the body of an app's icon is without its shadow, or 0 when it is not as far from all four edges, as that of a file.
static size_t body_of(const uint8_t *px, size_t side) {
    size_t from[4];
    for (size_t edge = 0; edge < 4; edge++) {
        size_t i = 0;
        for (; i < side / 2; i++) {
            size_t at = edge & 1 ? side - 1 - i : i;
            if (px[(edge & 2 ? at * side + side / 2 : side / 2 * side + at) * 4 + 3] >= 192) break;
        }
        from[edge] = i;
    }
    return from[0] < side / 2 && from[0] == from[1] && from[1] == from[2] && from[2] == from[3] ? side - 2 * from[0] : 0;
}

// The icon `side` pixels wide, as premultiplied sRGB RGBA. macOS keeps an icon in a few sizes, in which its body is a whole number
// of pixels wide. In between it is not, and has a gray line around it. So the next larger one is made smaller here, until its
// body is a whole number again and as far from all four edges. Each pixel is the mean of what it covers.
NSData *bloodcast_sharp_icon(NSImage *icon, size_t side) {
    size_t kept = 32;
    while (kept < side) kept *= 2;
    NSData *px = drawn(icon, kept);
    const uint8_t *from = px.bytes;
    const size_t body = body_of(from, kept);
    size_t to = body ? body * side / kept : side;
    if ((side - to) % 2) to--;
    const double step = (double)(body ? body : kept) / to, middle = kept / 2.0;
    NSMutableData *out = [NSMutableData dataWithLength:side * side * 4];
    uint8_t *at = out.mutableBytes;
    for (size_t y = 0; y < side; y++) for (size_t x = 0; x < side; x++, at += 4) {
        const double top = middle + (y - side / 2.0) * step, left = middle + (x - side / 2.0) * step;
        double sum[4] = {0};
        for (size_t j = (size_t)MAX(0, top); j < kept && j < top + step; j++) {
            const double high = MIN(j + 1, top + step) - MAX(j, top);
            for (size_t i = (size_t)MAX(0, left); high > 0 && i < kept && i < left + step; i++) {
                const double much = high * (MIN(i + 1, left + step) - MAX(i, left));
                for (size_t k = 0; much > 0 && k < 4; k++) sum[k] += much * from[(j * kept + i) * 4 + k];
            }
        }
        for (size_t k = 0; k < 4; k++) at[k] = (uint8_t)lround(sum[k] / (step * step));
    }
    return out;
}
