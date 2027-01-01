// Checks the main native file: marks on the clipboard, pasting, opening, quitting, the menus and the hand-over to a fresh
// Bloodcast. The clipboard, the apps, the permission and the keys are made up: nothing is pressed, opened or shown.
#include "../../native/mac/bloodcast_mac.m"
#include "../../native/mac/rest.m"
#include "../../native/mac/menus.m"

// What it needs from the other files.
NSPasteboardType const BloodcastPutBack = @"io.github.chloevpin.bloodcast.put-back";
static pid_t g_target;
static NSWindow *g_palette;
static NSString *g_unpacked;
int64_t bloodcast_target(void) { return g_target; }
int64_t bloodcast_lent_stamp(void) { return 0; }
bool bloodcast_clipboard_lent(void) { return false; }
NSWindow *bloodcast_palette_window(void) { return g_palette; }
NSWindow *bloodcast_settings_window(void) { return nil; }
NSView *bloodcast_words_view(void) { return nil; }
NSView *bloodcast_metal_in(NSView *root) { return root; }
NSView *bloodcast_switches_view(void) { return nil; }
uint64_t bloodcast_switches(const uint8_t *lines, size_t len, const float *rects, size_t count) { (void)lines, (void)len, (void)rects, (void)count; return 0; }
void bloodcast_switches_look(bool light) { (void)light; }
uint64_t bloodcast_films(const uint8_t *urls, size_t len, const float *rects, size_t count) { (void)urls, (void)len, (void)rects, (void)count; return 0; }
void bloodcast_glass_light(bool light) { (void)light; }
void bloodcast_allow(uint64_t what) { (void)what; }
bool bloodcast_drag_busy(void) { return false; }
bool bloodcast_made_up_place(NSURL *bundle) { (void)bundle; return false; }
bool bloodcast_picks_color(void) { return false; }
uint64_t bloodcast_texts_unread(void) { return 0; }
uint64_t bloodcast_window_powers(void) { return 5; }
uint64_t bloodcast_emoji_draw(NSString *text, float box, float pt, float scale, uint8_t *out, size_t cap) { (void)text, (void)box, (void)pt, (void)scale, (void)out, (void)cap; return 0; }
void bloodcast_fetch(NSString *url, NSString *accept, NSUInteger most, void (^done)(NSData *)) { (void)accept, (void)most; done([url dataUsingEncoding:NSUTF8StringEncoding]); }
void bloodcast_follow_front(void) {}
void bloodcast_hold_keys(void) {}
void bloodcast_whole_letters(void) {}
unsigned bloodcast_icon_turn(void) { return 0; }
NSData *bloodcast_sharp_icon(NSImage *icon, size_t side) { (void)icon, (void)side; return nil; }
NSString *bloodcast_shown_name(NSString *path) { return path.lastPathComponent; }
NSData *bloodcast_pictures_packed(void) { return nil; }
void bloodcast_pictures_unpack(const uint8_t *bytes, size_t len) { g_unpacked = bloodcast_text_of(bytes, len); }

@interface MadeUpApp : NSObject
@property(nonatomic) pid_t processIdentifier;
@property(nonatomic) NSString *bundleIdentifier;
@property(nonatomic) NSURL *bundleURL;
@property(nonatomic, getter=isTerminated) BOOL terminated;
@property(nonatomic, getter=isHidden) BOOL hidden;
@property(nonatomic, getter=isFinishedLaunching) BOOL finishedLaunching;
@property(nonatomic) NSApplicationActivationPolicy activationPolicy;
@property(nonatomic) int asked;
@end
@implementation MadeUpApp
- (BOOL)terminate { self.asked++; return YES; }
- (BOOL)hide { self.hidden = YES; return NO; }
@end
static MadeUpApp *app(pid_t pid, NSString *path) {
    MadeUpApp *a = [MadeUpApp new];
    a.processIdentifier = pid, a.bundleIdentifier = [@"made.up." stringByAppendingString:path.lastPathComponent], a.bundleURL = [NSURL fileURLWithPath:path], a.finishedLaunching = YES;
    return a;
}


