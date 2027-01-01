// The parts of Bloodcast that need macOS directly: Liquid Glass controls, opening things, running
// commands, the clipboard and its privacy marks, pasting, shortcuts, the login item and the screen lock.
#import "shared.h"
#import <Carbon/Carbon.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <crt_externs.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <malloc/malloc.h>
#include <math.h>
#include <objc/runtime.h>
#include <os/lock.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "input_source.inc"
#include "date_words.inc"


// Whether the palette is light.
static BOOL g_light;

#define LOOK_FADE 0.30
// Until when the words of the palette keep the look they had.
static CFTimeInterval g_words_wait;

static void fade_layer(CALayer *l) {
    if (!l) return;
    CATransition *t = [CATransition animation];
    t.type = kCATransitionFade;
    t.duration = LOOK_FADE;
    t.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    [l addAnimation:t forKey:@"look"];
}

// Lets every window that shows fade into its other look. It has to be told before the first of them changes. The words of the
// palette are no part of such a fade, as Metal draws them: they go, change while nobody sees them, and come back.
static void fade_looks(void) {
    // It is told before and after each change.
    static CFTimeInterval until;
    if (CACurrentMediaTime() < until) return;
    until = CACurrentMediaTime() + 0.05;
    NSWindow *palette = bloodcast_palette_window();
    for (NSWindow *w in NSApp.windows) {
        if (!w.visible) continue;
        if (w != palette) { fade_layer(w.contentView.superview.layer ?: w.contentView.layer); continue; }
        for (NSView *v in w.contentView.subviews) {
            if (![v.layer isKindOfClass:CAMetalLayer.class]) { fade_layer(v.layer); continue; }
            CAKeyframeAnimation *k = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
            k.values = @[@1, @0, @0, @1];
            k.keyTimes = @[@0, @0.38, @0.55, @1];
            k.duration = LOOK_FADE;
            [v.layer addAnimation:k forKey:@"look"];
            g_words_wait = CACurrentMediaTime() + LOOK_FADE * 0.38;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(LOOK_FADE * 0.39 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); });
        }
    }
}

@interface BloodcastLooks : NSObject
@end
@implementation BloodcastLooks
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)o change:(NSDictionary *)change context:(void *)c { fade_looks(); bloodcast_wake_loop(); }
@end


// Every window goes by the app: the palette's glass, Settings, menus, alerts and what is told at the bottom of the screen.
uint64_t bloodcast_appear(uint64_t how) {
    static uint64_t last = 0;
    static BloodcastLooks *looks;
    if (!looks) {
        looks = [BloodcastLooks new];
        [NSApp addObserver:looks forKeyPath:@"effectiveAppearance" options:NSKeyValueObservingOptionPrior context:NULL];
    }
    if (how != last) {
        last = how;
        NSApp.appearance = how ? [NSAppearance appearanceNamed:how == 1 ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua] : nil;
    }
    g_light = ![[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
    static BOOL glass, words;
    if (glass != g_light) {
        glass = g_light;
        // The glass does not wait for the words.
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        bloodcast_glass_light(g_light);
        bloodcast_switches_look(g_light);
        [CATransaction commit];
    }
    if (CACurrentMediaTime() >= g_words_wait) words = g_light;
    return words;
}

NSScreen *bloodcast_pointed_screen(void) {
    NSPoint at = NSEvent.mouseLocation;
    for (NSScreen *s in NSScreen.screens) if (NSMouseInRect(at, s.frame, NO)) return s;
    return NSScreen.mainScreen;
}

NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) {
    return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding];
}

// Writes `text` as UTF-8. Returns the byte count, or 0 when there is none or it does not fit.
uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (!d || d.length > cap) return 0;
    memcpy(out, d.bytes, d.length);
    return d.length;
}

// Writes what two file names have in common when the disk takes one for the other: "Straße" and "STRASSE", or
// letters with their marks apart. Returns its length.
uint64_t bloodcast_name_key(const uint8_t *name, size_t len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSMutableString *m = [bloodcast_text_of(name, len).decomposedStringWithCanonicalMapping mutableCopy];
        if (!m) return 0;
        CFStringFold((__bridge CFMutableStringRef)m, kCFCompareCaseInsensitive, NULL);
        return bloodcast_put_text(m.precomposedStringWithCanonicalMapping, out, cap);
    }
}

// Has VoiceOver say `text`, once it is done with what the user typed.
void bloodcast_announce(const uint8_t *text, size_t len) {
    @autoreleasepool {
        NSWindow *w = bloodcast_palette_window();
        NSString *t = bloodcast_text_of(text, len);
        if (w && t) NSAccessibilityPostNotificationWithUserInfo(w, NSAccessibilityAnnouncementRequestedNotification, @{NSAccessibilityAnnouncementKey: t, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityMedium)});
    }
}

uint64_t bloodcast_less_motion(void) { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }
uint64_t bloodcast_more_contrast(void) { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast; }

// What `bloodcast_tell` shows.
static NSPanel *g_tell;

// Has macOS load what it otherwise loads with the first letter, which then waits for the disk: up to a fifth of a second after a
// rest. The library is that of the writing tools, which every field of text asks for, and the data that of the languages of the
// keyboard. Nothing is lost where they are missing or elsewhere.
static void letters_ahead(void) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            (void)dlopen("/System/Library/PrivateFrameworks/WritingToolsUI.framework/WritingToolsUI", RTLD_LAZY);
            (void)[[NSLocale localeWithLocaleIdentifier:NSLocale.preferredLanguages.firstObject ?: @"en"] objectForKey:NSLocaleExemplarCharacterSet];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            // macOS remembers the answer. It may only be asked here.
            id source = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
            if (source) (void)TISGetInputSourceProperty((__bridge TISInputSourceRef)source, kTISPropertyInputSourceLanguages);
        });
    });
}

