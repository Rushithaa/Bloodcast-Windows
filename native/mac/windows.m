// Windows of other apps, through the accessibility interface: the one in front, moving it, and the list of all.
// macOS counts them in points from the top left corner of the main display, as windows.blood does.
#import "shared.h"
#import <ApplicationServices/ApplicationServices.h>
#include <dlfcn.h>
#include "ask.inc"

// How long an app may take for one answer, and for a change it makes, in seconds, and for all that one command asks of it.
static const float kPatience = 0.4f, kChange = 1;
static const CFTimeInterval kCommand = 2.5;

// Every command has a number. An older one stops as soon as it sees a newer number.
static _Atomic uint64_t g_asked;
// What the last one came to, until Blood takes it.
static NSString *g_told;

static Errand errand(uint64_t number) { return (Errand){&g_asked, number, kPatience, CFAbsoluteTimeGetCurrent() + kCommand, false}; }
static Errand listing(void) { return (Errand){NULL, 0, kPatience, INFINITY, false}; }

static bool ax_true(Errand *e, AXUIElementRef element, CFStringRef name) {
    id value = ax_value(e, element, name);
    return [value isKindOfClass:NSNumber.class] && [value boolValue];
}

static bool ax_set(Errand *e, AXUIElementRef element, CFStringRef name, CFTypeRef value) {
    return ask(e, element, kChange, ^{ return AXUIElementSetAttributeValue(element, name, value); }) == kAXErrorSuccess;
}

static bool is_element(id value) { return value && CFGetTypeID((__bridge CFTypeRef)value) == AXUIElementGetTypeID(); }
static bool is_value(id value) { return value && CFGetTypeID((__bridge CFTypeRef)value) == AXValueGetTypeID(); }

// The number that macOS gives a window, which outlives a restart of Bloodcast. The call is private, so it is looked up
// at run time. Without it the element's own hash will do.
static uint64_t number_of(AXUIElementRef window) {
    static AXError (*get)(AXUIElementRef, CGWindowID *);
    static dispatch_once_t once;
    dispatch_once(&once, ^{ get = (AXError (*)(AXUIElementRef, CGWindowID *))dlsym(RTLD_DEFAULT, "_AXUIElementGetWindow"); });
    CGWindowID number = 0;
    if (get && get(window, &number) == kAXErrorSuccess && number) return number;
    return (uint64_t)CFHash(window) | 1ull << 40;
}

static CGRect frame_of(Errand *e, AXUIElementRef window) {
    id at = ax_value(e, window, kAXPositionAttribute), size = ax_value(e, window, kAXSizeAttribute);
    CGRect r = CGRectNull;
    if (!is_value(at) || !is_value(size) || !AXValueGetValue((__bridge AXValueRef)at, kAXValueTypeCGPoint, &r.origin) || !AXValueGetValue((__bridge AXValueRef)size, kAXValueTypeCGSize, &r.size)) return CGRectNull;
    return r;
}

static NSString *text_of_frame(CGRect r) {
    return [NSString stringWithFormat:@"%lld\t%lld\t%lld\t%lld", llround(r.origin.x), llround(r.origin.y), llround(r.size.width), llround(r.size.height)];
}

// What macOS lets Bloodcast do with windows, see windows.blood. Everything, once the user has allowed it.
uint64_t bloodcast_window_powers(void) { return 1 | 2 | 8 | 16 | 64 | (AXIsProcessTrusted() ? 0 : 4); }

// The window that a command told of last, for the steps after it. Only the main thread touches these.
static id g_window;
static uint64_t g_window_number;

static id front_window(Errand *e, pid_t pid) {
    id app = pid > 0 ? ax_app(pid) : nil;
    for (NSString *name in @[(__bridge NSString *)kAXFocusedWindowAttribute, (__bridge NSString *)kAXMainWindowAttribute]) {
        id window = ax_value(e, (__bridge AXUIElementRef)app, (__bridge CFStringRef)name);
        // A sheet has the keyboard, but its window is what moves.
        if (is_element(window) && [ax_value(e, (__bridge AXUIElementRef)window, kAXRoleAttribute) isEqual:(__bridge NSString *)kAXSheetRole]) window = ax_value(e, (__bridge AXUIElementRef)window, kAXParentAttribute);
        if (is_element(window)) return window;
    }
    id all = ax_value(e, (__bridge AXUIElementRef)app, kAXWindowsAttribute);
    // One in the Dock is not in front of anybody.
    if ([all isKindOfClass:NSArray.class]) for (id one in all) if (is_element(one) && !ax_true(e, (__bridge AXUIElementRef)one, kAXMinimizedAttribute)) return one;
    return nil;
}

