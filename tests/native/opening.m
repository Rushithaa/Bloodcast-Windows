// Checks that the opening is made, ends, and leaves the search as it was. It is drawn, but on no screen.
#include "../../native/mac/opening.m"
#include <objc/runtime.h>
#include "stand_ins.inc"

uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink, const uint8_t *name, size_t name_len, uint8_t *out, size_t cap) {
    (void)kind, (void)wait, (void)pt, (void)ink, (void)name, (void)name_len;
    const size_t side = (size_t)lroundf(box * scale);
    if (side * side * 4 > cap) return 0;
    memset(out, 255, side * side * 4);
    return side;
}

const char *bloodcast_language(uint32_t *turn) { *turn = 1; return "en"; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
static void wait_for(double seconds) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }

static const char k_said[] = "name\tBloodcast\nhint\tSearch\nask\tparty\nlist\tEmoji\t\nemoji\t🎉 🥳\nask\tcalc\nlist\tApps\t\nrow\t0\t22\t0\tCalculator\tOpen\t/Calculator.app\nrow\t1\t16\t255\tA name that is far too long for the room that there is beside the word at its end, so it is cut\tOpen\tsearch\n";
static int g_pictures;
// Plays it from `from` on, or from its last moment when that is 0, with a key pressed then or not.
static uint64_t play(const char *said, float from, bool key) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_opening) return;
        g_opening->o->t = from > 0 ? from : g_opening->o->ends - 0.03f;
        if (key) [NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@" " charactersIgnoringModifiers:@" " isARepeat:NO keyCode:49] atStart:NO];
    });
    const uint64_t result = bloodcast_opening(0, 0, 0, (const uint8_t *)said, strlen(said));
    wait_for(0.01);
    return result;
}
static id (*g_next)(id, SEL);
static id counted(id self, SEL name) { g_pictures++; return g_next(self, name); }
static id no_picture(id self, SEL name) { (void)self, (void)name; return nil; }

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        hide_windows();
        class_replaceMethod(object_getClass(NSCursor.class), @selector(setHiddenUntilMouseMoves:), (IMP)nothing, "v@:B");
        expect("without the search there is none", !play(k_said, 0, false) && !g_opening);
        NSWindow *w = g_palette = [[NSWindow alloc] initWithContentRect:NSMakeRect(300, 300, 760, 500) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
        w.releasedWhenClosed = NO, w.level = NSFloatingWindowLevel;
        expect("nor without its words", !play("name\tBloodcast\n", 0, false) && !g_opening);
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) { puts("ok   and no Metal here, so the rest is not looked at"); return failed != 0; }
        Method next = class_getInstanceMethod(CAMetalLayer.class, @selector(nextDrawable));
        g_next = (id (*)(id, SEL))method_setImplementation(next, (IMP)counted);
        expect("it is drawn to its end", play(k_said, 0, false) == 1 && g_opening && g_pictures > 0);
        expect("there is only one at a time", !play(k_said, 0, false) && g_opening);
        __weak BloodcastOpening *was = g_opening;
        __weak NSWindow *stage = g_opening->stage;
        @autoreleasepool { bloodcast_opening_leaves(); }
        expect("the search comes over it", !g_opening && w.level > NSPopUpMenuWindowLevel);
        // The setup begins while it fades.
        bloodcast_palette_plain(1);
        expect("and stays over it while that fades", w.level > NSPopUpMenuWindowLevel);
        wait_for(0.9);
        BloodcastOpening *rest = was;
        expect("and is a window like any other after it", w.level == NSNormalWindowLevel && !stage && (!rest || !rest->o));
        bloodcast_palette_plain(0);
        expect("until the setup is over", w.level == NSFloatingWindowLevel);
        @autoreleasepool { expect("a key before there is a search ends it at once", play(k_said, 1, true) == 2); bloodcast_opening_leaves(); }
        wait_for(0.7);
        @autoreleasepool { expect("later the search still opens, but what was to come is left out", play(k_said, ASKS, true) == 1 && g_opening->o->list_count == 0); bloodcast_opening_leaves(); }
        wait_for(0.7);
        method_setImplementation(next, (IMP)no_picture);
        @autoreleasepool { expect("where nobody can see it, it ends", play(k_said, 1, false) == 2); bloodcast_opening_leaves(); }
    }
    return failed != 0;
}
