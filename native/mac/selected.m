// The text that is selected in the app the palette was opened over: read through Accessibility, or copied there where the
// app doesn't tell.
#import "shared.h"
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <unistd.h>
#include "ask.inc"

uint64_t bloodcast_can_paste(void);
uint64_t bloodcast_clipboard_denied(void);
uint64_t bloodcast_pressed_with_cmd(uint64_t ch, uint64_t fallback);
bool bloodcast_make_way(pid_t pid);
void bloodcast_made_way(void);

// How long an app may take to tell what is selected, in seconds, and how long it all may take when it has to make way for
// Bloodcast, or to copy. How long it may take to say where the cursor is, and then
// what is selected there, which some know only a little later. How long a copy may take, and for how long a later one is
// still taken off the clipboard.
static const CFTimeInterval kPatience = 0.8, kMore = 2, kCursor = 0.3, kSettled = 0.15, kCopied = 0.4, kLate = 3;
// How long one more answer may take from an app that has just given some.
static const float kQuestion = 0.4f;

// What one question found. Whoever is last to need it lets go of it, so that a late answer goes nowhere.
@interface BloodcastSelection : NSObject
@property NSString *text;
// The files, where those are asked for.
@property NSArray<NSString *> *files;
// The app says that nothing is selected, and may be wrong.
@property bool unsure;
// The app stopped answering before it said anything.
@property bool silent;
@end
@implementation BloodcastSelection
@end

// Looks at what is selected where the cursor is. Returns false when the app doesn't say where that is.
static bool look(Errand *e, AXUIElementRef app, BloodcastSelection *found) {
    NS_VALID_UNTIL_END_OF_SCOPE id focus = ax_value(e, app, kAXFocusedUIElementAttribute);
    found.unsure = true;
    if (!focus || CFGetTypeID((__bridge CFTypeRef)focus) != AXUIElementGetTypeID()) return false;
    AXUIElementRef element = (__bridge AXUIElementRef)focus;
    if ([ax_value(e, element, kAXSubroleAttribute) isEqual:(__bridge id)kAXSecureTextFieldSubrole]) {
        found.unsure = false;
        return true;
    }
    __block CFTypeRef value = NULL;
    AXError said = ask(e, element, e->patience, ^{ return AXUIElementCopyAttributeValue(element, kAXSelectedTextAttribute, &value); });
    id text = CFBridgingRelease(value);
    if (![text isKindOfClass:NSString.class] || ![text length]) {
        // Web pages know their selection as a range of marks.
        id range = ax_value(e, element, CFSTR("AXSelectedTextMarkerRange"));
        value = NULL;
        if (range && ask(e, element, e->patience, ^{ return AXUIElementCopyParameterizedAttributeValue(element, CFSTR("AXStringForTextMarkerRange"), (__bridge CFTypeRef)range, &value); }) == kAXErrorSuccess) text = CFBridgingRelease(value);
    }
    if ([text isKindOfClass:NSString.class] && [text length]) found.text = text;
    // Editors in a page keep to themselves what is selected, and Firefox knows only what was selected since somebody asked
    // first. And what an app draws by itself may have a selection too.
    __block CFArrayRef names = NULL;
    ask(e, element, e->patience, ^{ return AXUIElementCopyAttributeNames(element, &names); });
    NSArray *drawn = @[(__bridge id)kAXGroupRole, (__bridge id)kAXScrollAreaRole, (__bridge id)kAXLayoutAreaRole, (__bridge id)kAXWindowRole, (__bridge id)kAXUnknownRole];
    found.unsure = [CFBridgingRelease(names) containsObject:@"AXDOMIdentifier"] || (said != kAXErrorSuccess && [drawn containsObject:ax_value(e, element, kAXRoleAttribute) ?: @""]);
    return true;
}

static void read_there(Errand *e, pid_t pid, BloodcastSelection *found) {
    id app = ax_app(pid);
    // Browsers describe their pages only once somebody asks what kind of app they are, and need a moment then.
    ax_value(e, (__bridge AXUIElementRef)app, kAXRoleAttribute);
    CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + kCursor;
    for (bool known = false; !e->silent && !is_off(e) && CFAbsoluteTimeGetCurrent() < until; usleep(20000)) {
        bool now = look(e, (__bridge AXUIElementRef)app, found);
        if (found.text) break;
        if (now && !known) known = true, until = CFAbsoluteTimeGetCurrent() + kSettled;
    }
}

// Waits until the app is the one in front, by its own account.
static void await_front(Errand *e, pid_t pid) {
    id app = ax_app(pid);
    CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + kCursor;
    while (![ax_value(e, (__bridge AXUIElementRef)app, kAXFrontmostAttribute) boolValue] && !e->silent && CFAbsoluteTimeGetCurrent() < until) usleep(5000);
}

