// Checks that an app which does not answer holds up neither Bloodcast nor the next app that is asked for its selected text, and that no
// copy is made of what nobody waits for any more. The apps are made up, and so is the clipboard.
#import "../../native/mac/shared.h"
#import <ApplicationServices/ApplicationServices.h>
#include <objc/runtime.h>
#include <stdatomic.h>
#include "stand_ins.inc"

void bloodcast_selected_ask(void);
uint64_t bloodcast_selected_ready(void);
int64_t bloodcast_selected_text(uint8_t *out, size_t cap);
int64_t bloodcast_selected_files(uint8_t *out, size_t cap);
void bloodcast_selected_drop(void);

// Nobody has these numbers. The first hangs, the second tells, and the third says nothing but copies.
// The last is Finder, with two files.
enum { HANGS = 99999997, TELLS, COPIES, FINDS };
static _Atomic pid_t g_target;
static _Atomic int g_copies;
static _Atomic bool g_hangs_now, g_on_main, g_wrong_focus;
static __thread float g_wait;
static NSPasteboard *g_board;

int64_t bloodcast_target(void) { return g_target; }
uint64_t bloodcast_can_paste(void) { return 1; }
uint64_t bloodcast_clipboard_denied(void) { return 0; }
int64_t bloodcast_clipboard_stamp(void) { return g_board.changeCount + 1; }
uint64_t bloodcast_pressed_with_cmd(uint64_t ch, uint64_t fallback) { (void)ch; return fallback; }
bool bloodcast_make_way(pid_t pid) { (void)pid; return false; }
void bloodcast_made_way(void) {}
@interface MadeUpApp : NSObject
@property(nonatomic) NSString *bundleIdentifier;
@end
@implementation MadeUpApp
@end
static id with_number(id self, SEL name, pid_t pid) {
    (void)self, (void)name;
    MadeUpApp *app = [MadeUpApp new];
    app.bundleIdentifier = pid == FINDS ? @"com.apple.finder" : @"org.example.app";
    return app;
}
static NSPasteboard *made_up(id self, SEL name) { (void)self, (void)name; return g_board; }

static bool answers(AXUIElementRef e) {
    if (NSThread.isMainThread) g_on_main = true;
    pid_t pid = 0;
    AXUIElementGetPid(e, &pid);
    double wait = g_wait > 0 ? g_wait : 6;
    g_wait = 0;
    if (pid != HANGS && !g_hangs_now) return true;
    [NSThread sleepForTimeInterval:wait];
    return false;
}
AXError AXUIElementSetMessagingTimeout(AXUIElementRef e, float s) { (void)e; g_wait = s; return kAXErrorSuccess; }
AXError AXUIElementCopyAttributeValue(AXUIElementRef e, CFStringRef name, CFTypeRef *value) {
    if (!e || CFGetTypeID(e) != AXUIElementGetTypeID()) abort();
    pid_t pid = 0;
    AXUIElementGetPid(e, &pid);
    if (!answers(e)) return kAXErrorCannotComplete;
    if (CFEqual(name, kAXFocusedUIElementAttribute) && g_wrong_focus) *value = CFRetain(CFSTR("not an element"));
    else if (CFEqual(name, kAXFocusedUIElementAttribute)) *value = CFRetain(e);
    else if (CFEqual(name, kAXSelectedTextAttribute) && pid == TELLS) *value = CFSTR("told");
    else if (CFEqual(name, kAXRoleAttribute)) *value = CFRetain(kAXGroupRole);
    else return kAXErrorAttributeUnsupported;
    return kAXErrorSuccess;
}
AXError AXUIElementCopyAttributeNames(AXUIElementRef e, CFArrayRef *names) { *names = NULL; return answers(e) ? kAXErrorAttributeUnsupported : kAXErrorCannotComplete; }
AXError AXUIElementCopyParameterizedAttributeValue(AXUIElementRef e, CFStringRef name, CFTypeRef with, CFTypeRef *value) { (void)name, (void)with, (void)value; return answers(e) ? kAXErrorAttributeUnsupported : kAXErrorCannotComplete; }
// Cmd+C goes to an app that copies at once.
void CGEventPostToPid(pid_t pid, CGEventRef e) {
    if (CGEventGetType(e) != kCGEventKeyDown) return;
    g_copies++;
    if (!(CGEventGetFlags(e) & NX_DEVICELCMDKEYMASK)) return;
    if (pid != COPIES && pid != FINDS) return;
    [g_board clearContents];
    if (pid == FINDS) {
        [g_board writeObjects:@[[NSURL fileURLWithPath:@"/tmp/one leaf.txt"], [NSURL fileURLWithPath:@"/tmp/two.txt"]]];
        return;
    }
    [g_board setString:@"copied" forType:NSPasteboardTypeString];
}

