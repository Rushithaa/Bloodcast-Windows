// The background of the desktop, and a text that is very large across the screen.
#import "shared.h"
#import <ImageIO/ImageIO.h>
#include "../wallpaper.h"
#include "../dots.h"
#include <limits.h>

// Makes the picture that an extension keeps the background of all displays. `folder` is where Bloodcast keeps its copy. Returns 0, with
// nothing changed, when it is no picture.
uint64_t bloodcast_wallpaper(const uint8_t *name, size_t len, const uint8_t *folder, size_t folder_len) {
    @autoreleasepool {
        char path[PATH_MAX], *from = strndup((const char *)name ?: "", name ? len : 0), *to = strndup((const char *)folder ?: "", folder ? folder_len : 0);
        int copied = from && to ? wallpaper_copy(from, to, path, sizeof path) : WALLPAPER_MISSING;
        if (copied != WALLPAPER_SET) { free(from), free(to); return copied; }
        NSURL *url = [NSURL fileURLWithFileSystemRepresentation:path isDirectory:NO relativeToURL:nil];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        NSDictionary *about = source ? CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL)) : nil;
        double wide = [about[(__bridge id)kCGImagePropertyPixelWidth] doubleValue], high = [about[(__bridge id)kCGImagePropertyPixelHeight] doubleValue];
        if (!source || wide <= 0 || high <= 0) {
            if (source) CFRelease(source);
            unlink(path), free(from), free(to);
            return WALLPAPER_MISSING;
        }
        // The system unpacks it after each start, so one that is larger than the memory would never end that.
        if (!dots_fit(wide, high, [about[(__bridge id)kCGImagePropertyDepth] intValue])) {
            CFRelease(source), unlink(path), free(from), free(to);
            return WALLPAPER_TOO_LARGE;
        }
        BOOL set = NO;
        for (NSScreen *one in NSScreen.screens) set |= [NSWorkspace.sharedWorkspace setDesktopImageURL:url forScreen:one options:@{} error:nil];
        CFRelease(source);
        if (set) wallpaper_tidy(to); else unlink(path);
        free(from), free(to);
        return set ? WALLPAPER_SET : WALLPAPER_REFUSED;
    }
}

// It takes the keyboard, so that any key ends it.
@interface BloodcastLarge : NSPanel
@end
static BloodcastLarge *g_large;
@implementation BloodcastLarge
- (BOOL)canBecomeKeyWindow { return YES; }
- (void)sendEvent:(NSEvent *)event {
    if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeRightMouseDown) [self close]; else [super sendEvent:event];
}
- (void)resignKeyWindow { [super resignKeyWindow]; [self close]; }
- (void)close {
    if (g_large == self) g_large = nil;
    [super close];
}
@end

// The largest size at which all of `text` has room, each word whole if it can be.
static CGFloat size_for(NSString *text, NSSize room, NSMutableDictionary *how) {
    CGFloat low = 24, high = 400;
    while (high - low > 1) {
        CGFloat pt = floor((low + high) / 2);
        how[NSFontAttributeName] = bloodcast_font(pt, TYPE_TITLE);
        BOOL whole = [text boundingRectWithSize:NSMakeSize(room.width, CGFLOAT_MAX) options:NSStringDrawingUsesLineFragmentOrigin attributes:how].size.height <= room.height;
        if (whole) for (NSString *word in [text componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) if ([word sizeWithAttributes:how].width > room.width) { whole = NO; break; }
        if (whole) low = pt; else high = pt;
    }
    return low;
}

// Shows `text` as large as it fits on the display with the pointer, until a key, a click or another window.
void bloodcast_show_large(const uint8_t *bytes, size_t len) {
    @autoreleasepool {
        NSString *text = [bloodcast_text_of(bytes, len) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!text.length) return;
        if (text.length > 2000) text = [text substringToIndex:[text rangeOfComposedCharacterSequenceAtIndex:2000].location];
        NSRect screen = bloodcast_pointed_screen().visibleFrame;
        NSSize room = NSMakeSize(floor(screen.size.width * 0.86), floor(screen.size.height * 0.8));
        NSMutableParagraphStyle *lines = [NSMutableParagraphStyle new];
        lines.alignment = NSTextAlignmentCenter;
        NSMutableDictionary *how = [@{NSParagraphStyleAttributeName: lines, NSForegroundColorAttributeName: NSColor.whiteColor} mutableCopy];
        how[NSFontAttributeName] = bloodcast_font(size_for(text, room, how), TYPE_TITLE);
        NSTextField *words = [NSTextField wrappingLabelWithString:@""];
        words.attributedStringValue = [[NSAttributedString alloc] initWithString:text attributes:how];
        words.selectable = NO;
        NSSize fit = [words sizeThatFits:room];
        fit = NSMakeSize(MIN(ceil(fit.width), room.width), MIN(ceil(fit.height), room.height));
        NSRect f = NSMakeRect(round(NSMidX(screen) - fit.width / 2 - 40), round(NSMidY(screen) - fit.height / 2 - 24), fit.width + 80, fit.height + 48);
        BloodcastLarge *panel = [[BloodcastLarge alloc] initWithContentRect:f styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
        panel.releasedWhenClosed = NO;
        panel.canHide = NO;
        panel.hidesOnDeactivate = NO;
        panel.opaque = NO;
        panel.backgroundColor = NSColor.clearColor;
        panel.level = NSStatusWindowLevel;
        panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
        NSView *back = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, f.size.width, f.size.height)];
        back.wantsLayer = YES;
        back.layer.backgroundColor = [NSColor colorWithWhite:0.07 alpha:0.92].CGColor;
        back.layer.cornerRadius = 28;
        words.frame = NSMakeRect(40, 24, fit.width, fit.height);
        [back addSubview:words];
        panel.contentView = back;
        [g_large close];
        g_large = panel;
        // The search closes first, and gives the keyboard back.
        dispatch_async(dispatch_get_main_queue(), ^{ if (g_large == panel) [panel makeKeyAndOrderFront:nil]; });
    }
}
