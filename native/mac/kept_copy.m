// A picture that an extension keeps, on the clipboard, and nothing on it.
#import "shared.h"
#import <ImageIO/ImageIO.h>
#include "../kept_picture.inc"

// Takes the folder that is the extension's own, a line feed and the name in it, as `kept_picture` does. It goes as what it is, so that
// what moves goes on moving, and as a PNG for all apps that know nothing else. Returns 0, with nothing changed, when it is no picture.
uint64_t bloodcast_kept_copy(const uint8_t *bytes, size_t len) {
    @autoreleasepool {
        size_t size;
        // `fileSystemRepresentation` of nothing at all throws.
        char *name = strndup((const char *)bytes ?: "", bytes ? len : 0);
        int fd = name ? kept_picture(name, &size) : -1;
        free(name);
        if (fd < 0) return 0;
        NSData *all = [[[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES] readDataOfLength:size];
        CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)all, NULL);
        NSString *kind = source ? (__bridge NSString *)CGImageSourceGetType(source) : nil;
        NSDictionary *about = source ? CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL)) : nil;
        double dots = [about[(__bridge id)kCGImagePropertyPixelWidth] doubleValue] * [about[(__bridge id)kCGImagePropertyPixelHeight] doubleValue];
        NSMutableData *png = nil;
        // One that claims to be endless must not fill the memory.
        if (kind && dots > 0 && dots <= 40000000) {
            if ([kind isEqualToString:NSPasteboardTypePNG]) png = [all mutableCopy];
            else {
                png = [NSMutableData data];
                CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)png, (__bridge CFStringRef)NSPasteboardTypePNG, 1, NULL);
                CGImageDestinationAddImageFromSource(to, source, 0, NULL);
                if (!CGImageDestinationFinalize(to)) png = nil;
                CFRelease(to);
            }
        }
        if (source) CFRelease(source);
        if (!png.length) return 0;
        NSPasteboard *pb = NSPasteboard.generalPasteboard;
        [pb clearContents];
        if (![kind isEqualToString:NSPasteboardTypePNG]) [pb setData:all forType:kind];
        return [pb setData:png forType:NSPasteboardTypePNG];
    }
}

uint64_t bloodcast_clipboard_empty(void) {
    [NSPasteboard.generalPasteboard clearContents];
    return 1;
}
