// Which app is meant by what the user does: the one in front, or the one behind Bloodcast or behind a message of macOS.
#import "shared.h"
#import <ApplicationServices/ApplicationServices.h>

// The app that the user was in last, the one before that, and when they left it.
static NSRunningApplication *g_in, *g_before;
static CFAbsoluteTime g_left;

// The app that the palette was opened over, for pasting and all else that goes there, and whether something else was in front of it.
static pid_t g_target;
static bool g_covered;

// For so long, in seconds, a copy may still be from the app that was left: the clipboard is only looked at now and then.
static const CFTimeInterval kJustLeft = 1;

static bool is_own(NSRunningApplication *app) { return app.processIdentifier == getpid(); }
// It stands in when the app in front ended and no other came forward.
static bool is_login(NSRunningApplication *app) { return [app.bundleIdentifier isEqualToString:@"com.apple.loginwindow"]; }
// These only ask or tell something over the app that the user is in.
static bool is_message(NSRunningApplication *app) {
    return app.bundleIdentifier && [@[@"com.apple.UserNotificationCenter", @"com.apple.SecurityAgent", @"com.apple.coreservices.uiagent"] containsObject:app.bundleIdentifier];
}

static void now_in(NSRunningApplication *app) {
    if (!app || is_own(app) || is_login(app) || is_message(app) || app.processIdentifier == g_in.processIdentifier) return;
    g_before = g_in;
    g_left = CFAbsoluteTimeGetCurrent();
    g_in = app;
}

// Follows which app the user is in, from the start on.
void bloodcast_follow_front(void) {
    now_in(NSWorkspace.sharedWorkspace.frontmostApplication);
    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification object:nil queue:nil usingBlock:^(NSNotification *n) {
        now_in(n.userInfo[NSWorkspaceApplicationKey]);
    }];
}

// Apps without a Dock icon don't count: one of them may have opened a link and be on its way out.
static bool counts(NSRunningApplication *app) { return app && !app.terminated && !app.hidden && app.activationPolicy == NSApplicationActivationPolicyRegular; }

// The app behind Bloodcast or a message, or nil when that is a window of our own. The user may have been in an app without a window,
// so what is on top only counts when nobody knows where they were.
NSRunningApplication *bloodcast_app_behind(void) {
    NSRunningApplication *top = nil;
    for (NSDictionary *w in CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID))) {
        CGRect r;
        if ([w[(__bridge NSString *)kCGWindowLayer] intValue] != 0 || [w[(__bridge NSString *)kCGWindowAlpha] doubleValue] <= 0) continue;
        if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString *)kCGWindowBounds], &r) || r.size.width < 40 || r.size.height < 40) continue;
        pid_t pid = [w[(__bridge NSString *)kCGWindowOwnerPID] intValue];
        if (pid == getpid()) return nil;
        NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (app.activationPolicy != NSApplicationActivationPolicyRegular) continue;
        top = app;
        break;
    }
    return counts(g_in) ? g_in : counts(g_before) ? g_before : top;
}

// Writes the name of the app that the user is in, or nothing when that is this one or none is. With `remember`, it becomes the
// one that is pasted into. Returns the byte count.
uint64_t bloodcast_front_app(uint64_t remember, uint8_t *out, size_t cap) {
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication, *app = front;
    now_in(front);
    if (is_login(front) || (is_own(front) && (!remember || bloodcast_flow_done()))) app = nil;
    else if (is_own(front) || is_message(front)) app = bloodcast_app_behind();
    // Back from Settings, Bloodcast itself is in front, and the app from before still is the one to paste into.
    if (remember && (app || !bloodcast_flow_done())) {
        g_target = app ? app.processIdentifier : 0;
        g_covered = app && app != front && ![app isEqual:front];
    }
    return bloodcast_put_text(app.localizedName, out, cap);
}