// Shows the palette, which has its first picture already. Its glass is there at once, and the words fade in while they
// rise the last few points. macOS moves them by itself, so nothing that keeps Bloodcast busy can hold them up. Keys
// reach it from the start, and hiding never waits for anything. What was still told near the bottom of the screen would
// lie over it.
void bloodcast_arrive(void) {
    static bool warm;
    const bool first = !warm;
    bool moves = warm && !bloodcast_less_motion(), rises = true;
    [g_tell close];
    g_tell = nil;
    NSWindow *w = bloodcast_palette_window();
    if (!w || w.visible) return;
    // The first window of a program can keep macOS busy for a moment right after it came up. A fade would stand still
    // halfway then, so after a rest the palette is there at once.
    warm = true;
    if (moves) {
        for (NSView *v in w.contentView.subviews) {
            const bool switches = v == bloodcast_switches_view();
            if (![v.layer isKindOfClass:CAMetalLayer.class] && !switches) continue;
            CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"], *rise = [CABasicAnimation animationWithKeyPath:@"transform.translation.y"];
            fade.fromValue = @0.4;
            rise.fromValue = @-5.0;
            CAAnimationGroup *both = [CAAnimationGroup animation];
            both.animations = rises || switches ? @[fade, rise] : @[fade];
            both.duration = 0.1;
            // Its first moment is held until it starts, or the whole picture shows for an instant before it.
            both.fillMode = kCAFillModeBackwards;
            both.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2 :0.9 :0.3 :1.0];
            [v.layer addAnimation:both forKey:@"arrive"];
            // The one above has the words on the glass, which stays where it is.
            rises = false;
        }
        // Before the window comes up, for the same reason.
        [CATransaction flush];
    }
    // On screen now, and not only after Bloodcast became the active app, which takes longer than all of this.
    [w orderFrontRegardless];
    [CATransaction flush];
    bloodcast_hold_keys();
    if (first) letters_ahead();
}

// Blood's loop has no autorelease pool of its own, so what AppKit hands out would stay until Bloodcast quits.
// Called once at the start of every turn, this lets go of the turn before. These two calls are what
// @autoreleasepool compiles to.
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);

// Without an AppKit window, thumbnail completions still need the main run loop.
void bloodcast_offscreen_turn(void) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
}

void bloodcast_turn(void) {
    static void *pool;
    if (pool) objc_autoreleasePoolPop(pool);
    pool = objc_autoreleasePoolPush();
}

// Gives back the memory of the hidden palette's frames, up to five pictures of the whole window, or with
// `rest` 0 makes room for them again before the next one is drawn. A Metal layer lets go of its frames when
// its size changes, and ignores an empty size.
void bloodcast_rest(uint64_t rest) {
    @autoreleasepool {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        for (NSView *v in bloodcast_palette_window().contentView.subviews) {
            if (![v.layer isKindOfClass:CAMetalLayer.class]) continue;
            CAMetalLayer *layer = (CAMetalLayer *)v.layer;
            CGFloat scale = layer.contentsScale;
            CGSize full = CGSizeMake(round(v.bounds.size.width * scale), round(v.bounds.size.height * scale));
            layer.drawableSize = rest || full.width < 1.0 || full.height < 1.0 ? CGSizeMake(1.0, 1.0) : full;
        }
        [CATransaction commit];
    }
    if (rest) bloodcast_films(NULL, 0, NULL, 0);
    if (rest) bloodcast_switches(NULL, 0, NULL, 0);
}

// How far local time is ahead of UTC, in seconds.
int64_t bloodcast_utc_offset(void) {
    // Whoever travels has another one meanwhile.
    [NSTimeZone resetSystemTimeZone];
    return (int64_t)NSTimeZone.localTimeZone.secondsFromGMT;
}

// The running instances of the app at `path`. macOS may report another path for an app than the one it was
// found under, so its identifier counts too, but never its name alone: another app can share that.
static NSArray<NSRunningApplication *> *running_at(NSString *path) {
    NSMutableArray *found = [NSMutableArray array];
    NSString *p = path.stringByResolvingSymlinksInPath;
    if (!p.length) return found;
    NSString *identifier = [NSBundle bundleWithPath:p].bundleIdentifier;
    NSMutableArray *alike = [NSMutableArray array];
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (app.terminated || app.activationPolicy != NSApplicationActivationPolicyRegular) continue;
        NSString *at = app.bundleURL.path.stringByResolvingSymlinksInPath;
        if ([at isEqualToString:p]) [found addObject:app];
        else if (identifier && [app.bundleIdentifier isEqualToString:identifier] && [at.lastPathComponent isEqualToString:p.lastPathComponent]) [alike addObject:app];
    }
    // One that was moved while it runs. Beside the one that is meant it is a second copy.
    return found.count ? found : alike;
}

// Asks the running app at `path` to quit; it can still show its save sheet. Returns how many instances were asked.
uint64_t bloodcast_quit_app(const uint8_t *path, size_t len) {
    uint64_t n = 0;
    for (NSRunningApplication *app in running_at(bloodcast_text_of(path, len))) if ([app terminate]) n++;
    return n;
}

// Hides the running app at `path`. Returns how many instances were in sight.
uint64_t bloodcast_hide_app(const uint8_t *path, size_t len) {
    uint64_t n = 0;
    for (NSRunningApplication *app in running_at(bloodcast_text_of(path, len))) {
        // One that is asked while it still starts takes itself for hidden, shows its windows all the same, and does not
        // listen any more.
        if (app.hidden || !app.finishedLaunching) continue;
        // It says no even when it does it.
        [app hide];
        n++;
    }
    return n;
}

// Selects a file in Finder. Returns 0 when it is gone.
uint64_t bloodcast_reveal(const uint8_t *path, size_t len) {
    NSString *s = bloodcast_text_of(path, len);
    if (!s.length || ![NSFileManager.defaultManager fileExistsAtPath:s]) return 0;
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:s]]];
    return 1;
}

