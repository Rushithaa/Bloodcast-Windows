// Our own signs, the drawings of ../icons.inc, as pixels. Part of bloodcast_mac.m.
#include "../tile.inc"

// The interface icons, as SVG by name.
static const struct { const char *name, *svg; } k_icons[] = {
#include "../own.inc"
#include "../drawn.inc"
#include "../icons.inc"
};

// A sign, or the lines of one that an extension brings: a path of SVG, which begins with M as no name does.
NSImage *bloodcast_icon_named(NSString *name) {
    if ([name hasPrefix:@"M"]) {
        NSCharacterSet *others = [NSCharacterSet characterSetWithCharactersInString:@"MmLlHhVvCcAaZz0123456789 .,-"].invertedSet;
        if ([name rangeOfCharacterFromSet:others].location != NSNotFound) return nil;
        return [[NSImage alloc] initWithData:[[NSString stringWithFormat:@"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\" viewBox=\"0 0 16 16\" fill=\"none\" stroke=\"#000\" stroke-width=\"1.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"%@\"/></svg>", name] dataUsingEncoding:NSUTF8StringEncoding]];
    }
    for (size_t i = 0; i < sizeof k_icons / sizeof *k_icons; i++) {
        if (![name isEqualToString:@(k_icons[i].name)]) continue;
        return [[NSImage alloc] initWithData:[NSData dataWithBytes:k_icons[i].svg length:strlen(k_icons[i].svg)]];
    }
    return nil;
}

// The coverage of icon `name` at `pt` points in the middle of a side x side box, one byte per pixel. On whole pixels: macOS makes
// a picture of the drawing first, and between them it would only blur that.
static NSData *icon_coverage(NSString *name, double pt, double scale, size_t side) {
    NSImage *image = bloodcast_icon_named(name) ?: bloodcast_icon_named(@"bloodcast"); // An extension can name one that is newer than this Bloodcast.
    if (!image) return nil;
    NSSize size = NSMakeSize(round(pt * scale), round(pt * scale));
    image.size = size;
    NSMutableData *px = [NSMutableData dataWithLength:side * side * 4], *out = [NSMutableData dataWithLength:side * side];
    CGContextRef c = bitmap(px.mutableBytes, side);
    if (!c) return nil;
    draw_image(c, image, NSMakeRect(floor((side - size.width) / 2.0), floor((side - size.height) / 2.0), size.width, size.height));
    CGContextRelease(c);
    const uint8_t *p = px.bytes;
    uint8_t *q = out.mutableBytes;
    for (size_t i = 0; i < side * side; i++) q[i] = p[i * 4 + 3];
    return out;
}

// Draws sign `name` in colour `ink` into `out`, straight RGBA, and returns its side, or 0 when there is none.
static uint64_t draw_sign(NSString *name, double pt, double scale, size_t side, uint32_t ink, bool tile, uint8_t *out) {
    NSData *mask = icon_coverage(name, pt, scale, side);
    if (!mask) return 0;
    const uint8_t *m = mask.bytes;
    // Blood blends in linear light, where a half-covered pixel comes out too bright on a dark
    // panel. Bend the coverage so it lands where ordinary blending would put it. On a tile that comes later, for all of it.
    double light = (0.2126 * ((ink >> 16) & 255) + 0.7152 * ((ink >> 8) & 255) + 0.0722 * (ink & 255)) / 255.0;
    double back = 0.2, lb = to_linear(back), span = to_linear(light) - lb;
    for (size_t i = 0; i < side * side; i++) {
        double a = m[i] / 255.0;
        if (span > 0.02 && !tile) a = (to_linear(back + a * (light - back)) - lb) / span;
        out[i * 4] = (ink >> 16) & 255; out[i * 4 + 1] = (ink >> 8) & 255; out[i * 4 + 2] = ink & 255;
        out[i * 4 + 3] = (uint8_t)lround(a * 255.0);
    }
    if (tile) put_on_tile(out, side, (float)scale, is_dark_ink(ink));
    return side;
}