static void press_copy(pid_t pid, CGKeyCode key) {
    CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
    for (int down = 1; down >= 0; down--) {
        CGEventRef e = CGEventCreateKeyboardEvent(source, key, down == 1);
        if (!e) continue;
        CGEventSetFlags(e, HELD_COMMAND);
        // Straight to the app: the palette has the keyboard.
        CGEventPostToPid(pid, e);
        CFRelease(e);
    }
    if (source) CFRelease(source);
}

#pragma mark The clipboard, lent to an app

NSPasteboardType const BloodcastPutBack = @"io.github.chloevpin.bloodcast.put-back";

// The stamp of what is on the clipboard while it is lent, or 0, and the change count that it has until the app copies.
static _Atomic int64_t g_lent;
static _Atomic NSInteger g_lent_at;

bool bloodcast_clipboard_lent(void) { return g_lent != 0; }

int64_t bloodcast_lent_stamp(void) {
    int64_t was = g_lent;
    return was && NSPasteboard.generalPasteboard.changeCount != g_lent_at ? was : 0;
}

static dispatch_queue_t queue(void) {
    static dispatch_queue_t q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("bloodcast.selected", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0)); });
    return q;
}

static NSArray<NSPasteboardItem *> *clipboard_items(void) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSPasteboardItem *item in NSPasteboard.generalPasteboard.pasteboardItems) {
        NSPasteboardItem *kept = [NSPasteboardItem new];
        // The mark of a secret has no data.
        for (NSPasteboardType type in item.types) [kept setData:[item dataForType:type] ?: NSData.data forType:type];
        [out addObject:kept];
    }
    return out;
}

static void put_back(NSArray<NSPasteboardItem *> *items) {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    NSInteger count = [pb clearContents];
    [items.firstObject setString:[NSString stringWithFormat:@"%ld %lld", (long)count + 1, g_lent] forType:BloodcastPutBack];
    if (items.count) [pb writeObjects:items];
    g_lent = 0;
}

// Whether the user pressed a key or a button in the last `since` seconds.
static bool user_acted(CFTimeInterval since) {
    for (NSNumber *kind in @[@(kCGEventKeyDown), @(kCGEventLeftMouseDown), @(kCGEventRightMouseDown), @(kCGEventOtherMouseDown)])
        if (CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, (CGEventType)kind.unsignedIntValue) < since) return true;
    return false;
}

// The app did not copy in time. When it does so later, that goes too, unless it may be the user's own copy by then.
static void await_late(NSArray<NSPasteboardItem *> *items, NSInteger count, CFAbsoluteTime pressed) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC), queue(), ^{
        // It was lent again meanwhile.
        if (!g_lent || g_lent_at != count) return;
        CFTimeInterval since = CFAbsoluteTimeGetCurrent() - pressed;
        bool copied = NSPasteboard.generalPasteboard.changeCount != count;
        if (!copied && since < kLate) await_late(items, count, pressed);
        else if (copied && !user_acted(since - 0.05)) put_back(items);
        else g_lent = 0;
    });
}

static NSArray<NSString *> *files_on(NSPasteboard *pb) {
    NSMutableArray *paths = [NSMutableArray array];
    for (NSURL *one in [pb readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}]) if (one.filePathURL.path) [paths addObject:one.filePathURL.path];
    return paths.count ? paths : nil;
}