// Hands over how a command ended, unless another one was given since: `silent` when the app gave no answer, or else `said`
// and what `also` adds to it on the main thread.
static void tell(const Errand *e, NSString *said, NSString *(^also)(void)) {
    uint64_t number = e->number;
    bool silent = e->silent;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (atomic_load(&g_asked) != number) return;
        g_told = silent ? @"silent" : also ? [said stringByAppendingString:also()] : said;
        bloodcast_wake_loop();
    });
}

// Finds the front window of the app `pid`, and the usable part of each display. The first line is empty when there is no
// such window.
static void find_front(Errand *e, pid_t pid) {
    id element = front_window(e, pid);
    AXUIElementRef window = (__bridge AXUIElementRef)element;
    CGRect r = window ? frame_of(e, window) : CGRectNull;
    NSString *line = @"";
    uint64_t number = 0;
    if (CGRectIsNull(r)) element = nil;
    else {
        __block Boolean sizes = false;
        ask(e, window, kPatience, ^{ return AXUIElementIsAttributeSettable(window, kAXSizeAttribute, &sizes); });
        number = number_of(window);
        line = [NSString stringWithFormat:@"%llu\t%@\t%d\t%d", number, text_of_frame(r), !sizes, ax_true(e, window, CFSTR("AXFullScreen"))];
    }
    tell(e, @"done\n", ^{
        g_window = element;
        g_window_number = number;
        NSMutableString *all = [line mutableCopy];
        CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
        for (NSScreen *screen in NSScreen.screens) {
            NSRect room = screen.visibleFrame;
            room.origin.y = top - NSMaxY(room);
            [all appendFormat:@"\n%@", text_of_frame(NSRectToCGRect(room))];
        }
        return (NSString *)all;
    });
}

static bool put_size(Errand *e, AXUIElementRef window, CGSize size) {
    id value = CFBridgingRelease(AXValueCreate(kAXValueTypeCGSize, &size));
    return ax_set(e, window, kAXSizeAttribute, (__bridge CFTypeRef)value);
}

// Moves a window, and tells the frame it has then.
static void move_window(Errand *e, AXUIElementRef window, CGRect to) {
    if (is_off(e)) return;
    // Once begun it is done to the end, or the window would have the new size at the old place.
    Errand on = *e;
    on.newest = NULL;
    pid_t pid = 0;
    AXUIElementGetPid(window, &pid);
    // Apps that an assistive app switched this on in let their windows glide, and stop them halfway.
    id app = ax_app(pid);
    CFStringRef glides = CFSTR("AXEnhancedUserInterface");
    bool glided = ax_true(&on, (__bridge AXUIElementRef)app, glides);
    if (glided) ax_set(&on, (__bridge AXUIElementRef)app, glides, kCFBooleanFalse);
    id value = CFBridgingRelease(AXValueCreate(kAXValueTypeCGPoint, &to.origin));
    // macOS keeps a window as large as its display lets it be. So it is made small enough first, and has its size
    // set once more where it goes.
    put_size(&on, window, to.size);
    bool moved = ax_set(&on, window, kAXPositionAttribute, (__bridge CFTypeRef)value);
    put_size(&on, window, to.size);
    // That goes back whatever became of the rest.
    Errand after = errand(0);
    after.newest = NULL;
    if (glided) ax_set(&after, (__bridge AXUIElementRef)app, glides, kCFBooleanTrue);
    CGRect r = frame_of(&on, window);
    e->silent = on.silent;
    tell(e, moved && !CGRectIsNull(r) ? [@"done\n" stringByAppendingString:text_of_frame(r)] : @"refused", nil);
}

static void change_window(Errand *e, AXUIElementRef window, bool full) {
    CFStringRef name = full ? CFSTR("AXFullScreen") : kAXMinimizedAttribute;
    bool on = !full || !ax_true(e, window, name);
    tell(e, ax_set(e, window, name, on ? kCFBooleanTrue : kCFBooleanFalse) ? @"done" : @"refused", nil);
}

