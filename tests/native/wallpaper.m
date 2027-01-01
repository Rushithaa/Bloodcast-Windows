// Copies pictures on their way to the desktop into a folder of its own. The desktop itself is left as it is: only what is refused goes
// through the whole of it.
#import "../../native/mac/shared.h"
#include "../../native/wallpaper.h"
#import <objc/runtime.h>
#include "stand_ins.inc"

uint64_t bloodcast_wallpaper(const uint8_t *name, size_t len, const uint8_t *folder, size_t folder_len);
void bloodcast_show_large(const uint8_t *bytes, size_t len);
NSFont *bloodcast_font(CGFloat pt, int role) { (void)role; return [NSFont systemFontOfSize:pt weight:NSFontWeightMedium]; }

static int g_failed, g_set;
static void check(bool ok, const char *what) { if (!ok) { printf("FAIL  %s\n", what); g_failed = 1; } }

// What macOS would be asked, and never is here.
static BOOL set_desktop(id self, SEL how, NSURL *url, NSScreen *on, NSDictionary *more, NSError **why) {
    (void)self, (void)how, (void)on, (void)more, (void)why;
    g_set++;
    return [NSFileManager.defaultManager fileExistsAtPath:url.path];
}

static uint64_t set(NSString *name, NSString *folder) {
    NSData *a = [name dataUsingEncoding:NSUTF8StringEncoding], *b = [folder dataUsingEncoding:NSUTF8StringEncoding];
    return bloodcast_wallpaper(a.bytes, a.length, b.bytes, b.length);
}

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        hide_windows();
        class_replaceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(setDesktopImageURL:forScreen:options:error:), (IMP)set_desktop, "B@:@@@^@");
        NSFileManager *fs = NSFileManager.defaultManager;
        NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString], *kept = [root stringByAppendingPathComponent:@"kept"], *to = [root stringByAppendingPathComponent:@"wallpapers"];
        [fs createDirectoryAtPath:kept withIntermediateDirectories:YES attributes:nil error:nil];
        NSBitmapImageRep *dots = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:40 pixelsHigh:20 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        NSData *png = [dots representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        [png writeToFile:[kept stringByAppendingPathComponent:@"a.PNG"] atomically:YES];
        [@"no picture" writeToFile:[kept stringByAppendingPathComponent:@"b.png"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        [png writeToFile:[root stringByAppendingPathComponent:@"private.png"] atomically:YES];
        symlink([root stringByAppendingPathComponent:@"private.png"].fileSystemRepresentation, [kept stringByAppendingPathComponent:@"link.png"].fileSystemRepresentation);
        for (NSString *bad in @[@"b.png", @"link.png", @"../private.png", @"gone.png", @"", @"a", @"a.PNG/"]) check(!set([NSString stringWithFormat:@"%@\n%@", kept, bad], to), [[@"what is no picture of its own was taken: " stringByAppendingString:bad] UTF8String]);
        check(!set(@"", to) && !set(@"a.PNG", to), "a name without a folder was taken");
        check(!g_set && [fs contentsOfDirectoryAtPath:to error:nil].count == 0, "something that was refused went on, or stayed");
        // The desktop would read it anew after each start.
        [huge_picture(8000, 8000) writeToFile:[kept stringByAppendingPathComponent:@"huge.png"] atomically:YES];
        check(set([kept stringByAppendingString:@"\nhuge.png"], to) == WALLPAPER_TOO_LARGE && !g_set, "a picture that is larger than the memory became the background");
        check(set([kept stringByAppendingString:@"\ngone.png"], to) == WALLPAPER_MISSING, "a picture that is not there is told from one that is too large");
        NSString *name = [kept stringByAppendingString:@"\na.PNG"];
        for (int i = 0; i < 12; i++) check(set(name, to), "a picture was refused");
        NSArray *all = [fs contentsOfDirectoryAtPath:to error:nil];
        check(g_set == 12 * (int)NSScreen.screens.count && all.count == WALLPAPERS_KEPT, "not every display has it, or too many copies stay");
        check([[NSData dataWithContentsOfFile:[to stringByAppendingPathComponent:all[0]]] isEqual:png] && [all[0] hasSuffix:@".png"], "the copy is another one");
        // Where the copies go must not be a way to somewhere else.
        [fs removeItemAtPath:to error:nil];
        symlink(kept.fileSystemRepresentation, to.fileSystemRepresentation);
        check(set(name, to) == WALLPAPER_UNWRITTEN, "a copy went where a link leads, and is told as not written");

        // A text gets a window that has room for it, and any text ends.
        NSString *long_one = [@"" stringByPaddingToLength:9000 withString:@"Wort " startingAtIndex:0];
        for (NSString *text in @[@"4711", @"Two\nlines of it", long_one, [@"" stringByPaddingToLength:300 withString:@"x" startingAtIndex:0], @"漢字 🎉", @"  \n "]) {
            NSData *bytes = [text dataUsingEncoding:NSUTF8StringEncoding];
            NSUInteger before = NSApp.windows.count;
            bloodcast_show_large(bytes.bytes, bytes.length);
            NSPanel *panel = nil;
            for (NSWindow *w in NSApp.windows) if ([w isKindOfClass:NSClassFromString(@"BloodcastLarge")]) panel = (NSPanel *)w;
            bool empty = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length == 0;
            if (empty) { check(NSApp.windows.count <= before, "nothing was shown large"); continue; }
            check(panel && NSContainsRect(NSScreen.mainScreen.frame, panel.frame) && panel.frame.size.width > 100, "a large text is not on the display");
            [panel close];
        }
        [fs removeItemAtPath:root error:nil];
    }
    if (!g_failed) puts("wallpaper ok");
    return g_failed;
}
