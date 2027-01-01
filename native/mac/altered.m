// What a picture says about itself, and copies of it that are smaller or of another kind, for extensions (native/altered.h).
#import "shared.h"
#import "altered.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "../altered.h"
#include "../dots.h"

// More dots than this are no picture that anyone has.
#define MOST_DOTS 200000000.0

static NSString *kind_named(NSString *name) {
    return @{@"jpeg": UTTypeJPEG.identifier, @"png": UTTypePNG.identifier, @"heic": UTTypeHEIC.identifier, @"tiff": UTTypeTIFF.identifier, @"gif": UTTypeGIF.identifier}[name];
}

static NSString *name_of_kind(NSString *kind) {
    NSString *end = [UTType typeWithIdentifier:kind].preferredFilenameExtension ?: @"";
    return [end isEqualToString:@"jpg"] ? @"jpeg" : end;
}

// What JSON can say of `value`: bytes and dates are left out, and so is what no app would show.
static id sayable(id value) {
    if ([value isKindOfClass:NSString.class]) return [value length] < 2000 ? value : nil;
    if ([value isKindOfClass:NSNumber.class]) return isfinite([value doubleValue]) ? value : nil;
    if ([value isKindOfClass:NSArray.class]) {
        NSMutableArray *all = [NSMutableArray array];
        for (id one in value) { id said = all.count < 100 ? sayable(one) : nil; if (said) [all addObject:said]; }
        return all.count ? all : nil;
    }
    if (![value isKindOfClass:NSDictionary.class]) return nil;
    NSMutableDictionary *all = [NSMutableDictionary dictionary];
    [value enumerateKeysAndObjectsUsingBlock:^(id key, id one, BOOL *stop) { (void)stop; id said = sayable(one); if (said) all[[key description]] = said; }];
    return all.count ? all : nil;
}

// `{Exif}`, `{TIFF}` and so on, without their brackets.
static NSMutableDictionary *about_in(NSDictionary *found) {
    NSMutableDictionary *out = [NSMutableDictionary dictionary];
    for (NSString *key in found) {
        if (![key hasPrefix:@"{"]) continue;
        id said = sayable(found[key]);
        if (said) out[[key substringWithRange:NSMakeRange(1, key.length - 2)]] = said;
    }
    return out;
}

static CGImageRef smaller(CGImageSourceRef from, int w, int h, double wide, double high) {
    // It comes turned the way that one sees it, never larger than it is.
    double scale = MIN(1, MIN(w ? w / wide : 1, h ? h / high : 1));
    int longest = MAX(1, (int)lround(MAX(wide, high) * scale));
    return CGImageSourceCreateThumbnailAtIndex(from, 0, (__bridge CFDictionaryRef)@{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (id)kCGImageSourceCreateThumbnailWithTransform: @YES, (id)kCGImageSourceThumbnailMaxPixelSize: @(longest), (id)kCGImageSourceShouldCacheImmediately: @YES});
}

static NSData *written(CGImageRef picture, NSString *kind, int quality) {
    NSMutableData *all = [NSMutableData data];
    CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)all, (__bridge CFStringRef)kind, 1, NULL);
    if (!to) return nil;
    // No kind that can't be seen through gets black where nothing was.
    CGImageDestinationAddImage(to, picture, (__bridge CFDictionaryRef)@{(id)kCGImageDestinationLossyCompressionQuality: @(quality / 100.0), (id)kCGImageDestinationBackgroundColor: (__bridge id)CGColorGetConstantColor(kCGColorWhite)});
    bool ok = CGImageDestinationFinalize(to);
    CFRelease(to);
    return ok ? all : nil;
}

NSData *bloodcast_altered(NSArray<NSString *> *p) {
    if (p.count != ALTERED_PARTS) return nil;
    const char *part[ALTERED_PARTS];
    for (int i = 0; i < ALTERED_PARTS; i++) part[i] = p[(NSUInteger)i].UTF8String;
    Altered a;
    if (!altered_open(&a, part)) return nil;
    NSData *all = [[[NSFileHandle alloc] initWithFileDescriptor:a.fd closeOnDealloc:YES] readDataOfLength:(NSUInteger)a.len];
    CGImageSourceRef from = all.length ? CGImageSourceCreateWithData((__bridge CFDataRef)all, NULL) : NULL;
    NSString *kind = from ? (__bridge NSString *)CGImageSourceGetType(from) : nil;
    NSDictionary *found = kind ? CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(from, 0, NULL)) : nil;
    double wide = [found[(id)kCGImagePropertyPixelWidth] doubleValue], high = [found[(id)kCGImagePropertyPixelHeight] doubleValue];
    // From 5 on it lies on its side.
    if ([found[(id)kCGImagePropertyOrientation] intValue] > 4) { double was = wide; wide = high, high = was; }
    NSMutableDictionary *out = nil;
    if (wide > 0 && high > 0 && wide * high <= MOST_DOTS) {
        out = about_in(found);
        out[@"width"] = @(wide), out[@"height"] = @(high), out[@"size"] = @(all.length), out[@"format"] = name_of_kind(kind), out[@"frames"] = @(CGImageSourceGetCount(from));
    }
    if (out && *a.folder && !dots_fit(wide, high, [found[(id)kCGImagePropertyDepth] intValue])) out = nil;
    if (out && *a.folder) {
        NSString *as = *a.kind ? kind_named(@(a.kind)) : kind_named(name_of_kind(kind)) ?: UTTypePNG.identifier;
        CGImageRef picture = as ? smaller(from, a.w, a.h, wide, high) : NULL;
        NSData *copy = picture ? written(picture, as, a.quality) : nil;
        char name[300];
        if (copy && altered_keep(&a, name_of_kind(as).UTF8String, copy.bytes, copy.length, name)) {
            // What it said, such as where it was taken, is not in the copy.
            out = [@{@"file": a.beside ? [@(a.folder) stringByAppendingPathComponent:@(name)] : @(name), @"width": @(CGImageGetWidth(picture)), @"height": @(CGImageGetHeight(picture)), @"size": @(copy.length), @"format": name_of_kind(as), @"was": @(all.length)} mutableCopy];
        } else out = nil;
        if (picture) CGImageRelease(picture);
    }
    if (from) CFRelease(from);
    return out ? [NSJSONSerialization dataWithJSONObject:out options:NSJSONWritingSortedKeys error:nil] : nil;
}
