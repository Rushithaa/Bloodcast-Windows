// Resting: Bloodcast without any window, started anew to give its memory back. How it starts, what it hands over, and the
// shortcuts it listens for meanwhile. See rest.blood.
#import "shared.h"
#import <Carbon/Carbon.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/stat.h>

// Whether macOS opened the app at login, when nobody asked to see the palette.
static bool g_at_login;
static bool g_launched;

__attribute__((constructor)) static void watch_launch(void) {
    [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidFinishLaunchingNotification object:nil queue:nil usingBlock:^(NSNotification *n) {
        (void)n;
        g_launched = true;
        NSAppleEventDescriptor *e = NSAppleEventManager.sharedAppleEventManager.currentAppleEvent;
        g_at_login = e.eventID == kAEOpenApplication && [e paramDescriptorForKeyword:keyAEPropData].enumCodeValue == keyAELaunchedAsLogInItem;
    }];
}

uint64_t bloodcast_opened_at_login(void) { return g_at_login; }

// Blood sets the app up with its first window, and takes it for one with a Dock icon until it is told
// otherwise. Bloodcast is running by then, so neither happens again, or the icon would flash in the Dock.
@interface BloodcastApp : NSApplication
@end
@implementation BloodcastApp {
    BOOL _launched, _settled;
}
- (void)finishLaunching {
    if (_launched) return;
    _launched = YES;
    [super finishLaunching];
}
- (BOOL)setActivationPolicy:(NSApplicationActivationPolicy)policy {
    if (_launched && !_settled) {
        // The first request for no Dock icon says that the window is there.
        _settled = policy == NSApplicationActivationPolicyAccessory;
        return YES;
    }
    return [super setActivationPolicy:policy];
}
@end

static bool g_reopened;
static NSString *g_wanted; // A link that was opened.

@interface BloodcastRest : NSObject <NSApplicationDelegate>
@end
@implementation BloodcastRest
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)links {
    (void)app;
    g_wanted = links.lastObject.absoluteString;
    bloodcast_wake_loop();
}
// Links come here, since the delegate of Blood's window has no use for them.
- (void)opened:(NSAppleEventDescriptor *)event with:(NSAppleEventDescriptor *)reply {
    (void)reply;
    NSURL *link = [NSURL URLWithString:[event paramDescriptorForKeyword:keyDirectObject].stringValue ?: @""];
    if (!link) return;
    id<NSApplicationDelegate> now = NSApp.delegate;
    [([now respondsToSelector:@selector(application:openURLs:)] ? now : self) application:NSApp openURLs:@[link]];
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)any {
    (void)app; (void)any;
    g_reopened = true;
    bloodcast_wake_loop();
    return NO;
}
@end

// Which file this process was started from, to notice when an update took its place.
static struct stat g_self;

const char *bloodcast_self_path(void) {
    static char path[4096];
    uint32_t cap = sizeof path;
    return _NSGetExecutablePath(path, &cap) == 0 ? path : NULL;
}

static bool is_same_file(const struct stat *a, const struct stat *b) {
    return a->st_ino == b->st_ino && a->st_dev == b->st_dev && a->st_mtimespec.tv_sec == b->st_mtimespec.tv_sec;
}

uint64_t bloodcast_replaced(void) {
    static bool told;
    const char *path = bloodcast_self_path();
    struct stat now;
    if (told || !NSBundle.mainBundle.bundleIdentifier || !path || stat(path, &now) != 0 || is_same_file(&now, &g_self)) return 0;
    told = true;
    return 1;
}

// Starts the app without a window. Blood's first window replaces the delegate.
void bloodcast_start(void) {
    static BloodcastRest *delegate;
    @autoreleasepool {
        if (bloodcast_self_path()) stat(bloodcast_self_path(), &g_self);
        bloodcast_whole_letters();
        [BloodcastApp sharedApplication];
        delegate = [BloodcastRest new];
        NSApp.delegate = delegate;
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        bloodcast_follow_front();
        [NSAppleEventManager.sharedAppleEventManager setEventHandler:delegate andSelector:@selector(opened:with:) forEventClass:kInternetEventClass andEventID:kAEGetURL];
        // How it was opened comes with the first events.
        for (int i = 0; i < 20 && !g_launched; i++) {
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES];
            if (e) [NSApp sendEvent:e];
        }
    }
}