// The open windows, by number, as the last list had them. Only the main thread touches these.
static NSDictionary<NSNumber *, id> *g_open;
static NSString *g_listed;
static uint64_t g_list_asked;

// Whether a window is one that people know as such, and not a palette or something an app keeps out of sight.
static bool is_window(Errand *e, AXUIElementRef window, NSString *title) {
    if (![ax_value(e, window, kAXRoleAttribute) isEqual:(__bridge NSString *)kAXWindowRole]) return false;
    NSString *kind = ax_value(e, window, kAXSubroleAttribute);
    if ([kind isEqual:(__bridge NSString *)kAXStandardWindowSubrole]) return true;
    return title.length && ![kind isEqual:(__bridge NSString *)kAXFloatingWindowSubrole] && ![kind isEqual:(__bridge NSString *)kAXSystemFloatingWindowSubrole];
}

// How many windows are in front of each one on screen, by its number. Only the main thread asks for that: while macOS
// answers another one, it can keep the palette from appearing for half a second.
static NSDictionary<NSNumber *, NSNumber *> *window_depths(void) {
    NSMutableDictionary<NSNumber *, NSNumber *> *depth = [NSMutableDictionary dictionary];
    for (NSDictionary *w in CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID))) {
        depth[w[(__bridge NSString *)kCGWindowNumber]] = @(depth.count);
    }
    return depth;
}

// Goes through the windows of `apps`, in the background. Those on screen come first, the last used one at the top, but
// the one the user came from after them. Then those that are hidden, and the minimized ones.
static NSArray *list_windows(NSArray<NSRunningApplication *> *apps, NSDictionary<NSNumber *, NSNumber *> *depth, uint64_t from) {
    NSMutableArray *found = [NSMutableArray array];
    // One app that hangs does not hold up the others.
    dispatch_apply(apps.count, DISPATCH_APPLY_AUTO, ^(size_t i) {
        @autoreleasepool {
            NSRunningApplication *app = apps[i];
            Errand e = listing();
            id all = ax_value(&e, (__bridge AXUIElementRef)ax_app(app.processIdentifier), kAXWindowsAttribute);
            if (![all isKindOfClass:NSArray.class]) return;
            NSUInteger n = 0;
            for (id element in all) {
                if (!is_element(element)) continue;
                AXUIElementRef window = (__bridge AXUIElementRef)element;
                id title = ax_value(&e, window, kAXTitleAttribute);
                if (![title isKindOfClass:NSString.class]) title = @"";
                if (!is_window(&e, window, title)) continue;
                uint64_t number = number_of(window);
                bool small = ax_true(&e, window, kAXMinimizedAttribute);
                NSNumber *deep = depth[@(number)];
                double place = small ? 3e6 : !deep ? 2e6 : number == from ? 1e6 : deep.doubleValue;
                title = [[title componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
                NSString *line = [NSString stringWithFormat:@"%llu\t%d\t%@\t%@\t%@\n", number, small, app.bundleURL.path ?: @"", app.localizedName ?: @"", [title stringByReplacingOccurrencesOfString:@"\t" withString:@" "]];
                // Windows without a place of their own keep the order of their app.
                @synchronized (found) { [found addObject:@[@(place + (place < 1e6 ? 0 : i * 1e3 + n++)), @(number), element, line]]; }
            }
        }
    });
    [found sortUsingComparator:^(NSArray *a, NSArray *b) { return [a[0] compare:b[0]]; }];
    return found;
}

// Starts making the list. `bloodcast_windows_found` has it when it is there.
void bloodcast_windows_ask(void) {
    uint64_t asked = ++g_list_asked;
    g_listed = nil;
    NSMutableArray<NSRunningApplication *> *apps = [NSMutableArray array];
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (app.activationPolicy == NSApplicationActivationPolicyRegular && app.processIdentifier != getpid()) [apps addObject:app];
    }
    pid_t target = (pid_t)bloodcast_target();
    NSDictionary *depth = window_depths();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            Errand e = listing();
            id front = front_window(&e, target);
            NSArray *found = list_windows(apps, depth, front ? number_of((__bridge AXUIElementRef)front) : 0);
            NSMutableDictionary *open = [NSMutableDictionary dictionary];
            NSMutableString *all = [NSMutableString stringWithString:@"\n"];
            for (NSArray *f in found) {
                open[f[1]] = f[2];
                [all appendString:f[3]];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (asked != g_list_asked) return;
                g_open = open;
                g_listed = all;
                bloodcast_wake_loop();
            });
        }
    });
}

