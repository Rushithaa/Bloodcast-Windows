// A small queue of pictures, apart from Quick Look. The main thread only requests one and takes the finished pixels.
#include "../kept_picture.inc"

static NSData *local_picture(NSString *name) {
    size_t size;
    int fd = kept_picture(name.fileSystemRepresentation, &size);
    if (fd < 0) return nil;
    NSMutableData *data = [NSMutableData dataWithLength:size];
    size_t at = 0;
    while (at < size) {
        ssize_t n = read(fd, (uint8_t *)data.mutableBytes + at, size - at);
        if (n <= 0) break;
        at += (size_t)n;
    }
    close(fd);
    return at == size ? data : nil;
}

// Draws `image` as large as fits into `side` points at most, in the middle of the box, as straight pixels.
static NSMutableData *drawn(NSImage *image, float w, float h, float scale, double side, size_t need) {
    NSMutableData *pixels = [NSMutableData dataWithLength:need];
    size_t pw = (size_t)lround(w * scale), ph = (size_t)lround(h * scale);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(pixels.mutableBytes, pw, ph, 8, pw * 4, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    if (!c) return nil;
    double by = MIN(MIN((double)pw, side * scale) / image.size.width, MIN((double)ph, side * scale) / image.size.height);
    double dw = round(image.size.width * by), dh = round(image.size.height * by);
    NSGraphicsContext *before = NSGraphicsContext.currentContext;
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    [image drawInRect:NSMakeRect(floor(((double)pw - dw) / 2), floor(((double)ph - dh) / 2), dw, dh)];
    NSGraphicsContext.currentContext = before;
    CGContextRelease(c);
    straighten(pixels.mutableBytes, pw * ph);
    return pixels;
}

static NSData *small_sign(NSImage *image, float w, float h, float scale, uint32_t ink, size_t need) {
    NSMutableData *pixels = drawn(image, w, h, scale, sign_side(w, h), need);
    in_ink(pixels.mutableBytes, need / 4, ink);
    if (MAX(w, h) <= TILE_SIDE) put_on_tile(pixels.mutableBytes, (size_t)lround(w * scale), scale, is_dark_ink(ink));
    return pixels;
}

static NSData *small_drawing(NSData *data, float w, float h, float scale, uint32_t ink, size_t need) {
    NSImage *image = [[NSImage alloc] initWithData:data];
    if (!image || image.size.width <= 0 || image.size.height <= 0) return nil;
    NSData *pixels = drawn(image, w, h, scale, MAX(w, h), need);
    return is_sign(pixels.bytes, need / 4) ? small_sign(image, w, h, scale, ink, need) : pixels;
}

static NSData *small_picture(NSData *data, float w, float h, float scale, float radius, uint32_t ink, size_t need) {
    if (!data.length || data.length > PICTURE_LIMIT) return nil;
    if (is_drawing(data.bytes, data.length)) return small_drawing(data, w, h, scale, ink, need);
    CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL);
    if (!source) return nil;
    NSDictionary *info = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
    double wide = [info[(__bridge id)kCGImagePropertyPixelWidth] doubleValue];
    double tall = [info[(__bridge id)kCGImagePropertyPixelHeight] doubleValue];
    CGImageRef image = NULL;
    if (wide > 0 && tall > 0 && wide * tall <= 40000000) {
        NSDictionary *options = @{(__bridge id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
                                  (__bridge id)kCGImageSourceCreateThumbnailWithTransform: @YES,
                                  (__bridge id)kCGImageSourceThumbnailMaxPixelSize: @(MAX(w, h) * scale)};
        image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
    }
    CFRelease(source);
    if (!image) return nil;
    NSMutableData *pixels = [NSMutableData dataWithLength:need];
    fill_thumb(image, w, h, scale, radius, pixels.mutableBytes);
    NSData *done = pixels;
    if (is_mark(pixels.bytes, (size_t)lround(w * scale), (size_t)lround(h * scale))) done = small_sign([[NSImage alloc] initWithCGImage:image size:NSZeroSize], w, h, scale, ink, need);
    CGImageRelease(image);
    return done;
}

uint64_t bloodcast_extension_thumb(const uint8_t *bytes, size_t len, float w, float h, float scale, float radius, uint32_t ink, uint8_t *out, size_t cap) {
    static NSMutableDictionary<NSString *, NSData *> *ready;
    static NSMutableSet<NSString *> *pending;
    size_t need = (size_t)lround(w * scale) * (size_t)lround(h * scale) * 4;
    if (!need || need > cap || need > (2 << 20)) return 2;
    NSString *name = bloodcast_text_of(bytes, len);
    if (!name.length) return 2;
    NSString *key = [NSString stringWithFormat:@"%g %g %g %x %@", w, h, scale, ink, name];
    if (!ready) { ready = [NSMutableDictionary dictionary]; pending = [NSMutableSet set]; }
    NSData *got = ready[key];
    if (got) {
        [ready removeObjectForKey:key];
        if (got.length != need) return 2;
        memcpy(out, got.bytes, need);
        return 1;
    }
    if (pending.count >= 4 || [pending containsObject:key]) return 0;
    BOOL web = [name hasPrefix:@"https://"];
    NSURL *url = web ? [NSURL URLWithString:name] : nil;
    if (web && (!url.host.length || url.user || url.password || url.port)) return 2;
    [pending addObject:key];
    void (^make)(NSData *) = ^(NSData *data) {
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            @autoreleasepool {
                NSData *pixels = small_picture(web ? data : local_picture(name), w, h, scale, radius, ink, need);
                dispatch_async(dispatch_get_main_queue(), ^{
                    [pending removeObject:key];
                    if (ready.count >= 24) [ready removeObjectForKey:ready.allKeys.firstObject];
                    ready[key] = pixels ?: NSData.data;
                    bloodcast_wake_loop();
                });
            }
        });
    };
    if (web) bloodcast_fetch_picture(name, make);
    else make(nil);
    return 0;
}
