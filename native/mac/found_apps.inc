// Apps outside the folders that Bloodcast looks through itself: on the desktop, on another disk, deep in a folder of Applications.
// Parts of other apps, what is in the Trash and what the system keeps for itself are none.
static NSString *g_far_apps;

static int rank_of_place(NSString *path) { return [path hasPrefix:@"/Applications/"] || [path hasPrefix:@"/System/Applications/"] ? 0 : [path hasPrefix:[NSHomeDirectory() stringByAppendingString:@"/Applications/"]] ? 1 : 2; }

static bool is_app_of_somebody(NSString *path) {
    // An archive of Xcode, an app for a phone, or one on a disk that is gone.
    return path && ![path hasPrefix:@"/System/"] && !is_clutter(path) && ![path containsString:@".xcarchive/"] && ![path containsString:@"\n"] && ![path containsString:@"\t"]
        && [NSFileManager.defaultManager fileExistsAtPath:[path stringByAppendingPathComponent:@"Contents/Info.plist"]];
}

// Their paths. Of several copies of one app, only the installed one or else the newest.
static NSArray<NSString *> *find_apps(void) {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    MDQueryRef q = newest_first(@"kMDItemContentType == \"com.apple.application-bundle\"", nil, kMDItemFSContentChangeDate);
    if (!q) return out;
    look_in(q, @"mac");
    NSMutableArray<NSArray *> *all = [NSMutableArray array];
    for (CFIndex i = 0, n = MDQueryExecute(q, kMDQuerySynchronous) ? MDQueryGetResultCount(q) : 0; i < n; i++) {
        @autoreleasepool {
            MDItemRef item = (MDItemRef)MDQueryGetResultAtIndex(q, i);
            NSString *path = short_path(CFBridgingRelease(MDItemCopyAttribute(item, kMDItemPath)) ?: @"");
            if (is_app_of_somebody(path)) [all addObject:@[path, CFBridgingRelease(MDItemCopyAttribute(item, kMDItemCFBundleIdentifier)) ?: path]];
        }
    }
    CFRelease(q);
    [all sortWithOptions:NSSortStable usingComparator:^NSComparisonResult(NSArray *a, NSArray *b) { return [@(rank_of_place(a[0])) compare:@(rank_of_place(b[0]))]; }];
    NSMutableSet<NSString *> *seen = [NSMutableSet set];
    for (NSArray *a in all) {
        NSString *one = [NSString stringWithFormat:@"%@\n%@", a[1], [a[0] lastPathComponent]];
        if ([seen containsObject:one] && rank_of_place(a[0])) continue;
        [seen addObject:one];
        [out addObject:a[0]];
    }
    return out;
}

// Looks for them in the background, and wakes the loop.
void bloodcast_look_for_apps(void) {
    static dispatch_queue_t q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("bloodcast.apps", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0)); });
    static bool looking;
    if (looking) return;
    looking = true;
    dispatch_async(q, ^{
        @autoreleasepool {
            NSMutableString *all = [NSMutableString string];
            for (NSString *path in find_apps()) {
                NSString *name = bloodcast_shown_name(path);
                [all appendFormat:@"%@\t%@\n", path, [name.pathExtension isEqualToString:@"app"] ? name.stringByDeletingPathExtension : name];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                looking = false;
                g_far_apps = all;
                bloodcast_wake_loop();
            });
        }
    });
}

// Writes them, once, after an empty line one on each: the path, a tab and the name that macOS shows. The length, or 0 while there is nothing new. When `out` is too
// small it only returns the length.
uint64_t bloodcast_apps_found(uint8_t *out, size_t cap) {
    if (!g_far_apps) return 0;
    NSString *all = [@"\n" stringByAppendingString:g_far_apps];
    size_t need = [all lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (need > cap) return need;
    g_far_apps = nil;
    return bloodcast_put_text(all, out, cap);
}