// The permission to press keys, and what was pressed: the key with its direction, and whether Command was held.
static bool g_trusted;
static NSMutableArray<NSString *> *g_keys_sent;
Boolean AXIsProcessTrustedWithOptions(CFDictionaryRef options) { (void)options; return g_trusted; }
Boolean AXIsProcessTrusted(void) { return g_trusted; }
static MadeUpApp *g_front, *g_comes_after;
void CGEventPost(CGEventTapLocation tap, CGEventRef e) {
    (void)tap;
    if (g_comes_after) g_front = g_comes_after;
    [g_keys_sent addObject:[NSString stringWithFormat:@"%s%lld%s", CGEventGetType(e) == kCGEventKeyDown ? "+" : "-", CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode), CGEventGetFlags(e) & kCGEventFlagMaskCommand ? " cmd" : ""]];
}

static NSPasteboard *g_board;
static NSArray *g_running;
static NSMutableArray<NSString *> *g_opened;
static NSError *g_refuses;
static NSArray *g_arguments;
static id board(id self, SEL name) { (void)self, (void)name; return g_board; }
static id front(id self, SEL name) { (void)self, (void)name; return g_front; }
static id running(id self, SEL name) { (void)self, (void)name; return g_running; }
static id arguments(id self, SEL name) { (void)self, (void)name; return g_arguments; }
static void opens(id self, SEL name, NSURL *url, id how, void (^done)(id, NSError *)) {
    (void)self, (void)name, (void)how;
    [g_opened addObject:url.isFileURL ? url.path : url.absoluteString];
    done(nil, g_refuses);
}
static void opens_with(id self, SEL name, NSArray<NSURL *> *urls, NSURL *with, id how, void (^done)(id, NSError *)) {
    (void)self, (void)name, (void)how;
    [g_opened addObject:[NSString stringWithFormat:@"%@ in %@", urls.firstObject.lastPathComponent, with.lastPathComponent]];
    if (done) done(nil, g_refuses);
}
static void nothing(id self, SEL name) { (void)self, (void)name; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
static bool within(double seconds, bool (^so)(void)) {
    for (const double end = CACurrentMediaTime() + seconds;;) @autoreleasepool {
        if (so()) return true;
        if (CACurrentMediaTime() > end) return false;
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
}
#define BYTES(text) (const uint8_t *)(text), strlen(text)

static void check_clipboard(void) {
    [g_board clearContents];
    [g_board setString:@"words" forType:NSPasteboardTypeString];
    const int64_t plain = bloodcast_clipboard_stamp();
    bloodcast_mark_secret();
    expect("a mark makes a copy a secret, and no other copy of it", plain > 0 && bloodcast_clipboard_stamp() == -plain);
    bool all = true;
    for (NSString *mark in @[@"org.nspasteboard.ConcealedType", @"org.nspasteboard.TransientType", @"com.agilebits.onepassword", @"Pasteboard generator type"]) {
        [g_board clearContents];
        [g_board setString:@"" forType:mark];
        all &= bloodcast_clipboard_stamp() < 0;
    }
    expect("so does that of every password manager", all);
    [g_board clearContents];
    [g_board setString:[NSString stringWithFormat:@"%ld -7", (long)g_board.changeCount + 1] forType:BloodcastPutBack];
    expect("what was put back is the copy it was", bloodcast_clipboard_stamp() == 7);
    [g_board clearContents];
    [g_board setString:@"1 7" forType:BloodcastPutBack];
    expect("but not once something else was copied", bloodcast_clipboard_stamp() > 7);
}

static NSString *key_of(const char *name) {
    uint8_t out[64];
    return bloodcast_text_of(out, bloodcast_name_key(BYTES(name), out, sizeof out));
}

static NSString *pressed(int64_t back, double seconds) {
    [g_keys_sent removeAllObjects];
    g_tell = nil;
    @autoreleasepool { bloodcast_paste(back, BYTES("sorry")); }
    within(seconds, ^bool { return !g_under_way; });
    return [g_keys_sent componentsJoinedByString:@","];
}
static bool sorry(void) { return g_tell && [((NSTextField *)g_tell.contentView.subviews.firstObject).stringValue isEqualToString:@"sorry"]; }

static void check_pasting(void) {
    MadeUpApp *notes = app(501, @"/Notes.app"), *other = app(502, @"/Other.app");
    const int v = (int)bloodcast_pressed_with_cmd('v', kVK_ANSI_V);
    NSString *paste = [NSString stringWithFormat:@"+%d cmd,-%d cmd", v, v];
    g_trusted = true, g_target = 501, g_front = notes;
    expect("the app behind gets Cmd+V once", [pressed(0, 2) isEqualToString:paste] && !g_tell);
    expect("and then the arrows, without Command", [pressed(2, 2) isEqualToString:[paste stringByAppendingString:@",+123,-123,+123,-123"]]);
    expect("the other way in text from the right", [pressed(-1, 2) isEqualToString:[paste stringByAppendingString:@",+124,-124"]]);
    expect("but not for thousands of letters", [pressed(5000, 2) isEqualToString:paste]);
    g_front = other;
    expect("another app gets nothing, and the user is told", !pressed(0, 3).length && sorry());
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ g_front = notes; });
    expect("it waits until the app has come forward", [pressed(0, 2) isEqualToString:paste]);
    g_comes_after = other;
    expect("the arrows stay away from an app that came in between", [pressed(2, 2) isEqualToString:paste]);
    g_comes_after = nil;
    g_trusted = false, g_front = notes;
    expect("without the permission nothing is pressed, and the user is told", !pressed(0, 1).length && sorry());
    bloodcast_arrive();
    expect("what is told goes when the search comes", !g_tell);
}