// Runs that went wrong and that nobody has asked about yet, as run number * 256 + exit code. Only the
// main thread touches them.
#define MAX_FAILURES 16
static uint64_t g_failures[MAX_FAILURES];
static size_t g_failure_count;
static uint64_t g_runs;
// What is still under way: commands, openings and pastes. Only the main thread counts.
static int g_under_way;

static void note_failure(uint64_t run, int code) {
    if (g_failure_count < MAX_FAILURES) g_failures[g_failure_count++] = run * 256 + (uint64_t)(code & 255);
}

// The next run that went wrong, or 0.
uint64_t bloodcast_run_failure(void) {
    if (g_failure_count == 0) return 0;
    uint64_t first = g_failures[0];
    memmove(g_failures, g_failures + 1, --g_failure_count * sizeof *g_failures);
    return first;
}

// Counts an opening as under way, and returns what ends it and notes when it went wrong.
static void (^once_opened(uint64_t run))(NSRunningApplication *, NSError *) {
    g_under_way++;
    return ^(NSRunningApplication *app, NSError *error) {
        (void)app;
        dispatch_async(dispatch_get_main_queue(), ^{
            g_under_way--;
            if (error) note_failure(run, 1);
        });
    };
}

// Opens a file, folder or app when `what` is an absolute path, else a link, and `as_text` in the user's
// text editor. This goes on in the background: it returns a run number at once, or 0 when the file is
// gone or no app takes such links.
uint64_t bloodcast_open(uint64_t as_text, const uint8_t *what, size_t len) {
    NSString *s = bloodcast_text_of(what, len);
    if (!s.length) return 0;
    NSWorkspace *ws = NSWorkspace.sharedWorkspace;
    NSURL *url = [s hasPrefix:@"/"] ? [NSURL fileURLWithPath:s] : [NSURL URLWithString:s];
    if (!url) return 0;
    if (url.isFileURL ? ![NSFileManager.defaultManager fileExistsAtPath:url.path] : ![ws URLForApplicationToOpenURL:url]) return 0;
    uint64_t run = ++g_runs;
    void (^done)(NSRunningApplication *, NSError *) = once_opened(run);
    NSWorkspaceOpenConfiguration *how = [NSWorkspaceOpenConfiguration configuration];
    NSURL *editor = as_text ? [ws URLForApplicationToOpenContentType:UTTypePlainText] : nil;
    if (editor) [ws openURLs:@[url] withApplicationAtURL:editor configuration:how completionHandler:done];
    else if (url.isFileURL && [url.pathExtension isEqualToString:@"app"]) [ws openApplicationAtURL:url configuration:how completionHandler:done];
    else [ws openURL:url configuration:how completionHandler:done];
    return run;
}

// Opens the file at `path`, or a link, in the app at `app`. Returns a run number at once, or 0 when either is gone.
uint64_t bloodcast_open_with(const uint8_t *path, size_t len, const uint8_t *app, size_t app_len) {
    NSString *what = bloodcast_text_of(path, len);
    NSURL *file = [what hasPrefix:@"/"] ? [NSURL fileURLWithPath:what] : [NSURL URLWithString:what], *with = [NSURL fileURLWithPath:bloodcast_text_of(app, app_len)];
    if (!file || (file.fileURL && ![file checkResourceIsReachableAndReturnError:nil]) || ![with checkResourceIsReachableAndReturnError:nil]) return 0;
    uint64_t run = ++g_runs;
    [NSWorkspace.sharedWorkspace openURLs:@[file] withApplicationAtURL:with configuration:NSWorkspaceOpenConfiguration.configuration completionHandler:once_opened(run)];
    return run;
}

static int g_restarting;

// Opens the app at `path` once those that were `asked` to quit run no more. After `left` more looks it stays closed, or open.
static void open_once_over(NSString *path, NSArray<NSRunningApplication *> *asked, int left) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        bool runs = false;
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) runs |= !app.terminated && [asked containsObject:app];
        if (runs && left > 0) { open_once_over(path, asked, left - 1); return; }
        g_restarting--;
        NSData *what = [path dataUsingEncoding:NSUTF8StringEncoding];
        if (!runs) bloodcast_open(0, what.bytes, what.length);
    });
}

// Quits the running app at `path` and opens it again. When it asks about unsaved work and gets no answer for a minute,
// it just stays. Returns how many instances were asked.
uint64_t bloodcast_restart_app(const uint8_t *path, size_t len) {
    NSArray *asked = running_at(bloodcast_text_of(path, len));
    uint64_t n = bloodcast_quit_app(path, len);
    if (!n) return 0;
    g_restarting++;
    open_once_over(bloodcast_text_of(path, len), asked, 240);
    return n;
}

// Every app can be asked to quit here.
uint64_t bloodcast_end_app(uint64_t anew, const uint8_t *path, size_t len) { return 0; }

#include "runs.inc"

// The clipboard's change count, negative while its owner marks the content as secret or temporary (the
// nspasteboard.org types password managers set, and the older ones that some apps still use). An app may add
// its mark a moment after the text, and the count stays the same then: only the sign flips.
int64_t bloodcast_clipboard_stamp(void) {
    int64_t lent = bloodcast_lent_stamp();
    if (lent) return lent;
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    int64_t count = (int64_t)pb.changeCount + 1;
    long long now, was;
    if (sscanf([pb stringForType:BloodcastPutBack].UTF8String ?: "", "%lld %lld", &now, &was) == 2 && now == count) count = llabs(was);
    NSArray *marks = @[@"org.nspasteboard.ConcealedType", @"org.nspasteboard.TransientType",
                       @"org.nspasteboard.AutoGeneratedType", @"com.agilebits.onepassword",
                       @"net.antelle.keeweb", @"de.petermaurer.TransientPasteboardType", @"com.typeit4me.clipping", @"Pasteboard generator type"];
    return [pb availableTypeFromArray:marks] ? -count : count;
}

