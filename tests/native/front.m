// Checks which app is meant when a message of macOS, Bloodcast itself or nothing is in front, and by which names a copy is known.
// The apps, the windows and the clipboard are made up.
#import "../../native/mac/shared.h"
#import <ApplicationServices/ApplicationServices.h>
#include <objc/runtime.h>
#include "stand_ins.inc"

uint64_t bloodcast_front_app(uint64_t remember, uint8_t *out, size_t cap);
uint64_t bloodcast_copied_in(uint8_t *out, size_t cap);
uint64_t bloodcast_target_stays(void);
uint64_t bloodcast_target_covered(void);

@interface MadeUpApp : NSObject
@property(nonatomic) pid_t processIdentifier;
@property(nonatomic) NSString *bundleIdentifier, *localizedName;
@property(nonatomic) NSURL *bundleURL;
@property(nonatomic, getter=isTerminated) BOOL terminated;
@property(nonatomic, getter=isHidden) BOOL hidden;
@property(nonatomic) NSApplicationActivationPolicy activationPolicy;
@end
@implementation MadeUpApp
@end

static NSMutableDictionary<NSNumber *, MadeUpApp *> *g_apps;
static MadeUpApp *g_front;
static NSPasteboard *g_board;
static bool g_flow_done;
// The windows on the screen, from the top: whose, how high they float, how wide and how clear they are.
static NSArray<NSArray<NSNumber *> *> *g_screen;

bool bloodcast_flow_done(void) { return g_flow_done; }
static id in_front(id self, SEL name) { (void)self, (void)name; return g_front; }
static id with_number(id self, SEL name, pid_t pid) { (void)self, (void)name; return g_apps[@(pid)]; }
static NSPasteboard *made_up(id self, SEL name) { (void)self, (void)name; return g_board; }
CFArrayRef CGWindowListCopyWindowInfo(CGWindowListOption option, CGWindowID above) {
    (void)option, (void)above;
    NSMutableArray *all = [NSMutableArray array];
    for (NSArray<NSNumber *> *w in g_screen) [all addObject:@{
        (__bridge NSString *)kCGWindowOwnerPID: w[0], (__bridge NSString *)kCGWindowLayer: w[1], (__bridge NSString *)kCGWindowAlpha: w[3],
        (__bridge NSString *)kCGWindowBounds: CFBridgingRelease(CGRectCreateDictionaryRepresentation(CGRectMake(0, 0, w[2].doubleValue, 300))),
    }];
    return CFBridgingRetain(all);
}

static MadeUpApp *app(pid_t pid, NSString *identifier, NSString *name, NSString *path) {
    MadeUpApp *a = [MadeUpApp new];
    a.processIdentifier = pid, a.bundleIdentifier = identifier, a.localizedName = name;
    a.bundleURL = path ? [NSURL fileURLWithPath:path] : nil;
    return g_apps[@(pid)] = a;
}
static void go_to(MadeUpApp *a) {
    g_front = a;
    [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:NSWorkspaceDidActivateApplicationNotification object:nil userInfo:@{NSWorkspaceApplicationKey: a}];
}
static NSString *said(uint64_t (*from)(uint8_t *, size_t)) {
    static uint8_t out[32000];
    return bloodcast_text_of(out, from(out, sizeof out));
}
static uint64_t opened_over(uint8_t *out, size_t cap) { return bloodcast_front_app(1, out, cap); }
static NSArray<NSString *> *copied_in(void) { return [said(bloodcast_copied_in) componentsSeparatedByString:@"\n"]; }
static void expect(const char *what, bool ok) {
    if (ok) return;
    fprintf(stderr, "front: FAILED %s\n", what);
    [g_board releaseGlobally];
    exit(1);
}

