// One Bloodcast at a time: which one stays when it is opened while another runs.
#import "shared.h"
#include <libproc.h>
#include <signal.h>
#include <sys/stat.h>

// Whether `app` no longer runs the file at its place: an update is there now, or it was moved away.
static bool outlived(NSRunningApplication *app) {
    struct proc_regionwithpathinfo runs = {0};
    struct proc_bsdinfo since = {0};
    struct stat there;
    const char *path = app.executableURL.fileSystemRepresentation;
    if (!path || stat(path, &there) != 0) return true;
    const pid_t pid = app.processIdentifier;
    if (proc_pidinfo(pid, PROC_PIDREGIONPATHINFO, 0, &runs, sizeof runs) < (int)sizeof runs
        || proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &since, sizeof since) < (int)sizeof since) return false;
    const struct vinfo_stat *its = &runs.prp_vip.vip_vi.vi_stat;
    return its->vst_ino != there.st_ino || its->vst_dev != (uint32_t)there.st_dev || there.st_mtimespec.tv_sec > (time_t)since.pbi_start_tvsec;
}

// macOS runs an app that was never moved out of Downloads from a place that it makes up.
bool bloodcast_made_up_place(NSURL *bundle) { return [bundle.path containsString:@"/AppTranslocation/"]; }

static NSString *version_at(NSURL *bundle) {
    NSURL *about = [bundle URLByAppendingPathComponent:@"Contents/Info.plist"];
    return [NSDictionary dictionaryWithContentsOfURL:about error:nil][@"CFBundleShortVersionString"] ?: @"";
}

// Whether the Bloodcast at `mine` takes the place of `app`, rather than have it show itself.
static bool takes_over(NSRunningApplication *app, NSURL *mine) {
    return outlived(app) || (bloodcast_made_up_place(app.bundleURL) && !bloodcast_made_up_place(mine))
        || [version_at(mine) compare:version_at(app.bundleURL) options:NSNumericSearch] == NSOrderedDescending;
}

// Returns whether `app` is gone. It may have something to save first.
static bool has_quit(NSRunningApplication *app) {
    const pid_t pid = app.processIdentifier;
    if (![app terminate]) return false;
    for (int i = 0; i < 500 && kill(pid, 0) == 0; i++) usleep(10000);
    return kill(pid, 0) != 0;
}

// When another Bloodcast is running and stays, has it show its palette and returns 1.
uint64_t bloodcast_hand_over(void) {
    NSString *identifier = NSBundle.mainBundle.bundleIdentifier;
    if (!identifier) return 0;
    for (NSRunningApplication *app in [NSRunningApplication runningApplicationsWithBundleIdentifier:identifier]) {
        if (app.processIdentifier == getpid() || app.terminated || (takes_over(app, NSBundle.mainBundle.bundleURL) && has_quit(app)) || !app.bundleURL) continue;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [NSWorkspace.sharedWorkspace openApplicationAtURL:app.bundleURL configuration:[NSWorkspaceOpenConfiguration configuration]
                                        completionHandler:^(NSRunningApplication *a, NSError *e) { (void)a; (void)e; dispatch_semaphore_signal(done); }];
        dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
        return 1;
    }
    return 0;
}