// Takes the link that was opened since, for `wanted_by` in links.blood. With no room for it, only its length.
uint64_t bloodcast_wanted(uint8_t *out, size_t cap) {
    @autoreleasepool {
        if (!g_wanted || !cap) return [g_wanted lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
        uint64_t n = bloodcast_put_text(g_wanted, out, cap);
        g_wanted = nil;
        return n;
    }
}

// Whether the user opened the app again, once.
uint64_t bloodcast_reopened(void) {
    bool was = g_reopened;
    g_reopened = false;
    return was;
}

// When a new start was tried and did not work, in nanoseconds the Mac was awake, or 0. Right after waking a Mac can be too busy for it.
static uint64_t g_gave_up;
#define TRY_AGAIN_NS (3600 * NSEC_PER_SEC)

static bool gave_up(void) { return g_gave_up && clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - g_gave_up < TRY_AGAIN_NS; }

// Whether a new start would lose something under way, or a shortcut pressed just then: it waits until the
// user pauses.
uint64_t bloodcast_busy(void) {
    return gave_up() || bloodcast_texts_unread() > 0 || bloodcast_under_way() || bloodcast_clipboard_lent() || bloodcast_picks_color() || bloodcast_drag_busy()
        || CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType) < 5.0;
}

#define FRESH @"--fresh"

// What a new Bloodcast gets from the one it replaces: memory that both have, with the copies after this.
struct handover {
    _Atomic uint32_t state; // 0 offered, 1 taken by the new one, 2 taken back by the old one
    pid_t old;
    uint64_t length;
    uint64_t pictures; // How many bytes of copied pictures follow the text.
    uint64_t icons; // And how many of drawn icons after those, from older versions. Now they are in kept.m.
    uint32_t reopened; // The user opened the app while the old one was already leaving,
    char link[8192]; // perhaps with a link, in which a letter can take twelve.
};

// Takes the place of the app's delegate while a process is on its way out. When the user opens the app then,
// macOS first makes this process the active one, and tells it why a little later.
@interface BloodcastLeaving : NSObject <NSApplicationDelegate>
@property(nonatomic) BOOL active, opened;
@end
@implementation BloodcastLeaving
- (void)applicationDidBecomeActive:(NSNotification *)note { (void)note; self.active = YES; }
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)any {
    (void)app; (void)any;
    self.opened = YES;
    return NO;
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)links {
    (void)app;
    g_wanted = links.lastObject.absoluteString;
    self.opened = YES;
}
@end

// Bloodcast's own shortcut opens it too. It has the number 1, HOTKEY_ID in palette.blood.
static OSStatus key_while_leaving(EventHandlerCallRef next, EventRef event, void *context) {
    (void)next;
    EventHotKeyID which;
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof which, NULL, &which) != noErr) return eventNotHandledErr;
    if (which.id == 1) ((__bridge BloodcastLeaving *)context).opened = YES;
    return noErr;
}

// Whether the user opened the app again while this process handed over to the new one. It still gets what was
// meant for the app until it is gone, and would take that along, so it listens for a moment.
static bool opened_meanwhile(void) {
    static BloodcastLeaving *leaving;
    @autoreleasepool {
        leaving = [BloodcastLeaving new];
        NSApp.delegate = leaving;
        EventTypeSpec kind = {kEventClassKeyboard, kEventHotKeyPressed};
        InstallApplicationEventHandler(key_while_leaving, 1, &kind, (__bridge void *)leaving, NULL);
        // An open menu would keep this process here, and what is chosen in it would be lost.
        bloodcast_drop_icon_menu();
        CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + 0.1;
        while (!leaving.opened && CFAbsoluteTimeGetCurrent() < until) {
            BOOL before = leaving.active;
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES];
            if (e) [NSApp sendEvent:e];
            // Let macOS say the rest, or it would take the app for one that hangs.
            if (leaving.active && !before) until = CFAbsoluteTimeGetCurrent() + 0.3;
        }
    }
    return leaving.active || leaving.opened;
}

// Starts a new Bloodcast that rests, hands it `keep` and ends this one. It has to be a process of its own,
// or macOS refuses it a menu bar icon. `keep` travels in memory, never in a file. Returns 0, with nothing
// changed, when that did not work, and does not try again for an hour.
uint64_t bloodcast_renew(const uint8_t *keep, size_t len) {
    static _Atomic bool refused;
    const char *path = bloodcast_self_path();
    struct stat now;
    g_gave_up = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    // After an update this would start half a new version, or none.
    if (!NSBundle.mainBundle.bundleIdentifier || !path || stat(path, &now) != 0 || !is_same_file(&now, &g_self)) return 0;
    char name[32];
    snprintf(name, sizeof name, "/bloodcast.%08x%08x", arc4random(), arc4random());
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return 0;
    NSData *pictures = bloodcast_pictures_packed();
    size_t size = sizeof(struct handover) + len + pictures.length;
    struct handover *h = ftruncate(fd, (off_t)size) == 0 ? mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    if (h == MAP_FAILED) { shm_unlink(name); return 0; }
    h->old = getpid();
    h->length = len;
    h->pictures = pictures.length;
    h->icons = 0;
    h->reopened = false;
    h->link[0] = 0;
    memcpy(h + 1, keep, len);
    memcpy((uint8_t *)(h + 1) + len, pictures.bytes, pictures.length);
    @autoreleasepool {
        NSWorkspaceOpenConfiguration *how = [NSWorkspaceOpenConfiguration configuration];
        how.createsNewApplicationInstance = YES;
        how.activates = NO;
        how.addsToRecentItems = NO;
        how.arguments = @[FRESH, @(name)];
        how.environment = NSProcessInfo.processInfo.environment;
        [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL configuration:how
                                        completionHandler:^(NSRunningApplication *app, NSError *error) { (void)app; if (error) refused = true; }];
    }
    for (int i = 0; i < 600 && h->state == 0 && !refused; i++) usleep(5000);
    uint32_t offered = 0;
    // Too late to take it back: the new one is waiting for this one to go.
    if (!atomic_compare_exchange_strong(&h->state, &offered, 2)) {
        h->reopened = opened_meanwhile();
        if (g_wanted) strlcpy(h->link, g_wanted.UTF8String, sizeof h->link);
        _exit(0);
    }
    shm_unlink(name);
    munmap(h, size);
    return 0;
}