static void check_told(void) {
    bloodcast_tell(BYTES("sorry"));
    NSTextField *words = g_tell.contentView.subviews.firstObject;
    CGFloat line = words.frame.size.height;
    const char *sentence = "Um ausgewählten Text zu lesen, braucht es dieselbe Berechtigung wie zum Einfügen";
    bloodcast_tell(BYTES(sentence));
    words = g_tell.contentView.subviews.firstObject;
    NSRect all = [words.cell titleRectForBounds:words.bounds];
    expect("a long sentence is told in full, on two lines", words.frame.size.width <= 480 && words.frame.size.height >= 2 * line - 2 && words.frame.size.height < 3 * line
           && [words.cell cellSizeForBounds:NSMakeRect(0, 0, all.size.width, CGFLOAT_MAX)].height <= words.frame.size.height + 1);
    bloodcast_tell(BYTES([@"" stringByPaddingToLength:2000 withString:@"word " startingAtIndex:0].UTF8String));
    expect("and one without an end on three", g_tell.frame.size.height <= 3 * line + 21 && g_tell.frame.size.width <= 512);
    [g_tell close];
    g_tell = nil;
}

static NSString *around(void) {
    static uint8_t out[512];
    __block NSString *said = @"";
    within(3, ^bool {
        said = bloodcast_text_of(out, bloodcast_around(out, sizeof out));
        return said.length > 0;
    });
    return said;
}

