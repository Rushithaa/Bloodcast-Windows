// Checks that the guide to a permission comes, follows the steps and goes again, whatever becomes of System Settings. Its windows,
// its page and the clicks are made up, and nothing comes on the screen.
#import "../../native/mac/allow.h"
#include <libproc.h>
#include <objc/runtime.h>
#include "stand_ins.inc"

void bloodcast_step_aside(void);
uint64_t bloodcast_ask_paste(void);

static uint64_t g_rights, g_login, g_denied;
static bool g_by_hand;
static int g_wants;
static NSWindow *g_settings;
uint64_t bloodcast_paste_rights(void) { return g_rights; }
bool bloodcast_added_by_hand(void) { return g_by_hand; }
void bloodcast_wants_paste(void) { g_wants++; }
uint64_t bloodcast_login_item(void) { return g_login; }
uint64_t bloodcast_clipboard_denied(void) { return g_denied; }
uint64_t bloodcast_less_motion(void) { return 0; }
uint64_t bloodcast_more_contrast(void) { return 0; }
bool bloodcast_from_right(void) { return false; }
const char *bloodcast_language(uint32_t *turn) { *turn = 1; return "en"; }
const char *bloodcast_translated(const char *english, size_t *len) { *len = strlen(english); return english; }
NSColor *bloodcast_on_accent(void) { return NSColor.whiteColor; }
NSView *bloodcast_window_glass(void) { return [[NSView alloc] initWithFrame:NSMakeRect(0, 0, ALLOW_WIDE, ALLOW_HIGH)]; }
NSView *bloodcast_panel_in(NSView *v) { return v; }
void bloodcast_liquid_push(NSWindow *w, float by) { (void)w, (void)by; }
NSWindow *bloodcast_settings_window(void) { return g_settings; }

// System Settings: whether it runs, and its windows from the front to the back, as their number, layer and box.
enum { THEIRS = 90000001, QUESTION = 90000002 };
@interface MadeUpApp : NSObject
@property(nonatomic) pid_t processIdentifier;
@end
@implementation MadeUpApp
@end
static MadeUpApp *g_app;
static NSArray<NSArray<NSNumber *> *> *g_windows;
static NSMutableArray<NSString *> *g_opened;
static id apps(id self, SEL name, NSString *identifier) { (void)self, (void)name, (void)identifier; return g_app ? @[g_app] : @[]; }
static BOOL opens(id self, SEL name, NSURL *url) { (void)self, (void)name; [g_opened addObject:url.absoluteString]; return YES; }
int proc_pidpath(int pid, void *path, uint32_t size) { return pid == QUESTION ? (int)strlcpy(path, "/System/Library/Frameworks/LocalAuthentication.framework/Support/coreautha.bundle/coreautha", size) : 0; }
static NSDictionary *described(NSArray<NSNumber *> *w) {
    const double top = NSMaxY(NSScreen.screens.firstObject.frame);
    return @{(__bridge NSString *)kCGWindowOwnerPID: w[0], (__bridge NSString *)kCGWindowNumber: w[1], (__bridge NSString *)kCGWindowLayer: w[2],
             (__bridge NSString *)kCGWindowBounds: CFBridgingRelease(CGRectCreateDictionaryRepresentation(CGRectMake(w[3].doubleValue, top - w[4].doubleValue - w[6].doubleValue, w[5].doubleValue, w[6].doubleValue)))};
}
CFArrayRef CGWindowListCopyWindowInfo(CGWindowListOption option, CGWindowID above) {
    (void)option, (void)above;
    NSMutableArray *all = [NSMutableArray array];
    for (NSArray *w in g_windows) [all addObject:described(w)];
    return CFBridgingRetain(all);
}
CFArrayRef CGWindowListCreateDescriptionFromArray(CFArrayRef want) {
    const unsigned n = (unsigned)(uintptr_t)CFArrayGetValueAtIndex(want, 0);
    for (NSArray<NSNumber *> *w in g_windows) if (w[1].unsignedIntValue == n) return CFBridgingRetain(@[described(w)]);
    return CFBridgingRetain(@[]);
}