static struct handover *g_handover;
static size_t g_handover_size;

// Whether this process came from `bloodcast_renew`: 0 no, 1 yes, and the one before it is gone, or 2 yes, but
// that one stays, so this one has to go.
uint64_t bloodcast_renewed(void) {
    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    if (arguments.count < 3 || ![arguments[1] isEqualToString:FRESH]) return 0;
    const char *name = arguments[2].UTF8String;
    int fd = shm_open(name, O_RDWR);
    if (fd < 0) return 2;
    shm_unlink(name);
    struct stat about;
    size_t size = fstat(fd, &about) == 0 ? (size_t)about.st_size : 0;
    struct handover *h = size >= sizeof *h ? mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    uint32_t offered = 0;
    if (h == MAP_FAILED || !atomic_compare_exchange_strong(&h->state, &offered, 1)) return 2;
    // Until it is gone, its shortcuts and its icon are in the way.
    for (int i = 0; i < 1000 && kill(h->old, 0) == 0; i++) usleep(2000);
    if (h->reopened) g_reopened = true;
    if (h->link[0]) g_wanted = @(h->link);
    g_handover = h;
    g_handover_size = size;
    return 1;
}

// Writes what `bloodcast_renew` was given and lets go of it. When `out` is too small it only returns the
// length.
uint64_t bloodcast_carried(uint8_t *out, size_t cap) {
    if (!g_handover) return 0;
    uint64_t len = g_handover->length;
    if (len > g_handover_size - sizeof *g_handover) return 0;
    if (len > cap) return len;
    memcpy(out, g_handover + 1, len);
    const uint8_t *rest = (const uint8_t *)(g_handover + 1) + len;
    if (g_handover->pictures <= g_handover_size - sizeof *g_handover - len) bloodcast_pictures_unpack(rest, g_handover->pictures);
    munmap(g_handover, g_handover_size);
    g_handover = NULL;
    return len;
}

// The shortcuts while resting. Blood's belong to a window.
#define MAX_KEYS 32
static EventHotKeyRef g_keys[MAX_KEYS];
static size_t g_key_count;
static EventHandlerRef g_key_handler;
static uint64_t g_pressed;

static OSStatus key_pressed(EventHandlerCallRef next, EventRef event, void *context) {
    (void)next; (void)context;
    EventHotKeyID which;
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof which, NULL, &which) != noErr
        || which.signature != 'BLcr') return eventNotHandledErr;
    if (!g_pressed) g_pressed = which.id;
    bloodcast_wake_loop();
    return noErr;
}

// Has macOS tell of a shortcut under the number `which`. `mods` as in bloodcast_shortcut_taken.
uint64_t bloodcast_watch_key(uint64_t which, uint64_t code, uint64_t mods) {
    EventTypeSpec kind = {kEventClassKeyboard, kEventHotKeyPressed};
    if (g_key_count == MAX_KEYS) return 0;
    if (!g_key_handler && InstallApplicationEventHandler(key_pressed, 1, &kind, NULL, &g_key_handler) != noErr) return 0;
    UInt32 with = (mods & 1 ? cmdKey : 0) | (mods & 2 ? shiftKey : 0) | (mods & 4 ? optionKey : 0) | (mods & 8 ? controlKey : 0);
    EventHotKeyID number = {'BLcr', (UInt32)which};
    if (RegisterEventHotKey((UInt32)code, with, number, GetApplicationEventTarget(), 0, &g_keys[g_key_count]) != noErr) return 0;
    g_key_count++;
    return 1;
}

// The number of the shortcut pressed first, once, or 0.
uint64_t bloodcast_pressed_key(void) {
    uint64_t which = g_pressed;
    g_pressed = 0;
    return which;
}

// Gives the shortcuts back.
void bloodcast_drop_keys(void) {
    while (g_key_count > 0) UnregisterEventHotKey(g_keys[--g_key_count]);
    if (g_key_handler) RemoveEventHandler(g_key_handler);
    g_key_handler = NULL;
}
