// Checks how native/mac/films.m gets the pictures and videos of What's New, without the internet, a window or a player. Its home
// is the folder in CFFIXED_USER_HOME.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include "../../native/mac/shared.h"
uint64_t bloodcast_film_known(const uint8_t *url, size_t len);

static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}

// What GitHub would say, and what it was asked for.
static NSMutableDictionary<NSString *, NSData *> *g_there;
static NSMutableArray<NSString *> *g_asked;
void bloodcast_fetch(NSString *url, NSString *accept, NSUInteger most, void (^done)(NSData *)) {
    (void)accept, (void)most;
    [g_asked addObject:url];
    done(g_there[url]);
}
static NSWindow *g_window;
static NSView *g_words;
NSWindow *bloodcast_palette_window(void) { return g_window; }
NSView *bloodcast_words_view(void) { return g_words; }
CGFloat bloodcast_same_fade(CALayer *mask) { (void)mask; return 50; }
bool bloodcast_from_right(void) { return false; }
static uint64_t g_still;
uint64_t bloodcast_less_motion(void) { return g_still; }
uint64_t blood_ui_gpu_fence(uint64_t window, uint64_t picture) { (void)window, (void)picture; return 0; }
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @""; }

static BOOL known(NSString *url) { return bloodcast_film_known((const uint8_t *)url.UTF8String, strlen(url.UTF8String)) == 1; }
static void lay(NSString *url) {
    const float at[] = {20, 100, 473, 266, 1};
    bloodcast_films((const uint8_t *)url.UTF8String, strlen(url.UTF8String), at, 5);
}
static void away(void) { bloodcast_films(NULL, 0, NULL, 0); }
// The picture that stands in the notes now.
static CALayer *shown(void) {
    for (NSView *v in g_window.contentView.subviews) if (v != g_words) return v.subviews.firstObject.layer;
    return nil;
}

static NSData *a_picture(void) {
    NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:64 pixelsHigh:36 bitsPerSample:8 samplesPerPixel:3 hasAlpha:NO isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    return [r representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}];
}

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        g_there = [NSMutableDictionary dictionary], g_asked = [NSMutableArray array];
        g_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 750, 480) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
        g_words = [[NSView alloc] initWithFrame:g_window.contentView.bounds];
        [g_window.contentView addSubview:g_words];
        NSString *from = @"https://github.com/ChloeVPin/Bloodcast/releases/download/v9.9.9/", *film = [from stringByAppendingString:@"timers.mp4"], *still = [from stringByAppendingString:@"timers.jpg"];
        if (@available(macOS 26.0, *)) check(known(film), @"a video of a release is known, whatever came with the app");
        else check(!known(film), @"before macOS 26 a video stays a link");
        check(!known(@"https://example.com/timers.mp4") && !known([from stringByAppendingString:@"../timers.mp4"]) && !known(still), @"and nothing else is");

        g_still = 1;
        lay(film);
        check([g_asked isEqual:@[still]] && shown() && !shown().contents && shown().backgroundColor, @"without an answer an empty place stands there");
        lay(film);
        check(g_asked.count == 1, @"and it is not asked for again at once");
        away();
        g_there[still] = [@"<html>Not found</html>" dataUsingEncoding:NSUTF8StringEncoding];
        lay(film);
        check(g_asked.count == 2 && !shown().contents, @"what is no picture is not shown");
        away();
        g_there[still] = a_picture();
        lay(film);
        check(g_there[still] && g_asked.count == 3 && [shown().contents isKindOfClass:NSImage.class], @"the picture comes from the release");
        check(![g_asked containsObject:film], @"the video waits for a click with less motion");
        away();
        lay(film);
        check(g_asked.count == 3 && shown().contents, @"the next time it is there without asking");
        away();

        g_still = 0;
        [g_asked removeAllObjects];
        lay(film);
        check([g_asked isEqual:@[film]] && shown().contents, @"the video is asked for by itself, and the picture stays without it");
        away();
        NSURL *kept = [[NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"Bloodcast/news/v9.9.9"];
        check([[NSFileManager.defaultManager contentsOfDirectoryAtPath:kept.path error:nil] isEqual:@[@"timers.jpg"]], @"only what was good is kept");
    }
    return g_failed != 0;
}