// Marks what Bloodcast just copied as a secret, so that apps that keep copies leave it alone.
void bloodcast_mark_secret(void) {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb addTypes:@[@"org.nspasteboard.ConcealedType"] owner:nil];
    [pb setData:NSData.data forType:@"org.nspasteboard.ConcealedType"];
}

// Whether macOS refuses to let this app read the clipboard.
uint64_t bloodcast_clipboard_denied(void) {
    if (@available(macOS 15.4, *)) return NSPasteboard.generalPasteboard.accessBehavior == NSPasteboardAccessBehaviorAlwaysDeny;
    return 0;
}

// Locks the screen at once. macOS has no public call for this, so it is looked up at run time. It
// answers 0 when it worked, and starts out from EINVAL. Returns 1 only then.
uint64_t bloodcast_lock_screen(void) {
    void *lib = dlopen("/System/Library/PrivateFrameworks/login.framework/Versions/Current/login", RTLD_LAZY);
    int (*lock)(void) = lib ? (int (*)(void))dlsym(lib, "SACLockScreenImmediate") : NULL;
    return lock && lock() == 0 ? 1 : 0;
}

// Whether Bloodcast opens at login: 0 no, 1 yes, 2 once allowed in System Settings, 3 not possible,
// because it does not run from an app bundle, 4 not before it was moved to Applications.
uint64_t bloodcast_login_item(void) {
    if (!NSBundle.mainBundle.bundleIdentifier) return 3;
    if (bloodcast_made_up_place(NSBundle.mainBundle.bundleURL)) return 4;
    switch (SMAppService.mainAppService.status) {
        case SMAppServiceStatusEnabled: return 1;
        case SMAppServiceStatusRequiresApproval: return 2;
        default: return 0;
    }
}

// Turns opening at login on or off, and returns the state after it.
uint64_t bloodcast_set_login_item(uint64_t on) {
    uint64_t now = bloodcast_login_item();
    if (now >= 3) return now;
    if (on) [SMAppService.mainAppService registerAndReturnError:nil];
    else [SMAppService.mainAppService unregisterAndReturnError:nil];
    now = bloodcast_login_item();
    if (now == 2) bloodcast_allow(3);
    return now;
}

// Writes the app's version, or nothing outside an app bundle.
uint64_t bloodcast_app_name(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSString *name = bloodcast_shown_name(bloodcast_text_of(path, len));
        // Finder can be set to show the ending.
        return bloodcast_put_text([name.pathExtension isEqualToString:@"app"] ? name.stringByDeletingPathExtension : name, out, cap);
    }
}

static void bloodcast_words_changed(void);
#include "../told.h"
#include "../words.inc"
#include "direction.inc"

// Where the languages are, and the ones macOS is set to. For an app, macOS puts first what was chosen for it alone.
uint64_t bloodcast_tongues(uint8_t *out, size_t cap) {
    NSString *folder = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"languages"] ?: @"";
    return bloodcast_put_text([NSString stringWithFormat:@"%@\n%@", folder, [NSLocale.preferredLanguages componentsJoinedByString:@" "]], out, cap);
}

uint64_t bloodcast_version(uint8_t *out, size_t cap) {
    return bloodcast_put_text([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"], out, cap);
}

// macOS 27.3 lets people allow an app to control only some others, and gave the question "which?" these
// names. They are looked up at run time, because releases may be built with an older SDK.
static NSString *ax_name(const char *name) {
    CFStringRef *at = (CFStringRef *)dlsym(RTLD_DEFAULT, name);
    return at ? (__bridge NSString *)*at : nil;
}

// Whether macOS lets Bloodcast control the app with this bundle identifier, or every app for nil.
static bool trusted(NSString *app, bool ask) {
    NSMutableDictionary *options = [@{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @(ask)} mutableCopy];
    NSString *which = ax_name("kAXTrustedCheckOptionTargetBundleIdentifier"), *every = ax_name("kAXTrustedCheckTargetAllApplications");
    if (which && every) options[which] = app ?: every;
    return AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
}

// Where macOS lets Bloodcast press keys: 0 nowhere, 1 in some apps, 2 in all.
uint64_t bloodcast_paste_rights(void) {
    return trusted(nil, false) ? 2 : AXIsProcessTrusted() ? 1 : 0;
}

static bool can_paste_into(pid_t target) {
    if (target <= 0) return false;
    if (trusted(nil, false)) return true;
    NSString *app = [NSRunningApplication runningApplicationWithProcessIdentifier:target].bundleIdentifier;
    return app && trusted(app, false);
}

// Whether macOS lets Bloodcast press keys in the app remembered by `bloodcast_front_app`. There is none
// when Bloodcast was opened from Applications.
uint64_t bloodcast_can_paste(void) { return can_paste_into((pid_t)bloodcast_target()); }

// The answer to `bloodcast_ask_around`, until it is taken, and the paste target it is about, 0 before the first.
static os_unfair_lock g_around_lock = OS_UNFAIR_LOCK_INIT;
static NSString *g_around;
static bool g_asking;
static pid_t g_asked_over;

// Finds out in the background whether Bloodcast may paste into the app remembered by `bloodcast_front_app`, what it
// may do with windows, and which apps run. macOS takes longer over that than over showing the palette. The answer
// comes through `bloodcast_around`.
void bloodcast_ask_around(void) {
    pid_t target = (pid_t)bloodcast_target();
    static uint64_t asked;
    os_unfair_lock_lock(&g_around_lock);
    bool known = g_asked_over == target && (g_asking || g_around);
    uint64_t mine = known ? 0 : ++asked;
    if (!known) { g_asked_over = target; g_asking = true; g_around = nil; }
    os_unfair_lock_unlock(&g_around_lock);
    if (known) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        @autoreleasepool {
            NSMutableString *all = [NSMutableString stringWithFormat:@"%d\t%llu\n", can_paste_into(target), bloodcast_window_powers()];
            for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
                NSString *path = app.bundleURL.path;
                if (path && app.activationPolicy == NSApplicationActivationPolicyRegular) [all appendFormat:@"%@\n", path];
            }
            os_unfair_lock_lock(&g_around_lock);
            if (mine == asked) { g_around = all; g_asking = false; }
            os_unfair_lock_unlock(&g_around_lock);
            dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); });
        }
    });
}

