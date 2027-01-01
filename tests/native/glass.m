// Checks native/mac/glass.m on a stand-in for the search, in a window that never comes on the screen.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include "../../native/mac/shared.h"

uint64_t bloodcast_glass_sync(float scrim_alpha, float fade_h, const float *edge, size_t edges, const float *rects, size_t count);
static bool g_right, g_contrast;
bool bloodcast_from_right(void) { return g_right; }
uint64_t bloodcast_less_motion(void) { return 0; }
uint64_t bloodcast_more_contrast(void) { return g_contrast; }
float bloodcast_solid(void) { return 0.5f; }

// Blood's view, by the name that glass.m looks for.
@interface UiMetalView : NSView
@end
@implementation UiMetalView
@end

static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}

// What macOS is told anew. Each of these makes it draw the window again.
static NSCountedSet *g_told;
static void count(Class c, NSString *name) {
    SEL s = NSSelectorFromString(name);
    Method m = class_getInstanceMethod(c, s);
    if (!m) return;
    const IMP was = method_getImplementation(m);
    const char kind = method_getTypeEncoding(m)[0];
    char arg[16];
    method_getArgumentType(m, 2, arg, sizeof arg);
    (void)kind;
    IMP now = arg[0] == '{' ? imp_implementationWithBlock(^(id me, CGRect r) { [g_told addObject:name]; ((void (*)(id, SEL, CGRect))was)(me, s, r); })
        : arg[0] == 'd' ? imp_implementationWithBlock(^(id me, double v) { [g_told addObject:name]; ((void (*)(id, SEL, double))was)(me, s, v); })
        : imp_implementationWithBlock(^(id me, void *v) { [g_told addObject:name]; ((void (*)(id, SEL, void *))was)(me, s, v); });
    if (!class_addMethod(c, s, now, method_getTypeEncoding(m))) method_setImplementation(m, now);
}