// The process the palette was opened over, or 0.
int64_t bloodcast_target(void) { return g_target; }

// Whether something else was in front of it, so that macOS does not go back to it by itself.
uint64_t bloodcast_target_covered(void) { return g_target > 0 && g_covered; }

// Whether the user is still in it, or in Bloodcast.
uint64_t bloodcast_target_stays(void) {
    NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
    return !app || is_own(app) || is_message(app) || app.processIdentifier == g_target;
}

#pragma mark Where a copy is from

// What the app at `path` is called in every language that it has.
static NSSet<NSString *> *names_at(NSString *path) {
    static NSMutableDictionary<NSString *, NSSet *> *known;
    if (!known) known = [NSMutableDictionary dictionary];
    if (known[path]) return known[path];
    NSString *folder = [path stringByAppendingPathComponent:@"Contents/Resources"];
    NSDictionary *table = [NSDictionary dictionaryWithContentsOfFile:[folder stringByAppendingPathComponent:@"InfoPlist.loctable"]];
    NSMutableArray *languages = [table.allValues mutableCopy] ?: [NSMutableArray array];
    for (NSString *one in [NSFileManager.defaultManager contentsOfDirectoryAtPath:folder error:nil]) {
        if (![one.pathExtension isEqualToString:@"lproj"]) continue;
        NSDictionary *words = [NSDictionary dictionaryWithContentsOfFile:[NSString stringWithFormat:@"%@/%@/InfoPlist.strings", folder, one]];
        if (words) [languages addObject:words];
    }
    NSMutableSet *names = [NSMutableSet setWithObject:path.lastPathComponent.stringByDeletingPathExtension];
    for (NSDictionary *words in languages) {
        if (![words isKindOfClass:NSDictionary.class]) continue;
        for (NSString *key in @[@"CFBundleDisplayName", @"CFBundleName"]) if ([words[key] isKindOfClass:NSString.class]) [names addObject:words[key]];
    }
    return known[path] = names;
}

static void add_names(NSMutableOrderedSet<NSString *> *all, NSRunningApplication *app) {
    if (app.localizedName) [all addObject:app.localizedName];
    if (app.bundleIdentifier) [all addObject:app.bundleIdentifier];
    // A helper belongs to the app that it is in.
    for (NSString *path = app.bundleURL.path; path.length > 1; path = path.stringByDeletingLastPathComponent)
        if ([path.pathExtension isEqualToString:@"app"]) [all unionSet:names_at(path)];
}

// Writes the name of the app that something was copied in just now, or an empty line when nobody can say, and then in a line each
// what else it and any other app that it may be from are called. Nothing at all for a copy from another device of the user.
uint64_t bloodcast_copied_in(uint8_t *out, size_t cap) {
    @autoreleasepool {
        if ([NSPasteboard.generalPasteboard availableTypeFromArray:@[@"com.apple.is-remote-clipboard"]]) return 0;
        NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
        now_in(front);
        NSRunningApplication *shown = is_own(front) || is_login(front) ? nil : is_message(front) ? bloodcast_app_behind() : front;
        NSMutableOrderedSet<NSString *> *all = [NSMutableOrderedSet orderedSet];
        add_names(all, shown);
        add_names(all, g_in);
        if (CFAbsoluteTimeGetCurrent() - g_left < kJustLeft) add_names(all, g_before);
        NSMutableString *lines = [NSMutableString stringWithString:shown.localizedName ?: @""];
        for (NSString *name in all) {
            NSString *line = [@"\n" stringByAppendingString:[name stringByReplacingOccurrencesOfString:@"\n" withString:@" "].precomposedStringWithCanonicalMapping];
            if ([lines lengthOfBytesUsingEncoding:NSUTF8StringEncoding] + [line lengthOfBytesUsingEncoding:NSUTF8StringEncoding] <= cap) [lines appendString:line];
        }
        return bloodcast_put_text(lines, out, cap);
    }
}