// The bubble, which only takes itself for visible, and the clicks that it listens to.
static __weak NSWindow *g_bubble;
static bool g_shown;
static void (^g_click)(NSEvent *);
static void shows(NSWindow *self, SEL name, NSInteger how, NSInteger other) { (void)name, (void)how, (void)other; g_bubble = self, g_shown = true; }
static void leaves(NSWindow *self, SEL name, id sender) { (void)name, (void)sender; if (self == g_bubble) g_shown = false; }
static BOOL visible(NSWindow *self, SEL name) { (void)name; return self == g_bubble && g_shown; }
static NSPoint g_pointer;
static NSPoint points(id self, SEL name) { (void)self, (void)name; return g_pointer; }
static NSUInteger g_buttons;
static NSUInteger buttons(id self, SEL name) { (void)self, (void)name; return g_buttons; }
static id listens(id self, SEL name, NSEventMask mask, void (^does)(NSEvent *)) { (void)self, (void)name, (void)mask; g_click = does; return @"clicks"; }
static void listens_no_more(id self, SEL name, id monitor) { (void)self, (void)name; if ([monitor isEqual:@"clicks"]) g_click = nil; }

// What moves it with every picture of the screen.
static __weak CADisplayLink *g_beat;
static CADisplayLink *(*g_link)(id, SEL, id, SEL);
static CADisplayLink *beats(id self, SEL name, id target, SEL does) { CADisplayLink *beat = g_link(self, name, target, does); g_beat = beat; return beat; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
static void wait_for(double seconds) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }
static bool within(double seconds, bool (^so)(void)) {
    for (const double end = CACurrentMediaTime() + seconds;;) @autoreleasepool {
        if (so()) return true;
        if (CACurrentMediaTime() > end) return false;
        wait_for(0.02);
    }
}
static NSView *part(bool (^is)(id)) {
    for (NSView *v in g_bubble.contentView.subviews) if (is(v)) return v;
    return nil;
}
static bool says(NSString *words) { @autoreleasepool { return part(^bool(id v) { return [v isKindOfClass:NSTextField.class] && [[v stringValue] hasPrefix:words]; }) != nil; } }
static void click(double x, double y) {
    if (!g_click) return;
    g_pointer = NSMakePoint(x, y);
    @autoreleasepool { g_click([NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil eventNumber:0 clickCount:1 pressure:1]); }
}
static bool gone(void) { return !g_shown && !g_click; }

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        [NSApplication sharedApplication];
        Class workspace = object_getClass(NSWorkspace.sharedWorkspace);
        class_replaceMethod(workspace, @selector(openURL:), (IMP)opens, "B@:@");
        class_replaceMethod(object_getClass(NSRunningApplication.class), @selector(runningApplicationsWithBundleIdentifier:), (IMP)apps, "@@:@");
        class_replaceMethod(NSWindow.class, @selector(orderWindow:relativeTo:), (IMP)shows, "v@:qq");
        class_replaceMethod(NSWindow.class, @selector(orderOut:), (IMP)leaves, "v@:@");
        class_replaceMethod(NSWindow.class, @selector(isVisible), (IMP)visible, "B@:");
        class_replaceMethod(object_getClass(NSEvent.class), @selector(addGlobalMonitorForEventsMatchingMask:handler:), (IMP)listens, "@@:Q@?");
        class_replaceMethod(object_getClass(NSEvent.class), @selector(removeMonitor:), (IMP)listens_no_more, "v@:@");
        class_replaceMethod(object_getClass(NSEvent.class), @selector(mouseLocation), (IMP)points, "{CGPoint=dd}@:");
        class_replaceMethod(object_getClass(NSEvent.class), @selector(pressedMouseButtons), (IMP)buttons, "Q@:");
        g_link = (void *)method_setImplementation(class_getInstanceMethod(NSScreen.class, @selector(displayLinkWithTarget:selector:)), (IMP)beats);
        g_opened = [NSMutableArray array];
        MadeUpApp *settings = [MadeUpApp new];
        settings.processIdentifier = THEIRS;
        NSArray *page = @[@(THEIRS), @501, @0, @300, @350, @740, @500], *password = @[@(QUESTION), @502, @8, @400, @400, @260, @300];

        @autoreleasepool { bloodcast_allow(1); }
        expect("the page of the permission opens", [g_opened.lastObject hasSuffix:@"Privacy_Accessibility"]);
        click(10, 10);
        expect("without System Settings nothing shows, and a click changes nothing", !within(0.4, ^bool { return g_shown || !g_click; }));
        g_app = settings, g_windows = @[page];
        expect("the guide comes with its window", within(2, ^bool { return g_shown && says(@"Turn on Bloodcast"); }));
        expect("below it", within(2, ^bool { return fabs(NSMidX(g_bubble.frame) - 670) < 1 && fabs(NSMaxY(g_bubble.frame) - 338) < 1; }));
        g_buttons = 1;
        click(310, 840);
        @autoreleasepool { [g_beat invalidate]; }
        g_buttons = 0;
        g_windows = @[@[@(THEIRS), @501, @0, @300, @450, @740, @500]];
        expect("it follows that window, also once the screen that it kept time with is gone", within(2, ^bool { return fabs(NSMaxY(g_bubble.frame) - 438) < 1; }));
        // Pulled to the side. The button goes up after the last move.
        g_buttons = 1;
        @autoreleasepool {
            [g_bubble.delegate windowWillMove:[NSNotification notificationWithName:NSWindowWillMoveNotification object:g_bubble]];
            [g_bubble setFrameOrigin:NSMakePoint(g_bubble.frame.origin.x + 90, g_bubble.frame.origin.y)];
        }
        g_buttons = 0;
        wait_for(0.4);
        g_windows = @[page];
        expect("and keeps the distance that the user pulled it to", within(2, ^bool { return fabs(NSMidX(g_bubble.frame) - 760) < 1 && fabs(NSMaxY(g_bubble.frame) - 338) < 1; }));
        g_windows = @[password, page];
        expect("the password has a step of its own", within(1, ^bool { return says(@"Confirm that it’s you"); }));
        // Put into the Dock with the button still down, when the guide still moves with every picture.
        g_buttons = 1;
        click(310, 840);
        g_windows = @[];
        expect("with their window it goes", within(1, ^bool { return !g_shown; }));
        expect("and waits for it", !within(0.3, ^bool { return !g_click; }));
        g_buttons = 0;
        g_windows = @[page];
        expect("and comes back", within(1, ^bool { return g_shown; }));
        g_rights = 2;
        expect("allowed is allowed", within(1, ^bool { return says(@"That’s it"); }));
        expect("and then it leaves by itself", within(6, ^bool { return gone(); }));
        expect("nothing of it stays", within(1, ^bool { return !g_bubble; }));

        // Since macOS 27.3: the app is added by hand, in a list where five locks have to be opened first.
        g_rights = 0, g_by_hand = true;
        g_settings = [[NSWindow alloc] initWithContentRect:NSMakeRect(500, 400, 250, 300) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
        g_settings.releasedWhenClosed = NO;
        @autoreleasepool { expect("asking opens the page too, and macOS notes it", bloodcast_ask_paste() == 1 && g_opened.count == 2 && g_wants == 1); }
        bloodcast_step_aside();
        expect("our settings make room for it", !NSIntersectsRect(g_settings.frame, NSMakeRect(300, 350, 740, 500)));
        [g_settings setFrameOrigin:NSMakePoint(500, 400)];
        bloodcast_step_aside();
        expect("only once", g_settings.frame.origin.x == 500);
        expect("the + is told first", within(2, ^bool { return says(@"Click + below the list"); }));
        g_windows = @[@[@(THEIRS), @503, @0, @400, @300, @540, @600], page];
        expect("then the locks", within(1, ^bool { return says(@"Click every"); }));
        for (int i = 0; i < 5; i++) @autoreleasepool {
            if (i == 4) expect("all of them", !says(@"Now allow it"));
            click(450, 400 + 60 * i);
        }
        expect("then the last button", says(@"Now allow it"));
        g_app = nil;
        expect("it goes with System Settings", within(1, ^bool { return gone() && !g_bubble; }));

        // The first is still on its way to its place.
        g_app = settings, g_windows = @[page];
        @autoreleasepool { bloodcast_allow(3); }
        within(2, ^bool { return g_shown; });
        __weak NSWindow *first = g_bubble;
        @autoreleasepool { bloodcast_allow(4); }
        expect("one guide makes way for the next", within(2, ^bool { return !first && g_shown; }) && [g_opened.lastObject hasSuffix:@"Privacy_Pasteboard"]);
        @autoreleasepool { [(NSButton *)part(^bool(id v) { return [v isKindOfClass:NSButton.class] && [[v toolTip] isEqualToString:@"Close"]; }) performClick:nil]; }
        expect("its button closes it", within(2, ^bool { return gone() && !g_bubble; }));
    }
    return failed != 0;
}
