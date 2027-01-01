// Checks that Bloodcast is always the app in front again after the menus of another one were searched, also when that one is gone
// before its menus could be read. The app and the palette are made up, and nothing comes to the front.
#import "../../native/mac/shared.h"
#import <ApplicationServices/ApplicationServices.h>
#include <objc/runtime.h>
#include "stand_ins.inc"

uint64_t bloodcast_menus_read(void);
void bloodcast_menus_drop(void);
bool bloodcast_make_way(pid_t pid);

#define CHECK(ok, what) do { if (!(ok)) { printf("menusearch: %s (line %d)\n", what, __LINE__); exit(1); } } while (0)

static pid_t g_target;
static bool g_allowed = true, g_visible = true, g_there = true, g_key = true, g_wrong;
static int g_taken;
int64_t bloodcast_target(void) { return g_target; }
uint64_t bloodcast_can_paste(void) { return g_allowed; }
static int g_told;
void bloodcast_tell(const uint8_t *text, size_t len) { (void)text, (void)len, g_told++; }

// The menus of an app that is asked by its number: each item is one, too, with a title and what is in it.
enum { APP = 99999001, BAR, FILE_MENU, INSIDE, FIRST, SECOND, ITEMS };
static NSString *g_titles[ITEMS - APP];
static pid_t g_pressed, g_chosen, g_off;
static pid_t number_of(AXUIElementRef e) { pid_t n = 0; AXUIElementGetPid(e, &n); return n; }
static bool is_made_up(pid_t n) { return n >= APP && n < ITEMS; }
static id item_at(pid_t n) { return CFBridgingRelease(AXUIElementCreateApplication(n)); }
static NSArray *inside(pid_t n) {
    return n == BAR ? @[item_at(APP), item_at(APP), item_at(FILE_MENU)] : n == FILE_MENU ? @[item_at(INSIDE)] : n == INSIDE ? @[item_at(FIRST), item_at(SECOND)] : @[];
}
AXError AXUIElementPerformAction(AXUIElementRef e, CFStringRef name) { (void)name; g_pressed = number_of(e); return kAXErrorSuccess; }
AXError AXUIElementCopyMultipleAttributeValues(AXUIElementRef e, CFArrayRef names, AXCopyMultipleAttributeOptions how, CFArrayRef *values) {
    (void)how;
    const pid_t n = number_of(e);
    if (!is_made_up(n)) { *values = NULL; return kAXErrorCannotComplete; }
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *name in (__bridge NSArray *)names)
        [out addObject:[name isEqualToString:(__bridge id)kAXTitleAttribute] ? g_titles[n - APP] ?: @"" : [name isEqualToString:(__bridge id)kAXEnabledAttribute] ? @(n != g_off) : [name isEqualToString:(__bridge id)kAXChildrenAttribute] ? inside(n) : NSNull.null];
    *values = CFBridgingRetain(out);
    return kAXErrorSuccess;
}
AXError AXUIElementCopyAttributeValue(AXUIElementRef e, CFStringRef name, CFTypeRef *value) {
    if (!e || CFGetTypeID(e) != AXUIElementGetTypeID()) abort();
    if (is_made_up(number_of(e))) {
        id found = CFEqual(name, kAXMenuBarAttribute) ? item_at(BAR) : CFEqual(name, kAXChildrenAttribute) ? inside(number_of(e)) : CFEqual(name, kAXEnabledAttribute) ? @(number_of(e) != g_off) : nil;
        *value = found ? CFBridgingRetain(found) : NULL;
        return found ? kAXErrorSuccess : kAXErrorNoValue;
    }
    if (g_wrong && CFEqual(name, kAXMenuBarAttribute)) { *value = CFRetain(CFSTR("not an element")); return kAXErrorSuccess; }
    (void)name;
    *value = NULL;
    return kAXErrorCannotComplete;
}

@interface Palette : NSPanel
@end
@implementation Palette
- (BOOL)isVisible { return g_visible; }
- (BOOL)isKeyWindow { return g_key; }
- (void)makeKeyAndOrderFront:(id)sender { (void)sender; g_taken++; g_key = g_key || self.styleMask & NSWindowStyleMaskNonactivatingPanel; }
@end
#include "../../native/mac/menusearch.m"