static double g_took;
static void expect(const char *what, bool ok) {
    if (ok) return;
    fprintf(stderr, "selected: FAILED %s (%.0f ms, %d copies)\n", what, g_took * 1e3, g_copies);
    [g_board releaseGlobally];
    exit(1);
}
static bool ready_within(double most) {
    double start = CFAbsoluteTimeGetCurrent();
    while (!bloodcast_selected_ready() && CFAbsoluteTimeGetCurrent() - start < most) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
    g_took = CFAbsoluteTimeGetCurrent() - start;
    return bloodcast_selected_ready();
}
static NSString *text(int64_t *n) {
    uint8_t out[64];
    *n = bloodcast_selected_text(out, sizeof out);
    return *n > 0 ? bloodcast_text_of(out, (size_t)*n) : nil;
}

int main(void) {
    @autoreleasepool {
        g_board = [NSPasteboard pasteboardWithUniqueName];
        class_replaceMethod(object_getClass(NSPasteboard.class), @selector(generalPasteboard), (IMP)made_up, "@@:");
        [g_board setString:@"before" forType:NSPasteboardTypeString];
        int64_t n;

        g_target = HANGS;
        double start = CFAbsoluteTimeGetCurrent();
        bloodcast_selected_ask();
        expect("asking waits for nobody", CFAbsoluteTimeGetCurrent() - start < 0.1 && !bloodcast_selected_ready());
        // While that one is still being waited for.
        g_target = TELLS;
        bloodcast_selected_ask();
        expect("an app that hangs does not hold up the next", ready_within(0.5) && [text(&n) isEqual:@"told"]);
        expect("and its answer goes nowhere", !ready_within(1));

        g_target = HANGS;
        bloodcast_selected_ask();
        expect("a silent app is given up", ready_within(1.2) && !text(&n) && n == -3 && g_copies == 0);

        g_target = TELLS;
        g_wrong_focus = true;
        bloodcast_selected_ask();
        expect("an app that gives something else for the focus is no crash", ready_within(1.2));
        bloodcast_selected_drop();
        g_wrong_focus = false;

        g_target = COPIES;
        bloodcast_selected_ask();
        expect("what an app does not tell is copied there", ready_within(1) && [text(&n) isEqual:@"copied"] && g_copies == 1);
        expect("and the clipboard is as before", [[g_board stringForType:NSPasteboardTypeString] isEqual:@"before"]);
        bloodcast_selected_ask();
        bloodcast_selected_drop();
        expect("nothing is copied for what was given up", !ready_within(0.6) && !text(&n) && g_copies == 1);
        class_replaceMethod(object_getClass(NSRunningApplication.class), @selector(runningApplicationWithProcessIdentifier:), (IMP)with_number, "@@:i");
        uint8_t files[200];
        g_target = FINDS;
        bloodcast_selected_ask();
        expect("Finder has no text", ready_within(1) && !text(&n) && !n);
        static const char both[] = "/tmp/one leaf.txt\0/tmp/two.txt";
        expect("but it has files", bloodcast_selected_files(files, sizeof files) == sizeof both && !memcmp(files, both, sizeof both));
        expect("and the clipboard is as before", [[g_board stringForType:NSPasteboardTypeString] isEqual:@"before"] && ![g_board availableTypeFromArray:@[NSPasteboardTypeFileURL]]);
        expect("more than there is room for is no file", bloodcast_selected_files(files, 20) == -2);
        g_target = COPIES;
        bloodcast_selected_ask();
        int copies = g_copies;
        expect("no other app is asked for files", ready_within(1) && !bloodcast_selected_files(files, sizeof files) && g_copies == copies);
        bloodcast_selected_drop();
        expect("nothing is asked on the main thread", !g_on_main);
        [g_board releaseGlobally];
    }
    puts("selected ok");
}