static uint64_t g_failure;
static void check_apps(void) {
    NSString *made = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"app-%d/Made Up.app", getpid()]];
    [NSFileManager.defaultManager createDirectoryAtPath:[made stringByAppendingPathComponent:@"Contents"] withIntermediateDirectories:YES attributes:nil error:nil];
    made = made.stringByResolvingSymlinksInPath;
    [@{@"CFBundleIdentifier": @"made.up.Made Up.app"} writeToFile:[made stringByAppendingPathComponent:@"Contents/Info.plist"] atomically:YES];
    MadeUpApp *one = app(601, made), *other = app(602, @"/elsewhere/Another.app"), *hidden = app(603, @"/Helper.app");
    hidden.activationPolicy = NSApplicationActivationPolicyAccessory;
    g_running = @[one, other, hidden];
    g_trusted = true, g_target = 601;
    bloodcast_ask_around();
    expect("what runs is told once, without helpers", [around() isEqualToString:[NSString stringWithFormat:@"1\t5\n%@\n/elsewhere/Another.app\n", made]] && !bloodcast_around(NULL, 0));
    g_target = 602, g_trusted = false;
    bloodcast_ask_around();
    within(3, ^bool { return bloodcast_around(NULL, 0) > 0; });
    expect("too little room only tells how much there is, and another app behind asks anew", [around() hasPrefix:@"0\t5\n"]);

    const char *path = made.fileSystemRepresentation;
    one.finishedLaunching = NO;
    expect("an app that still starts is not hidden", !bloodcast_hide_app(BYTES(path)) && !one.hidden);
    one.finishedLaunching = YES;
    expect("one that runs is, once, and no other", bloodcast_hide_app(BYTES(path)) == 1 && !bloodcast_hide_app(BYTES(path)) && !other.hidden);
    expect("one that is started again is asked to quit", bloodcast_restart_app(BYTES(path)) == 1 && one.asked == 1 && !other.asked);
    expect("is not opened while it runs", !within(0.6, ^bool { return g_opened.count > 0; }) && bloodcast_busy());
    g_running = @[other];
    expect("and is once it is gone", within(2, ^bool { return [g_opened.lastObject isEqualToString:made]; }) && !g_restarting);

    // A second copy of it, in another folder.
    MadeUpApp *copy = app(604, @"/elsewhere/Made Up.app");
    one.hidden = NO, g_running = @[copy, one];
    expect("a second copy of an app stays as it is", bloodcast_hide_app(BYTES(path)) == 1 && !copy.hidden && bloodcast_quit_app(BYTES(path)) == 1 && !copy.asked);
    [g_opened removeAllObjects];
    expect("and does not keep the other from being started again", bloodcast_restart_app(BYTES(path)) == 1 && !copy.asked);
    g_running = @[copy];
    expect("once that one is over", within(2, ^bool { return [g_opened.lastObject isEqualToString:made]; }) && !g_restarting);
    expect("one that was moved while it runs is found by its name", bloodcast_quit_app(BYTES(path)) == 1 && copy.asked == 1);

    expect("nothing is opened that is gone, or that no app takes", !bloodcast_open(0, BYTES("/no/such/file")) && !bloodcast_open(0, BYTES("no-such-scheme-at-all:x")) && !bloodcast_open(0, NULL, 0));
    g_refuses = [NSError errorWithDomain:NSCocoaErrorDomain code:1 userInfo:nil];
    const uint64_t run = bloodcast_open(0, BYTES(path));
    within(2, ^bool { return (g_failure = bloodcast_run_failure()) != 0; });
    expect("what macOS could not open is told once, by its number", run && g_failure == run * 256 + 1 && !bloodcast_run_failure() && !g_under_way);
    const uint64_t with = bloodcast_open_with(BYTES("https://example.org/a"), BYTES(path));
    within(2, ^bool { return (g_failure = bloodcast_run_failure()) != 0; });
    expect("so is what a chosen app did not open", with > run && g_failure == with * 256 + 1 && !bloodcast_run_failure() && !g_under_way && [g_opened.lastObject isEqualToString:@"a in Made Up.app"]);
    g_refuses = nil;
    expect("one that is opened is no failure", bloodcast_open_with(BYTES("https://example.org/a"), BYTES(path)) > with && !within(0.1, ^bool { return bloodcast_run_failure() != 0; }));
    expect("nor is one that is gone opened", !bloodcast_open_with(BYTES("/no/such/file"), BYTES(path)) && !bloodcast_open_with(BYTES("https://example.org/a"), BYTES("/no/such.app")));
    for (int i = 1; i <= 20; i++) note_failure((uint64_t)i, 300);
    expect("many failures keep their order", bloodcast_run_failure() == 256 + 44 && bloodcast_run_failure() == 2 * 256 + 44);
    while (bloodcast_run_failure()) {}
    [NSFileManager.defaultManager removeItemAtPath:made.stringByDeletingLastPathComponent error:nil];
}

static void check_menus(void) {
    NSMenu *bar = [[NSMenu alloc] initWithTitle:@""];
    NSMenuItem *top = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    top.submenu = [[NSMenu alloc] initWithTitle:@""];
    [top.submenu addItemWithTitle:@"Quit" action:nil keyEquivalent:@""];
    NSApp.mainMenu = bar;
    const char *rows = "4\t44\t1\tSettings\n\n5\t0\t0\tAbout\n", *help = "6\t0\t0\tGuide\n", *icon = "7\t0\t0\tOpen\n";
    bloodcast_set_menus(BYTES(rows), BYTES(help), BYTES(icon));
    bloodcast_set_menus(BYTES(rows), BYTES(help), BYTES(icon));
    bloodcast_words(BYTES("Undo\tZur\u00fcck\n"), 0, BYTES("de"));
    bloodcast_set_menus(BYTES(rows), BYTES(help), BYTES(icon));
    NSMenuItem *settings = top.submenu.itemArray.firstObject;
    expect("the rows are in the app menu once, in another language too, before those of macOS", top.submenu.numberOfItems == 4 && top.submenu.itemArray[1].separatorItem && [top.submenu.itemArray[3].title isEqualToString:@"Quit"]);
    expect("with their keys", [settings.keyEquivalent isEqualToString:@","] && settings.keyEquivalentModifierMask == NSEventModifierFlagCommand);
    expect("one that is chosen is told once", bloodcast_menu_press(5) && bloodcast_menu_choice() == 5 && !bloodcast_menu_choice());
    expect("so is one behind the icon", bloodcast_menu_press(7) && bloodcast_menu_choice() == 7 && !bloodcast_menu_press(99));
}