static NSPanel *g_panel;
// The search as Blood makes it: its glass, and the view that it draws in. Returns what holds both.
static NSView *open_search(void) {
    g_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 760, 500) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    NSView *root = g_panel.contentView, *glass = [[NSClassFromString(@"NSGlassEffectView") alloc] initWithFrame:root.bounds], *metal = [[UiMetalView alloc] initWithFrame:root.bounds];
    [glass setValue:@1 forKey:@"style"];
    metal.wantsLayer = root.wantsLayer = YES;
    if (glass) [root addSubview:glass];
    [root addSubview:metal];
    return root;
}
static void settle(void) { [CATransaction flush]; [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]]; }
// A bar of 56 points, `tall` so far, with a list of `w` by `h` that hangs from it and `bubbles` beside it.
static uint64_t lay(float tall, float w, float h, int bubbles, float melted) {
    float edge[15 + 12] = { 56, 0, 0, 760, 12, tall, 28, w, h, 28, w > 0 ? 20 : 0, 1, 1, 760 - bubbles * 64, 26 * melted };
    for (int i = 0; i < bubbles; i++) edge[15 + 2 * i] = 760 - (bubbles - i) * 64 + 8 - 64 * melted, edge[16 + 2 * i] = 56 + 64 * melted;
    return bloodcast_glass_sync(1, 0, edge, 15 + 2 * bubbles, NULL, 0);
}
static NSArray<NSView *> *glasses(NSView *in) {
    NSMutableArray *all = [NSMutableArray array];
    for (NSView *v in in.subviews) {
        if ([v isKindOfClass:NSClassFromString(@"NSGlassEffectView")]) [all addObject:v];
        else [all addObjectsFromArray:glasses(v)];
    }
    return all;
}
static bool is_whole(CGFloat n) { return fabs(n - round(n)) < 0.001; }

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSView *root = open_search();
        if (!NSClassFromString(@"NSGlassEffectView")) {
            check(!lay(56, 0, 0, 3, 0) && root.subviews.count == 1, @"before macOS 26 the search is told to paint its own ground");
            check(g_panel.frame.size.height == 56, @"and a bar is as low as its window");
            lay(500, 0, 0, 0, 0);
            check(g_panel.frame.size.height == 500, @"which grows with it");
            return g_failed;
        }
        g_told = [NSCountedSet set];
        count(CAShapeLayer.class, @"setPath:");
        count(CALayer.class, @"setMask:");
        count(CALayer.class, @"setContents:");
        count(CAGradientLayer.class, @"setColors:");
        for (NSString *s in @[@"setStyle:", @"setCornerRadius:", @"setNeedsLayout:", @"setFrame:", @"setAppearance:", @"setTintColor:"]) count(NSClassFromString(@"NSGlassEffectView"), s);

        const struct { NSString *name; float tall, w, h; int bubbles; } still[] = {
            { @"the whole window", 500, 0, 0, 0 }, { @"a bar", 56, 0, 0, 0 }, { @"a bar with its list", 56, 180, 270, 0 }, { @"a bar with bubbles", 56, 0, 0, 3 },
        };
        for (size_t i = 0; i < sizeof still / sizeof *still; i++) {
            for (int k = 0; k < 3; k++) { lay(still[i].tall, still[i].w, still[i].h, still[i].bubbles, 0); settle(); }
            [g_told removeAllObjects];
            for (int k = 0; k < 10; k++) lay(still[i].tall, still[i].w, still[i].h, still[i].bubbles, 0);
            NSMutableArray *told = [NSMutableArray array];
            for (NSString *s in g_told) [told addObject:[NSString stringWithFormat:@"%@ %lu", s, [g_told countForObject:s]]];
            check(!g_told.count, [NSString stringWithFormat:@"%@ that stays as it is tells macOS nothing new%@%@", still[i].name, told.count ? @": " : @"", [told componentsJoinedByString:@", "]]);
        }

        for (int right = 0; right < 2; right++) {
            g_right = right;
            bool whole = true, inside = true;
            for (int k = 0; k <= 40; k++) {
                const float at = k / 40.0f;
                if (k < 20) lay(56, 56 + 131.7f * at, 56 + 211.3f * at, 0, 0); else lay(56 + 443.7f * (at - 0.5f), 0, 0, 3, at);
                for (NSView *v in glasses(root)) {
                    const NSRect r = v.frame;
                    whole &= is_whole(r.size.width) && is_whole(r.size.height) && is_whole(r.origin.x) && is_whole(r.origin.y);
                    inside &= NSMinX(r) >= 0 && NSMaxX(r) <= 760;
                }
            }
            check(whole && glasses(root).count == 5, [NSString stringWithFormat:@"while it moves its glass has whole pixels, or the light along its edge blinks%s", right ? ", from right to left too" : ""]);
            check(inside, @"and none of it leaves the window");
        }
        g_right = false;

        NSPanel *old = g_panel;
        old.contentView = [NSView new];
        root = open_search();
        lay(56, 0, 0, 3, 0);
        settle();
        check(glasses(root).count == 5, @"in another window the bubbles come along");

        // The round button on the dark panel: x, y, width, height, radius and how much of it shows.
        const float button[] = { 700, 14, 28, 28, 14, 1 }, edge[] = { 56, 0, 0, 760, 12, 500, 28, 0, 0, 28, 0, 1, 1, 760, 0 };
        for (int more = 1; more >= 0; more--) {
            g_contrast = more;
            for (int k = 0; k < 3; k++) { bloodcast_glass_sync(1, 0, edge, 15, button, 6); settle(); }
            NSView *round = nil;
            for (NSView *v in glasses(root)) if (!v.hidden && v.frame.size.width == 28) round = v;
            [g_told removeAllObjects];
            for (int k = 0; k < 10; k++) bloodcast_glass_sync(1, 0, edge, 15, button, 6);
            NSColor *tint = [round valueForKey:@"tintColor"];
            // Who asked macOS for less transparency gets it always.
            const bool lifted = more || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
            check(round && (tint != nil) == lifted && !g_told.count, more ? @"with more contrast a button is lighter than the dark panel, told once" : @"and without it is plain glass again");
        }
    }
    return g_failed;
}