// Writes the list, once. Without room it only returns how much it needs; 0 means that there is nothing new.
uint64_t bloodcast_windows_found(uint8_t *out, size_t cap) {
    if (!g_listed) return 0;
    NSUInteger need = [g_listed lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (cap < need) return need;
    uint64_t n = bloodcast_put_text(g_listed, out, cap);
    g_listed = nil;
    return n;
}

// Lets go of the list, when its view is closed.
void bloodcast_windows_forget(void) {
    g_list_asked++;
    g_listed = nil;
    g_open = nil;
}

#pragma mark Commands

// Brings a window to the front, once the palette is gone: macOS brings the app from before to the front then. Waits up to
// half a second for that. Whoever does something else meanwhile keeps what is in front.
static void raise_when_ready(id element, uint64_t number, int tries) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (atomic_load(&g_asked) != number) return;
        if (bloodcast_palette_window().visible && tries > 0) { raise_when_ready(element, number, tries - 1); return; }
        pid_t pid = 0;
        AXUIElementGetPid((__bridge AXUIElementRef)element, &pid);
        NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (app.hidden) [app unhide];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ @autoreleasepool {
            AXUIElementRef window = (__bridge AXUIElementRef)element;
            Errand e = errand(number);
            if (ax_true(&e, window, kAXMinimizedAttribute)) ax_set(&e, window, kAXMinimizedAttribute, kCFBooleanFalse);
            ax_set(&e, window, kAXMainAttribute, kCFBooleanTrue);
            ask(&e, window, kChange, ^{ return AXUIElementPerformAction(window, kAXRaiseAction); });
            ax_set(&e, (__bridge AXUIElementRef)ax_app(pid), kAXFrontmostAttribute, kCFBooleanTrue);
        } });
    });
}

// Whether a window of the list is still there. If it is, it comes to the front, unless `bloodcast_window_drop` is first.
static void raise_window(Errand *e, id element) {
    bool there = ax_value(e, (__bridge AXUIElementRef)element, kAXRoleAttribute) != nil;
    uint64_t number = e->number;
    tell(e, there ? @"done" : @"refused", ^{
        if (there) raise_when_ready(element, number, 25);
        return @"";
    });
}

// What windows.blood asks for. The last two are for Linux.
enum { FRONT, MOVE, RAISE, MINIMIZE, FULL };

// Starts something with a window, beside the main thread, and gives up what was asked for before: finds the one in front of
// the app `x`, or moves that one, minimizes it or takes it into full screen or out of it, or raises one of the list.
void bloodcast_window_ask(uint64_t what, uint64_t id_, int64_t x, int64_t y, int64_t w, int64_t h) {
    uint64_t number = atomic_fetch_add(&g_asked, 1) + 1;
    id element = what == RAISE ? g_open[@(id_)] : id_ == g_window_number ? g_window : nil;
    g_told = what == FRONT || (element && what <= FULL) ? nil : @"refused";
    if (g_told) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ @autoreleasepool {
        Errand e = errand(number);
        AXUIElementRef window = (__bridge AXUIElementRef)element;
        if (what == FRONT) find_front(&e, (pid_t)x);
        else if (what == MOVE) move_window(&e, window, CGRectMake(x, y, w, h));
        else if (what == RAISE) raise_window(&e, element);
        else change_window(&e, window, what == FULL);
    } });
}

// Writes how that ended, once, or nothing while it is under way: a line with `done`, `refused` or `silent`. After the window
// in front there is a line for it and one for each display, and after a move one with the frame it has now.
uint64_t bloodcast_window_told(uint8_t *out, size_t cap) {
    NSString *told = g_told;
    g_told = nil;
    return told ? bloodcast_put_text(told, out, cap) : 0;
}

// Gives up what was asked for: what the app was not told yet, it is not told any more.
void bloodcast_window_drop(void) {
    atomic_fetch_add(&g_asked, 1);
    g_told = nil;
}
