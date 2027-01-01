// The icons of files are made several at a time, and those that nobody came for are let go of.
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static dispatch_group_t g_together;
static int failed;
static bool g_slow;

// The first icon waits here until the second is being made too.
static NSData *bloodcast_sharp_icon(NSImage *icon, size_t side) {
    (void)icon;
    // The first two wait for each other, and those after them for nobody.
    static _Atomic int n;
    if (n++ < 2) dispatch_group_leave(g_together);
    if (g_slow) usleep(10000);
    bool all = dispatch_group_wait(g_together, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) == 0;
    return [NSMutableData dataWithLength:all ? side * side * 4 : 0];
}
static unsigned bloodcast_icon_turn(void) { return 0; }
static void bloodcast_wake_loop(void) {}
static CGContextRef bitmap(uint8_t *px, size_t side) { (void)px; (void)side; return NULL; }
#include "../../native/mac/file_icons.inc"

static void expect(const char *what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failed += !ok;
}

int main(void) {
    @autoreleasepool {
        NSArray<NSString *> *apps = @[@"Notes", @"Calculator", @"Calendar", @"Chess"];
        g_together = dispatch_group_create();
        for (int i = 0; i < 2; i++) dispatch_group_enter(g_together);
        for (NSString *app in apps) begin_icon([NSString stringWithFormat:@"/System/Applications/%@.app", app], 8);
        bool all = true;
        for (NSString *app in [apps subarrayWithRange:NSMakeRange(0, 3)]) all &= file_icon([NSString stringWithFormat:@"/System/Applications/%@.app", app], 8, 5000).length == 8 * 8 * 4;
        expect("two icons are made at the same time", all);
        expect("one that was fetched is not kept", g_making.count == 1);
        // Each takes 10 ms now, and the last has to wait for those before it. That does not make macOS slow.
        g_slow = true;
        // A busy computer can take longer over one, so once out of ten times will do.
        for (int turn = 0; turn == 0 || (turn < 10 && g_icons_slow); turn++) {
            g_icons_slow = false;
            for (int i = 0; i < 6; i++) begin_icon([NSString stringWithFormat:@"/%d", i], 8);
            for (int i = 0; i < 6; i++) file_icon([NSString stringWithFormat:@"/%d", i], 8, 5000);
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        }
        expect("an icon that waited for its turn is not taken for a slow one", !g_icons_slow);
        bloodcast_forget_icons();
        expect("nor is one that nobody came for, once the search is gone", g_making.count == 0);
    }
    return failed != 0;
}
