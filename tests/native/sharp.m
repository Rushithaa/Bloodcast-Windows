// The icons of apps have no gray line around them, on a display with small pixels and on one with large ones.
#import <AppKit/AppKit.h>

NSData *bloodcast_sharp_icon(NSImage *icon, size_t side);

static int failed;

static void expect(NSString *what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    failed += !ok;
}

int main(void) {
    @autoreleasepool {
        for (NSString *app in @[@"Notes", @"System Settings", @"Calculator", @"App Store", @"Calendar"]) {
            NSImage *icon = [NSWorkspace.sharedWorkspace iconForFile:[NSString stringWithFormat:@"/System/Applications/%@.app", app]];
            // Rows, tables and large ones, each on both kinds of display.
            for (NSNumber *n in @[@28, @56, @24, @48, @80, @96, @160, @192]) {
                const size_t side = n.unsignedLongValue, mid = side / 2;
                const uint8_t *px = bloodcast_sharp_icon(icon, side).bytes;
                size_t from[4] = {0}, soft = 0, shadow = 0;
                for (int edge = 0; edge < 4; edge++) {
                    for (size_t i = 0; i < mid; i++) {
                        size_t at = edge & 1 ? side - 1 - i : i, a = px[(edge & 2 ? at * side + mid : mid * side + at) * 4 + 3];
                        if (a >= 225) { from[edge] = i; break; }
                        // More than its shadow, which is darkest in macOS 15, and not whole.
                        soft += a > 100;
                        shadow = MAX(shadow, a);
                    }
                }
                bool even = from[0] && from[0] == from[1] && from[1] == from[2] && from[2] == from[3];
                expect([NSString stringWithFormat:@"%@ at %zu: %zu, %zu, %zu and %zu from the edges, %zu half pixels, shadow %zu", app, side, from[0], from[1], from[2], from[3], soft, shadow], even && !soft);
            }
        }
    }
    return failed != 0;
}