// Writes that answer, once: a line with 1 when Bloodcast may paste, else 0, a tab and `bloodcast_window_powers`, then
// the bundle path of each running app. Returns the length, or 0 while there is nothing new. When `out` is too small it only returns the length.
uint64_t bloodcast_around(uint8_t *out, size_t cap) {
    os_unfair_lock_lock(&g_around_lock);
    NSString *all = g_around;
    size_t need = [all lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (need <= cap) g_around = nil;
    os_unfair_lock_unlock(&g_around_lock);
    return need > cap ? need : bloodcast_put_text(all, out, cap);
}

// Loads in the background what the first picture needs, while the main thread makes the window: the graphics driver
// and the letters, in the sizes of view.blood.
void bloodcast_hurry(void) {
    dispatch_queue_t q = dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0);
    dispatch_async(q, ^{ @autoreleasepool { (void)[MTLCreateSystemDefaultDevice() newCommandQueue]; } });
    dispatch_async(q, ^{
        @autoreleasepool {
            static const struct { CGFloat pt; int role; } kinds[] = {{20, TYPE_TEXT}, {13, TYPE_TEXT}, {13, TYPE_TITLE}, {12, TYPE_NOTE}, {12, TYPE_TITLE}, {11, TYPE_KEY}, {11, TYPE_LABEL}};
            uint8_t px[64 * 32];
            CGContextRef c = CGBitmapContextCreate(px, 64, 32, 8, 64, NULL, (CGBitmapInfo)kCGImageAlphaOnly);
            for (size_t i = 0; c && i < sizeof kinds / sizeof *kinds; i++) {
                NSDictionary *how = @{NSFontAttributeName: bloodcast_font(kinds[i].pt, kinds[i].role)};
                CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)[[NSAttributedString alloc] initWithString:@"Bloodcast" attributes:how]);
                CGContextSetTextPosition(c, 2, 8);
                CTLineDraw(line, c);
                CFRelease(line);
            }
            CGContextRelease(c);
        }
    });
}

// Whether an app is only on the page of a permission once the user has added it with the + there. It is so since 27.3.
bool bloodcast_added_by_hand(void) { return ax_name("kAXTrustedCheckTargetAllApplications") != nil; }
// Has macOS note that Bloodcast wants this permission. Without that it is not in the list, nor behind the +.
void bloodcast_wants_paste(void) { trusted(nil, true); CGRequestPostEventAccess(); }

// Whether macOS itself uses a shortcut, such as Cmd+Space for Spotlight. `mods` has Blood's bits: Cmd 1,
// Shift 2, Option 4, Control 8.
uint64_t bloodcast_shortcut_taken(uint64_t code, uint64_t mods) {
    UInt32 want = (mods & 1 ? cmdKey : 0) | (mods & 2 ? shiftKey : 0) | (mods & 4 ? optionKey : 0) | (mods & 8 ? controlKey : 0);
    CFArrayRef list = NULL;
    if (CopySymbolicHotKeys(&list) != noErr || !list) return 0;
    for (NSDictionary *k in (__bridge_transfer NSArray *)list) {
        if (![k[(__bridge NSString *)kHISymbolicHotKeyEnabled] boolValue]) continue;
        UInt32 m = [k[(__bridge NSString *)kHISymbolicHotKeyModifiers] unsignedIntValue] & (cmdKey | shiftKey | optionKey | controlKey);
        if ([k[(__bridge NSString *)kHISymbolicHotKeyCode] unsignedLongLongValue] == code && m == want) return 1;
    }
    return 0;
}

uint64_t bloodcast_shortcut_by_hand(void) { return 0; }

void bloodcast_hide_keys(uint64_t asked) {
    static bool hidden;
    bool hide = asked && NSApp.keyWindow;
    if (hide == hidden) return;
    hidden = hide;
    if (hide) EnableSecureEventInput(); else DisableSecureEventInput();
}

// Whether another app keeps a shortcut for itself, so that macOS would accept it here and never deliver it. An
// app that merely has the same one can't be noticed: then both answer.
uint64_t bloodcast_shortcut_kept(uint64_t code, uint64_t mods) {
    UInt32 with = (mods & 1 ? cmdKey : 0) | (mods & 2 ? shiftKey : 0) | (mods & 4 ? optionKey : 0) | (mods & 8 ? controlKey : 0);
    EventHotKeyRef ref = NULL;
    OSStatus said = RegisterEventHotKey((UInt32)code, with, (EventHotKeyID){'BLtr', 1}, GetApplicationEventTarget(), kEventHotKeyExclusive, &ref);
    if (ref) UnregisterEventHotKey(ref);
    return said == eventHotKeyExistsErr;
}

static void press_cmd_v(void) {
    CGKeyCode key = (CGKeyCode)bloodcast_pressed_with_cmd('v', kVK_ANSI_V);
    CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
    for (int down = 1; down >= 0; down--) {
        CGEventRef e = CGEventCreateKeyboardEvent(source, key, down == 1);
        if (!e) continue;
        CGEventSetFlags(e, HELD_COMMAND);
        // Keys posted lower down do not arrive when only some apps are allowed.
        CGEventPost(kCGSessionEventTap, e);
        CFRelease(e);
    }
    if (source) CFRelease(source);
}

