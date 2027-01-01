// The icons of apps and files, made by macOS on other threads. Part of bloodcast_mac.m.
#include <malloc/malloc.h>

// The icon of the app or file at `path`. A page of System Settings may have only a blank one there and name another, which macOS
// draws: Battery does in macOS 27.
static NSImage *icon_at(NSString *path) {
    NSWorkspace *w = NSWorkspace.sharedWorkspace;
    if ([path hasSuffix:@"/PowerPreferences.appex"] && ![NSBundle bundleWithPath:path].infoDictionary[@"CFBundleIcons"]) {
        UTType *battery = [UTType typeWithIdentifier:@"com.apple.graphic-icon.battery"];
        if (battery) return [w iconForContentType:battery];
    }
    return [w iconForFile:path];
}

// Where the icon of the app or file `name` is taken from. An empty name stands for Bloodcast itself.
static NSString *icon_path(NSString *name) {
    NSString *path = name.length ? name.stringByResolvingSymlinksInPath : NSBundle.mainBundle.bundlePath;
    // Another macOS can keep a pane's icon elsewhere. The app it opens in will do.
    bool gone = [path.pathExtension isEqualToString:@"appex"] && ![NSFileManager.defaultManager fileExistsAtPath:path];
    return gone ? @"/System/Applications/System Settings.app" : path;
}

// The icon of the app or file at `path` as premultiplied sRGB RGBA, `side` pixels wide, made on another thread and handed to
// `done` there, with how long that took once it was its turn. macOS can take a minute over an icon when its icon service does not answer, and the palette must open all the
// same. Two are made at a time: with four, the threads kept a megabyte for themselves.
static void make_file_icon(NSString *path, size_t side, void (^done)(NSData *, uint64_t)) {
    static NSOperationQueue *q;
    if (!q) {
        q = [NSOperationQueue new];
        q.qualityOfService = NSQualityOfServiceUserInteractive;
        q.maxConcurrentOperationCount = 2;
    }
    [q addOperationWithBlock:^{ @autoreleasepool {
        const uint64_t from = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        NSData *px = bloodcast_sharp_icon(icon_at(icon_path(path)), side);
        done(px, clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - from);
    } }];
}

// The same as an image for the settings window, once it is there.
void bloodcast_file_icon(NSString *path, CGFloat pt, CGFloat scale, void (^done)(NSImage *)) {
    static NSCache *made;
    if (!made) made = [NSCache new];
    NSString *key = [NSString stringWithFormat:@"%u %.0f %.1f %@", bloodcast_icon_turn(), pt, scale, path];
    NSImage *kept = [made objectForKey:key];
    if (kept) { done(kept); return; }
    size_t side = (size_t)lround(pt * scale);
    make_file_icon(path, side, ^(NSData *px, uint64_t took) {
        (void)took;
        CGContextRef c = bitmap((uint8_t *)px.bytes, side);
        CGImageRef i = c ? CGBitmapContextCreateImage(c) : NULL;
        CGContextRelease(c);
        if (!i) return;
        NSImage *image = [[NSImage alloc] initWithCGImage:i size:NSMakeSize(pt, pt)];
        CGImageRelease(i);
        dispatch_async(dispatch_get_main_queue(), ^{ [made setObject:image forKey:key]; done(image); });
    });
}

// An icon for the palette, from when it is asked for until it is fetched.
@interface BloodcastMaking : NSObject {
@public
    dispatch_semaphore_t ready;
    NSData *px;
    bool done, taken;
}
@end
@implementation BloodcastMaking
@end
static NSMutableDictionary<NSString *, BloodcastMaking *> *g_making;
// macOS is slow with icons now, so nobody waits for one.
static bool g_icons_slow;

static NSString *making_key(NSString *path, size_t side) { return [NSString stringWithFormat:@"%u %zu %@", bloodcast_icon_turn(), side, path]; }

// Has the icon made, unless it is already.
static BloodcastMaking *begin_icon(NSString *path, size_t side) {
    if (!g_making) g_making = [NSMutableDictionary dictionary];
    NSString *key = making_key(path, side);
    if (g_making[key]) return g_making[key];
    // Those that scrolled away before they were done are nobody's any more.
    if (g_making.count > 100) for (NSString *k in g_making.allKeys) if (g_making[k]->done) [g_making removeObjectForKey:k];
    BloodcastMaking *m = g_making[key] = [BloodcastMaking new];
    m->ready = dispatch_semaphore_create(0);
    make_file_icon(path, side, ^(NSData *d, uint64_t took) {
        m->px = d;
        dispatch_semaphore_signal(m->ready);
        dispatch_async(dispatch_get_main_queue(), ^{
            m->done = true;
            g_icons_slow = took > 40 * NSEC_PER_MSEC;
            if (!m->taken) bloodcast_wake_loop();
        });
    });
    return m;
}

// The pixels of a file's icon for the palette, or nil while they are being made: the loop is woken when they are there. They
// nearly always are within a few milliseconds, so it waits for them for up to `wait` ms, but not while macOS is being slow.
static NSData *file_icon(NSString *path, size_t side, uint64_t wait) {
    BloodcastMaking *m = begin_icon(path, side);
    if (g_icons_slow) wait = 0;
    if (dispatch_semaphore_wait(m->ready, wait ? dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait * NSEC_PER_MSEC)) : DISPATCH_TIME_NOW) != 0) {
        if (wait) g_icons_slow = true;
        return nil;
    }
    m->taken = true;
    [g_making removeObjectForKey:making_key(path, side)];
    NSData *px = m->px;
    // What tells the loop holds on to `m` until its turn comes.
    m->px = nil;
    return px;
}

// The palette is gone, and with it the rows that were waiting. Lets go of the icons that nobody fetched, and of those that are
// still being made, and gives macOS back what making the others took.
void bloodcast_forget_icons(void) {
    for (BloodcastMaking *m in g_making.allValues) m->taken = true;
    [g_making removeAllObjects];
    malloc_zone_pressure_relief(NULL, 0);
}