// What the Bloodcast before this one left in the memory of both.
static void check_handover(void) {
    char name[32];
    snprintf(name, sizeof name, "/bloodcast.t%d", getpid());
    g_arguments = @[@"bloodcast"];
    expect("a new start that fails is left for an hour", !gave_up() && bloodcast_renew((const uint8_t *)"", 0) == 0 && gave_up());
    g_gave_up -= TRY_AGAIN_NS;
    expect("and tried again after it", !gave_up());
    expect("a start like any other took over from nobody", bloodcast_renewed() == 0 && !bloodcast_carried(NULL, 0));
    g_arguments = @[@"bloodcast", FRESH, @(name)];
    expect("one whose old one is gone goes as well", bloodcast_renewed() == 2);
    pid_t old;
    posix_spawn(&old, "/usr/bin/true", NULL, NULL, (char *[]){"true", NULL}, NULL);
    waitpid(old, NULL, 0);
    for (int turn = 0; turn < 2; turn++) {
        const int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
        const size_t size = sizeof(struct handover) + 10;
        ftruncate(fd, (off_t)size);
        struct handover *h = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        *h = (struct handover){ .state = turn ? 0 : 2, .old = old, .length = 4, .pictures = 6, .reopened = 1, .link = "bloodcast://x" };
        memcpy(h + 1, "keeppixels", 10);
        const uint64_t renewed = bloodcast_renewed();
        if (!turn) expect("one that came too late goes", renewed == 2);
        else expect("one in time stays", renewed == 1 && h->state == 1);
        munmap(h, size);
    }
    // The longest text that a link is heard for, in letters of four bytes.
    char link[sizeof "bloodcast://search?text=" + 12 * 500] = "bloodcast://search?text=";
    for (int i = 0; i < 500; i++) strcat(link, "%F0%9F%8E%B2");
    struct handover left;
    strlcpy(left.link, link, sizeof left.link);
    expect("a link has room for all that is heard of it", !strcmp(left.link, link));
    uint8_t out[16] = "";
    expect("it was opened meanwhile, with a link", bloodcast_reopened() && !bloodcast_reopened() && bloodcast_wanted(out, sizeof out) == 13 && !memcmp(out, "bloodcast://x", 13) && !bloodcast_wanted(out, sizeof out));
    expect("too little room only tells how much there is", bloodcast_carried(out, 3) == 4);
    expect("all of it is carried over, once", bloodcast_carried(out, sizeof out) == 4 && !memcmp(out, "keep", 4) && [g_unpacked isEqualToString:@"pixels"] && !bloodcast_carried(out, sizeof out));
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        Class workspace = object_getClass(NSWorkspace.sharedWorkspace);
        class_replaceMethod(workspace, @selector(frontmostApplication), (IMP)front, "@@:");
        class_replaceMethod(workspace, @selector(runningApplications), (IMP)running, "@@:");
        class_replaceMethod(workspace, @selector(openApplicationAtURL:configuration:completionHandler:), (IMP)opens, "v@:@@@?");
        class_replaceMethod(workspace, @selector(openURL:configuration:completionHandler:), (IMP)opens, "v@:@@@?");
        class_replaceMethod(workspace, @selector(openURLs:withApplicationAtURL:configuration:completionHandler:), (IMP)opens_with, "v@:@@@@?");
        class_replaceMethod(object_getClass(NSPasteboard.class), @selector(generalPasteboard), (IMP)board, "@@:");
        class_replaceMethod(object_getClass(NSProcessInfo.processInfo), @selector(arguments), (IMP)arguments, "@@:");
        class_replaceMethod(NSWindow.class, @selector(orderFrontRegardless), (IMP)nothing, "v@:");
        g_board = [NSPasteboard pasteboardWithUniqueName];
        g_keys_sent = [NSMutableArray array], g_opened = [NSMutableArray array];
        g_running = @[];
        check_clipboard();
        expect("names that the disk takes for one have one key", [key_of("STRASSE") isEqualToString:key_of("Straße")] && [key_of("e\xCC\x81") isEqualToString:key_of("É")] && ![key_of("a") isEqualToString:key_of("ä")]);
        check_pasting();
    check_told();
        check_apps();
        check_menus();
        check_handover();
        [g_board releaseGlobally];
    }
    return failed != 0;
}