// Presses an arrow key `count` times, for a cursor that goes back into what was pasted: left, or right in text
// that runs from right to left.
static void press_arrow(int64_t count) {
    CGKeyCode key = count < 0 ? kVK_RightArrow : kVK_LeftArrow;
    CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
    for (int64_t i = 0; i < 2 * llabs(count); i++) {
        CGEventRef e = CGEventCreateKeyboardEvent(source, key, i % 2 == 0);
        if (!e) continue;
        // Without the modifiers that are still held from a shortcut.
        CGEventSetFlags(e, kCGEventFlagMaskNumericPad | kCGEventFlagMaskSecondaryFn);
        CGEventPost(kCGSessionEventTap, e);
        CFRelease(e);
    }
    if (source) CFRelease(source);
}

static bool target_in_front(void) {
    return bloodcast_target() > 0 && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == bloodcast_target();
}

// Waits up to half a second for the target to come forward. If another app does instead, nothing is
// pressed, and the text stays on the clipboard, as `sorry` says then.
static void paste_when_ready(int tries, int64_t back, NSData *sorry) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (!target_in_front()) {
            if (tries > 0) { paste_when_ready(tries - 1, back, sorry); return; }
            g_under_way--;
            bloodcast_tell(sorry.bytes, sorry.length);
            return;
        }
        // Its window needs a moment more to take the keyboard.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 40 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            bool there = target_in_front();
            if (there) press_cmd_v();
            else bloodcast_tell(sorry.bytes, sorry.length);
            if (back == 0 || !there) {
                g_under_way--;
                return;
            }
            // Some apps paste a moment after the key.
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
                if (target_in_front()) press_arrow(back);
                g_under_way--;
            });
        });
    });
}

// The most characters that the cursor goes back. Farther away, it stays at the end.
#define MOST_BACK 2000

// Presses Cmd+V in the app remembered by `bloodcast_front_app`, once the palette has made way for it, and then
// moves the cursor `back` characters. Says `sorry` when that did not work.
void bloodcast_paste(int64_t back, const uint8_t *sorry, size_t len) {
    if (!bloodcast_can_paste()) { bloodcast_tell(sorry, len); return; }
    g_under_way++;
    paste_when_ready(25, llabs(back) > MOST_BACK ? 0 : back, [NSData dataWithBytes:sorry length:len]);
}

// Says `text` near the bottom of the screen for some seconds. It takes neither clicks nor the keyboard, and
// shows while the app is hidden. VoiceOver says it.
static void tell_for(const uint8_t *text, size_t len, int64_t ms, NSAccessibilityPriorityLevel weight) {
    @autoreleasepool {
        NSTextField *words = [NSTextField labelWithString:bloodcast_text_of(text, len) ?: @""];
        words.font = bloodcast_font(13, TYPE_TITLE);
        words.lineBreakMode = NSLineBreakByTruncatingMiddle;
        NSSize fit = words.fittingSize;
        NSRect room = bloodcast_pointed_screen().visibleFrame;
        CGFloat w = MIN(ceil(fit.width), 480), h = ceil(fit.height), line = h;
        if (fit.width > w) {
            words.lineBreakMode = NSLineBreakByWordWrapping;
            words.maximumNumberOfLines = 3;
            words.cell.truncatesLastVisibleLine = YES;
            fit = [words sizeThatFits:NSMakeSize(w, CGFLOAT_MAX)], w = ceil(fit.width), h = ceil(fit.height);
        }
        NSRect f = NSMakeRect(round(NSMidX(room) - w / 2 - 16), NSMinY(room) + 80, w + 32, h + 20);
        NSPanel *panel = [[NSPanel alloc] initWithContentRect:f styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
        panel.releasedWhenClosed = NO;
        panel.canHide = NO;
        panel.hidesOnDeactivate = NO;
        panel.ignoresMouseEvents = YES;
        panel.opaque = NO;
        panel.backgroundColor = NSColor.clearColor;
        panel.level = NSStatusWindowLevel;
        panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
        panel.appearance = [NSAppearance appearanceNamed:g_light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
        NSView *back = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, f.size.width, f.size.height)];
        back.wantsLayer = YES;
        back.layer.backgroundColor = [NSColor colorWithWhite:g_light ? 0.98 : 0.11 alpha:0.94].CGColor;
        back.layer.cornerRadius = (line + 20) / 2;
        words.frame = NSMakeRect(16, 10, w, h);
        [back addSubview:words];
        panel.contentView = back;
        [g_tell close];
        g_tell = panel;
        [panel orderFrontRegardless];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, ms * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            if (g_tell != panel) return;
            [panel close];
            g_tell = nil;
        });
        NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification, @{NSAccessibilityAnnouncementKey: words.stringValue, NSAccessibilityPriorityKey: @(weight)});
    }
}

void bloodcast_tell(const uint8_t *text, size_t len) { tell_for(text, len, told_ms(len, 2000), NSAccessibilityPriorityMedium); }

// A timer is up: the same for longer, and with a sound.
void bloodcast_ring(const uint8_t *text, size_t len) {
    @autoreleasepool {
        NSSound *sound = [NSSound soundNamed:@"Glass"];
        if (![sound play]) NSBeep();
        tell_for(text, len, 8000, NSAccessibilityPriorityHigh);
    }
}

// Icons are drawn here at their exact pixel size, because Blood's own icon path scales app icons from
// 64 pixels in one step and blends edges in linear light, which looks blotchy at 1x.

static double to_linear(double c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }

static CGContextRef bitmap(uint8_t *px, size_t side) {
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(px, side, side, 8, side * 4, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    return c;
}

static void draw_image(CGContextRef c, NSImage *image, NSRect at) {
    NSGraphicsContext *before = NSGraphicsContext.currentContext;
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationHigh;
    [image drawInRect:at fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1.0];
    NSGraphicsContext.currentContext = before;
}

// Ends the loop's wait for something that reaches the app without an event Blood knows.
void bloodcast_wake_loop(void) {
    NSEvent *wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0
                                   windowNumber:0 context:nil subtype:0 data1:0 data2:0];
    [NSApp postEvent:wake atStart:NO];
}

static NSString *g_latest;