// Has the app copy what is selected, reads that, its files with `files`, and puts back what was on the clipboard before. Does
// nothing when it can't start by `latest`.
static id copy_there(pid_t pid, CGKeyCode key, CFAbsoluteTime latest, bool files) {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    int64_t stamp = bloodcast_clipboard_stamp();
    NSInteger count = pb.changeCount;
    NSArray *items = clipboard_items();
    if (CFAbsoluteTimeGetCurrent() > latest || pb.changeCount != count) return nil;
    g_lent_at = count;
    g_lent = stamp;
    press_copy(pid, key);
    CFAbsoluteTime start = CFAbsoluteTimeGetCurrent();
    for (; pb.changeCount == count && CFAbsoluteTimeGetCurrent() - start < kCopied; usleep(5000));
    if (pb.changeCount == count) {
        await_late(items, count, start);
        return nil;
    }
    // An app empties the clipboard first, and then fills it.
    id text = nil;
    for (start = CFAbsoluteTimeGetCurrent(); !(text = files ? files_on(pb) : [pb stringForType:NSPasteboardTypeString]) && CFAbsoluteTimeGetCurrent() - start < kSettled; usleep(5000));
    // Files have a text too, their names. And with nothing selected, VS Code and its kin copy the whole line, and say so.
    NSData *about = [pb dataForType:@"org.chromium.web-custom-data"], *line = [@"\"isFromEmptySelection\":true" dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
    if ((!files && [pb availableTypeFromArray:@[NSPasteboardTypeFileURL]]) || (about && [about rangeOfData:line options:0 range:NSMakeRange(0, about.length)].location != NSNotFound)) text = nil;
    put_back(items);
    return text;
}

#pragma mark Asking

// Every request has a number, and what the last one found, once it is there. That belongs to the main thread.
static _Atomic uint64_t g_asked;
static BloodcastSelection *g_found;
static pid_t g_owner;

// Starts asking the app that the palette was opened over for its selected text. That only looks, so an answer that comes when
// nobody waits for it any more goes nowhere.
void bloodcast_selected_ask(void) {
    uint64_t number = atomic_fetch_add(&g_asked, 1) + 1;
    pid_t pid = g_owner = (pid_t)bloodcast_target();
    g_found = nil;
    if (pid <= 0 || !bloodcast_can_paste()) { g_found = [BloodcastSelection new]; return; }
    // Not one after the other: an app that hangs must not hold up the next.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{ @autoreleasepool {
        BloodcastSelection *found = [BloodcastSelection new];
        Errand e = {&g_asked, number, kPatience, CFAbsoluteTimeGetCurrent() + kPatience, false};
        read_there(&e, pid, found);
        found.silent = e.silent && !found.text;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (atomic_load(&g_asked) != number) return;
            g_found = found;
            bloodcast_wake_loop();
        });
    } });
}

// Whether `bloodcast_selected_text` has something to say.
uint64_t bloodcast_selected_ready(void) { return g_found != nil; }

void bloodcast_selected_drop(void) {
    atomic_fetch_add(&g_asked, 1);
    g_found = nil;
}

// Has the app come to the front, for Safari says nothing while the palette is there, and copy what it keeps to itself even
// then. It has just answered, so this waits for it. Whatever is late finds that nobody wants it, and presses no key.
static BloodcastSelection *try_harder(pid_t pid, bool files) {
    CGKeyCode key = (CGKeyCode)bloodcast_pressed_with_cmd('c', kVK_ANSI_C);
    bool way = bloodcast_make_way(pid), may = !bloodcast_clipboard_denied();
    BloodcastSelection *found = [BloodcastSelection new];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + kMore, latest = until - kPatience;
    // The clipboard is lent to one app at a time.
    dispatch_async(queue(), ^{ @autoreleasepool {
        Errand e = {NULL, 0, kQuestion, until, false};
        if (way) await_front(&e, pid);
        if (way && !files) read_there(&e, pid, found);
        else found.unsure = true;
        if (files && may && !e.silent) found.files = copy_there(pid, key, latest, true);
        else if (!found.text && found.unsure && may && !e.silent) found.text = copy_there(pid, key, latest, false);
        found.silent = e.silent && !found.text;
        dispatch_semaphore_signal(done);
    } });
    bool late = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(kMore * NSEC_PER_SEC)));
    if (way) bloodcast_made_way();
    return late ? nil : found;
}

// Copies the text that `bloodcast_selected_ask` found, once. Returns its byte count, 0 when there is none, -1 when macOS wants
// the user's permission first, -2 when it is longer than `cap`, or -3 when the app does not answer.
int64_t bloodcast_selected_text(uint8_t *out, size_t cap) {
    @autoreleasepool {
        BloodcastSelection *found = g_found;
        pid_t pid = g_owner;
        g_found = nil;
        if (pid <= 0) return 0;
        if (!bloodcast_can_paste()) return -1;
        if (found.unsure && !found.text && !found.silent) found = try_harder(pid, false);
        if (!found || found.silent) return -3;
        NSUInteger len = [found.text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
        if (len > cap) return -2;
        if (len) memcpy(out, found.text.UTF8String, len);
        return (int64_t)len;
    }
}

// After that there may be files, which Finder tells nobody but the clipboard. Writes their paths with a zero byte after each and
// returns the byte count, 0 when there are none, or less when it can't tell.
int64_t bloodcast_selected_files(uint8_t *out, size_t cap) {
    @autoreleasepool {
        pid_t pid = g_owner;
        if (pid <= 0 || ![[NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleIdentifier isEqualToString:@"com.apple.finder"]) return 0;
        if (!bloodcast_can_paste()) return -1;
        size_t at = 0;
        for (NSString *path in try_harder(pid, true).files) {
            size_t len = strlen(path.fileSystemRepresentation) + 1;
            if (len > cap - at) return -2;
            memcpy(out + at, path.fileSystemRepresentation, len);
            at += len;
        }
        return (int64_t)at;
    }
}