int main(void) {
    @autoreleasepool {
        g_apps = [NSMutableDictionary dictionary];
        g_board = [NSPasteboard pasteboardWithUniqueName];
        class_replaceMethod(object_getClass(NSPasteboard.class), @selector(generalPasteboard), (IMP)made_up, "@@:");
        class_replaceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(frontmostApplication), (IMP)in_front, "@@:");
        class_replaceMethod(object_getClass(NSRunningApplication.class), @selector(runningApplicationWithProcessIdentifier:), (IMP)with_number, "@@:i");

        MadeUpApp *notes = app(90000001, @"com.apple.Notes", @"Notes", nil), *finder = app(90000002, @"com.apple.finder", @"Finder", nil), *own = app(getpid(), @"io.github.chloevpin.bloodcast", @"Bloodcast", nil);
        MadeUpApp *opener = app(90000003, @"org.example.opener", @"Opener", nil), *login = app(90000004, @"com.apple.loginwindow", @"loginwindow", nil);
        opener.activationPolicy = own.activationPolicy = NSApplicationActivationPolicyAccessory;
        NSArray *over_notes = @[@[@(getpid()), @3, @700, @1], @[@(notes.processIdentifier), @0, @1, @1], @[@(opener.processIdentifier), @0, @500, @1], @[@(notes.processIdentifier), @0, @500, @1]];

        // Started by a link, nobody knows yet where the user was.
        g_front = own;
        g_screen = over_notes;
        bloodcast_follow_front();
        expect("the app behind is the one with the first real window", [said(opened_over) isEqual:@"Notes"] && bloodcast_target_covered());
        g_screen = @[@[@(notes.processIdentifier), @0, @500, @0], @[@(getpid()), @0, @500, @1], @[@(notes.processIdentifier), @0, @500, @1]];
        expect("none is behind our own Settings", [said(opened_over) isEqual:@""] && !bloodcast_target());
        g_screen = @[];
        expect("and none on an empty desktop", [said(opened_over) isEqual:@""] && !bloodcast_target());

        go_to(notes);
        expect("the app in front is meant", [said(opened_over) isEqual:@"Notes"] && bloodcast_target() == notes.processIdentifier && !bloodcast_target_covered());
        for (NSString *message in @[@"com.apple.UserNotificationCenter", @"com.apple.SecurityAgent", @"com.apple.coreservices.uiagent"]) {
            g_screen = @[];
            go_to(notes);
            go_to(app(90000005, message, @"Message", nil));
            expect("behind a message it is still meant", [said(opened_over) isEqual:@"Notes"] && bloodcast_target_covered() && bloodcast_target_stays());
            expect("and a copy is from it", [copied_in()[0] isEqual:@"Notes"]);
        }

        go_to(finder);
        go_to(opener);
        go_to(own);
        g_screen = over_notes;
        expect("an app without a window is meant too, and not the one that opened the link", [said(opened_over) isEqual:@"Finder"]);
        finder.hidden = YES;
        expect("but not one that is hidden", [said(opened_over) isEqual:@"Notes"]);
        finder.hidden = NO;
        go_to(notes);
        notes.terminated = YES;
        go_to(login);
        expect("nothing is when the app ended", [said(opened_over) isEqual:@""] && !bloodcast_target());
        notes.terminated = NO;

        go_to(notes);
        said(opened_over);
        go_to(own);
        expect("Bloodcast in front is no other app", bloodcast_target_stays());
        g_flow_done = true;
        expect("back from Settings the app from before counts", [said(opened_over) isEqual:@""] && bloodcast_target() == notes.processIdentifier);
        g_flow_done = false;
        go_to(finder);
        expect("the user went to another app", !bloodcast_target_stays());

        // What the apps for passwords are called on a Mac in another language.
        MadeUpApp *passwords = app(90000006, @"com.apple.Passwords", @"Parole", @"/System/Applications/Passwords.app");
        MadeUpApp *helper = app(90000007, @"com.apple.Passwords.MenuBarExtra", @"Extra", @"/System/Applications/Passwords.app/Contents/Library/LoginItems/PasswordsMenuBarExtra.app");
        MadeUpApp *keys = app(90000008, @"com.apple.keychainaccess", @"Acces portchei", @"/System/Library/CoreServices/Applications/Keychain Access.app");
        go_to(passwords);
        NSArray *names = copied_in();
        expect("a copy has the name that is shown, and all others", [names[0] isEqual:@"Parole"] && [names containsObject:@"Passwords"] && [names containsObject:@"com.apple.Passwords"] && [names containsObject:@"Passwörter"] && [names containsObject:@"密码"]);
        go_to(app(90000005, @"com.apple.SecurityAgent", @"SecurityAgent", nil));
        expect("also when macOS had to ask for the password first", [copied_in() containsObject:@"Passwords"]);
        go_to(finder);
        names = copied_in();
        expect("one from the app that was left just now may be from there", [names[0] isEqual:@"Finder"] && [names containsObject:@"Passwords"]);
        [NSThread sleepForTimeInterval:1.1];
        expect("but not later", ![copied_in() containsObject:@"Passwords"]);
        go_to(helper);
        expect("a helper is the app that it is in", [copied_in() containsObject:@"Passwords"]);
        go_to(keys);
        go_to(own);
        names = copied_in();
        expect("behind the palette nobody can say, but it may be from there", [names[0] isEqual:@""] && [names containsObject:@"Keychain Access"]);

        [g_board clearContents];
        [g_board setString:@"from afar" forType:NSPasteboardTypeString];
        [g_board setData:NSData.data forType:@"com.apple.is-remote-clipboard"];
        go_to(finder);
        expect("a copy from another device is from no app here", [said(bloodcast_copied_in) isEqual:@""]);
        [g_board releaseGlobally];
    }
    puts("front ok");
}