// Asks `url`, GitHub's record of the latest release, for its version number. The answer comes through
// `bloodcast_latest`.
void bloodcast_ask_latest(const uint8_t *url, size_t len) {
    g_latest = nil;
    bloodcast_fetch(bloodcast_text_of(url, len), @"application/vnd.github+json", 4 << 20, ^(NSData *data) {
        id told = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        id name = [told isKindOfClass:NSDictionary.class] ? told[@"tag_name"] : nil;
        g_latest = [name isKindOfClass:NSString.class] && [name length] <= 24 ? name : @"";
    });
}

// Writes the version GitHub told, once. Returns its length, 0 when there was no usable answer, or -1 while
// there is none yet.
int64_t bloodcast_latest(uint8_t *out, size_t cap) {
    NSString *tag = g_latest;
    if (!tag) return -1;
    g_latest = nil;
    return (int64_t)bloodcast_put_text(tag, out, cap);
}

static NSData *g_rates;

// Asks `url` for the exchange rates. The answer comes through `bloodcast_rates`.
void bloodcast_ask_rates(const uint8_t *url, size_t len) {
    g_rates = nil;
    bloodcast_fetch(bloodcast_text_of(url, len), @"application/json", 65536, ^(NSData *data) { g_rates = data ?: NSData.data; });
}

// Writes the file with the rates, once. Returns its length, 0 when none came, or -1 while there is none yet.
int64_t bloodcast_rates(uint8_t *out, size_t cap) {
    NSData *data = g_rates;
    if (!data) return -1;
    g_rates = nil;
    if (data.length > cap) return 0;
    [data getBytes:out length:data.length];
    return (int64_t)data.length;
}

static NSData *g_log;

// Asks `url` for the list of releases. The answer comes through `bloodcast_log`.
void bloodcast_ask_log(const uint8_t *url, size_t len) {
    g_log = nil;
    bloodcast_fetch(bloodcast_text_of(url, len), @"application/vnd.github+json", 2 << 20, ^(NSData *data) { g_log = data ?: NSData.data; });
}

// How long the answer is, 0 when none came, or -1 while there is none yet.
int64_t bloodcast_log_size(void) { return g_log ? (int64_t)g_log.length : -1; }

// Writes the answer, once.
uint64_t bloodcast_log(uint8_t *out, size_t cap) {
    NSData *data = g_log;
    g_log = nil;
    if (data.length > cap) return 0;
    [data getBytes:out length:data.length];
    return data.length;
}

// Writes the changelog that is inside the app. Returns its length, or 0 when there is none.
uint64_t bloodcast_shipped_log(uint8_t *out, size_t cap) {
    NSString *path = [NSBundle.mainBundle pathForResource:@"CHANGELOG" ofType:@"md"];
    NSData *data = path ? [NSData dataWithContentsOfFile:path] : nil;
    if (data.length > cap) return 0;
    [data getBytes:out length:data.length];
    return data.length;
}

#include "../turn.inc"

static NSPoint (*g_point)(id, SEL, NSPoint, NSView *);
static NSRect (*g_box)(id, SEL, NSRect, NSView *);

// Where the pointer is on the palette, for all that asks for it.
static NSPoint turned_point(id self, SEL name, NSPoint p, NSView *from) {
    NSPoint at = g_point(self, name, p, from);
    Turned *t = &turned[TURN_PALETTE];
    if (from || !(t->width > 0)) return at;
    // It is asked for more than once for each event, so a press ends with what comes after it.
    NSEventType type = NSApp.currentEvent.type;
    if (type != NSEventTypeLeftMouseDragged && type != NSEventTypeLeftMouseUp) t->held = 0;
    at.x = turn_pointer(t, (float)at.x, (float)at.y, type == NSEventTypeLeftMouseDown, false);
    return at;
}

// Where something of the palette is on the screen, for input methods and VoiceOver.
static NSRect turned_box(id self, SEL name, NSRect r, NSView *to) {
    if (!to && turned[TURN_PALETTE].width > 0) r.origin.x = turn_box(&turned[TURN_PALETTE], (float)r.origin.x, (float)r.origin.y, (float)r.size.width, (float)r.size.height);
    return g_box(self, name, r, to);
}

// Blood's view on the Mac says where things are, and only the palette has one. Nothing changes from left to right.
static void turn_view(void) {
    Class view = g_point || !(turned[TURN_PALETTE].width > 0) ? nil : NSClassFromString(@"UiMetalView");
    if (!view) return;
    Method point = class_getInstanceMethod(view, @selector(convertPoint:fromView:)), box = class_getInstanceMethod(view, @selector(convertRect:toView:));
    g_point = (NSPoint (*)(id, SEL, NSPoint, NSView *))method_getImplementation(point);
    g_box = (NSRect (*)(id, SEL, NSRect, NSView *))method_getImplementation(box);
    class_replaceMethod(view, @selector(convertPoint:fromView:), (IMP)turned_point, method_getTypeEncoding(point));
    class_replaceMethod(view, @selector(convertRect:toView:), (IMP)turned_box, method_getTypeEncoding(box));
}

static int64_t g_right = -1;
// The last press of the left button in the palette, until it is over.
static NSEvent *g_press;
// Where the palette was right-clicked since the last call, as x * 65536 + y in whole points from its top left,
// or -1. Blood has no message for the right button, so the first call begins to listen for it.
int64_t bloodcast_right_click(void) {
    static id monitor;
    if (!monitor) {
        monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskRightMouseDown | NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp handler:^NSEvent *(NSEvent *e) {
            if (e.type == NSEventTypeLeftMouseUp) { g_press = nil; return e; }
            BOOL right = e.type == NSEventTypeRightMouseDown || (e.modifierFlags & NSEventModifierFlagControl);
            g_press = !right && e.window && e.window == bloodcast_palette_window() ? e : nil;
            NSView *metal = right && e.window && e.window == bloodcast_palette_window() ? bloodcast_metal_in(e.window.contentView) : nil;
            if (!metal) return e;
            NSPoint p = [metal convertPoint:e.locationInWindow fromView:nil];
            if (!NSPointInRect(p, metal.bounds)) return e;
            g_right = (int64_t)p.x * 65536 + (int64_t)p.y;
            bloodcast_wake_loop();
            return e;
        }];
    }
    turn_view();
    int64_t at = g_right;
    g_right = -1;
    return at;
}