// It never comes to the front, as one that is busy.
static id made_up(id self, SEL name, pid_t pid) { (void)self, (void)name, (void)pid; return g_there ? NSRunningApplication.currentApplication : nil; }
static void pass(double seconds) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }
// What is pressed when "Close Tab" was chosen, which was the item `g_chosen` then.
static pid_t pressed(NSString *first, NSString *second) {
    g_titles[FILE_MENU - APP] = @"File", g_titles[FIRST - APP] = first, g_titles[SECOND - APP] = second;
    g_pressed = 0, g_told = 0;
    press(item_at(g_chosen), @[@"File", @"Close Tab"], APP, NSData.data, 0);
    for (int i = 0; i < 100 && !g_pressed && !g_told; i++) pass(0.01);
    return g_pressed;
}
static bool ours(void) { return bloodcast_menus_lent() == 0 && !(g_palette.styleMask & NSWindowStyleMaskNonactivatingPanel); }

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        hide_windows();
        class_replaceMethod(NSApplication.class, NSSelectorFromString(@"yieldActivationToApplication:"), (IMP)nothing, "v@:@");
        class_replaceMethod(object_getClass(NSRunningApplication.class), @selector(runningApplicationWithProcessIdentifier:), (IMP)made_up, "@@:i");
        g_palette = [[Palette alloc] initWithContentRect:NSMakeRect(-20000, -20000, 100, 100) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];

        bloodcast_hold_keys();
        pass(0.05);
        CHECK(ours() && g_taken == 0, "took the keyboard that it had");
        g_key = false;
        bloodcast_hold_keys();
        pass(0.05);
        CHECK(g_key, "no keyboard where macOS keeps Bloodcast from the front");
        bloodcast_hold_keys();
        CHECK(ours(), "never tries to come to the front again");

        g_target = 99999997;
        CHECK(bloodcast_menus_read() == 1 && bloodcast_menus_lent() == 1, "the app was not asked to the front");
        bloodcast_menus_drop();
        pass(0.3);
        CHECK(ours(), "not in front after the view was closed");

        // Asked again while the two change places, and by then the app is gone, there is none, or macOS says no.
        for (int why = 0; why < 4; why++) {
            CHECK(bloodcast_menus_read() == 1 && bloodcast_menus_lent() == 1, "the app was not asked to the front");
            pass(0.02);
            g_there = why != 0, g_target = why == 1 ? 0 : 99999997, g_allowed = why != 2, g_visible = why != 3;
            bloodcast_menus_read();
            pass(0.3);
            CHECK(ours(), "never in front again");
            g_there = g_allowed = g_visible = true, g_target = 99999997;
        }

        // It never comes to the front.
        CHECK(bloodcast_menus_read() == 1, "the app was not asked to the front");
        for (int i = 0; i < 100 && !ours(); i++) pass(0.1);
        CHECK(ours(), "still waiting for an app that does not come");
        bloodcast_menus_drop();

        g_wrong = true;
        CHECK(bloodcast_menus_read() == 1, "the app with a wrong menu bar was not asked");
        for (int i = 0; i < 100 && !ours(); i++) pass(0.1);
        CHECK(ours(), "not in front after a wrong menu bar");
        bloodcast_menus_drop();
        g_wrong = false;

        g_chosen = FIRST;
        CHECK(pressed(@"Close Tab", @"Close Window") == FIRST && !g_told, "the item that was chosen was not pressed");
        CHECK(pressed(@"Close Window", @"Close Tab") == SECOND && !g_told, "pressed what stands in its place by now");
        CHECK(pressed(@"Close Window", @"Close All") == 0 && g_told == 1, "pressed another item when the chosen one is gone");
        g_chosen = g_off = SECOND;
        CHECK(pressed(@"Close Tab", @"Close Tab") == 0 && g_told == 1, "pressed another item of the same name when the chosen one is off");
        CHECK(pressed(@"Close Tab", @"Close Window") == FIRST && !g_told, "did not find the chosen item when one that is off has its place");
    }
    puts("menusearch ok");
}