static bool left_is_down(void) { return NSEvent.pressedMouseButtons & 1; }
NSEvent *bloodcast_last_press(void) { return g_press; }

// The palette was just pressed where nothing is. Moves it along with the pointer until that is let go, and returns 1.
// Returns 2 for the second click of a double click, and 0 when the button is up already.
uint64_t bloodcast_grab_palette(void) {
    NSEvent *press = g_press;
    g_press = nil;
    if (!press || !left_is_down()) return 0;
    if (press.clickCount == 2) return 2;
    [press.window performWindowDragWithEvent:press];
    return 1;
}

uint64_t bloodcast_holds_palette(void) { return left_is_down(); }

// Where the palette is: its lower left corner, in points of the screen, as if it was unfolded.
float bloodcast_palette_x(void) { return (float)bloodcast_palette_window().frame.origin.x; }
float bloodcast_palette_y(void) { return (float)(NSMaxY(bloodcast_palette_window().frame) - bloodcast_words_view().frame.size.height); }

// Presses and releases the right button, or the left one with Control, at a point of the palette, for the
// self-check.
void bloodcast_right_press(float x, float y, uint64_t control) {
    NSWindow *w = bloodcast_palette_window();
    NSView *metal = bloodcast_metal_in(w.contentView);
    if (!metal) return;
    if (turned[TURN_PALETTE].width > 0) x = turn_box(&turned[TURN_PALETTE], x, y, 0, 0);
    NSPoint at = [metal convertPoint:NSMakePoint(x, y) toView:nil];
    NSEventType types[] = { control ? NSEventTypeLeftMouseDown : NSEventTypeRightMouseDown, control ? NSEventTypeLeftMouseUp : NSEventTypeRightMouseUp };
    NSEvent *down = [NSEvent mouseEventWithType:types[0] location:at modifierFlags:control ? NSEventModifierFlagControl : 0 timestamp:NSProcessInfo.processInfo.systemUptime
                                   windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
    NSEvent *up = [NSEvent mouseEventWithType:types[1] location:at modifierFlags:down.modifierFlags timestamp:down.timestamp + 0.08
                                 windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0];
    [NSApp postEvent:down atStart:NO];
    // A finger takes about this long.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 80 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [NSApp postEvent:up atStart:NO]; });
}

// Whether something that was started still goes on, went wrong untold, or is being told.
bool bloodcast_under_way(void) { return g_under_way > 0 || g_restarting > 0 || g_failure_count > 0 || g_over.count > 0 || g_tell.visible; }

// The scale of the display the palette, or the settings window, is on.
float bloodcast_scale(uint64_t settings) {
    CGFloat s = (settings ? bloodcast_settings_window() : bloodcast_palette_window()).backingScaleFactor;
    if (s <= 0.0) s = NSScreen.mainScreen.backingScaleFactor;
    return s > 0.0 ? (float)s : 1.0f;
}

#include "file_icons.inc"

// Has the icon of a file made that `bloodcast_draw_icon` is going to be asked for, so that none waits for the one before.
void bloodcast_icon_ahead(float box, float scale, const uint8_t *name, size_t name_len) {
    @autoreleasepool {
        NSString *n = [[NSString alloc] initWithBytes:name length:name_len encoding:NSUTF8StringEncoding];
        if (n) (void)begin_icon(n, (size_t)lroundf(box * scale));
    }
}

// Premultiplied pixels as straight ones.
static void straighten(uint8_t *px, size_t side) {
    for (size_t i = 0; i < side * side; i++) {
        uint8_t *p = px + i * 4;
        if (p[3] > 0 && p[3] < 255) for (int k = 0; k < 3; k++) p[k] = (uint8_t)MIN(255, (p[k] * 255 + p[3] / 2) / p[3]);
    }
}

#include "sign.inc"

// Draws one icon as straight-alpha sRGB RGBA in a square of `box` points at `scale`, and returns its
// side in pixels, 0 when `name` has no icon, or all ones while it is being made. It waits up to `wait` ms for it.
//   kind 0: the icon of the app or file at path `name`, or of Bloodcast itself when `name` is empty
//   kind 1: icon `name` in colour `ink`
//   kind 2: the emoji `name`, and with ON_TILE either of these two on a tile
uint64_t bloodcast_draw_icon(uint64_t kind, uint64_t wait, float box, float pt, float scale, uint32_t ink,
                             const uint8_t *name, size_t name_len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        size_t side = (size_t)lroundf(box * scale);
        if (side == 0 || side * side * 4 > cap) return 0;
        memset(out, 0, side * side * 4);
        NSString *n = [[NSString alloc] initWithBytes:name length:name_len encoding:NSUTF8StringEncoding];
        if (!n) return 0;
        if (kind & 2) {
            uint64_t drawn = bloodcast_emoji_draw(n, box, pt, scale, out, cap);
            if (kind & ON_TILE && drawn == side) put_on_tile(out, side, scale, is_dark_ink(ink));
            return drawn;
        }
        if (kind & 1) return draw_sign(n, pt, scale, side, ink, kind & ON_TILE, out);
        NSData *px = file_icon(n, side, wait);
        if (!px) return UINT64_MAX;
        memcpy(out, px.bytes, px.length);
        straighten(out, side);
        return side;
    }
}

// On Linux the theme may have changed.
void bloodcast_check_icons(void) {}

// Whether the icons of files have to be drawn anew, once.
uint64_t bloodcast_icons_outdated(void) {
    static unsigned drawn;
    bool was = drawn != bloodcast_icon_turn();
    drawn = bloodcast_icon_turn();
    return was;
}
