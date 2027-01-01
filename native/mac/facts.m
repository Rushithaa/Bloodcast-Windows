// What a file is, which apps open it, and whether it is there at all. A file on a server that is gone answers after minutes, or never. So
// all of this happens beside the main thread. Nearly every file answers within a moment, so whoever asks waits that long and no longer.
#import "shared.h"
#import <CoreServices/CoreServices.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <sys/mount.h>
#include <sys/stat.h>

// How long the main thread waits for facts that are shown, and for a file that something is done with, in seconds. And after how
// long a file does not answer.
static const double kShown = 0.04, kDone = 0.015, kLongest = 3;
// So many may hang on one disk, on the one that macOS starts from, and on all others together. The next ones wait until one of them
// answers. Each takes a thread, of which macOS gives a program 64 in this way.
enum { ONE_DISK = 6, OWN_DISK = 24, OTHER_DISKS = 32 };

// One question about a file. The answer belongs to the thread that looks for it until it is `done`.
@interface BloodcastQuestion : NSObject {
@public
    NSString *about, *disk;
    id (^look)(void);
    id answer;
    CFAbsoluteTime since;
    dispatch_semaphore_t there;
    bool begun;
    _Atomic bool done;
}
@end
@implementation BloodcastQuestion
@end

// Where the disk of `path` is, from what macOS keeps in mind, so without asking the disk.
static NSString *disk_of(NSString *path) {
    struct statfs *all;
    int count = getmntinfo_r_np(&all, MNT_NOWAIT);
    NSString *disk = @"/";
    for (int i = 0; i < count; i++) {
        NSString *on = @(all[i].f_mntonname);
        if (on.length > disk.length && ([path isEqualToString:on] || [path hasPrefix:[on stringByAppendingString:@"/"]])) disk = on;
    }
    if (count > 0) free(all);
    return disk;
}

// Looks for the answer in the background, unless too many hang on that disk already.
static void begin(BloodcastQuestion *q, BloodcastQuestion *__strong *slot) {
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    static NSCountedSet<NSString *> *busy;
    static int others;
    bool own = [q->disk isEqualToString:@"/"];
    os_unfair_lock_lock(&lock);
    if (!busy) busy = [NSCountedSet set];
    bool may = own ? [busy countForObject:q->disk] < OWN_DISK : [busy countForObject:q->disk] < ONE_DISK && others < OTHER_DISKS;
    if (may) [busy addObject:q->disk], others += !own;
    os_unfair_lock_unlock(&lock);
    if (!may) return;
    q->begun = true;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        @autoreleasepool { q->answer = q->look(); }
        q->look = nil;
        q->done = true;
        os_unfair_lock_lock(&lock);
        [busy removeObject:q->disk], others -= !own;
        os_unfair_lock_unlock(&lock);
        dispatch_semaphore_signal(q->there);
        __weak BloodcastQuestion *was = q;
        dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); });
        // What nobody came for must not stay in memory: a picture is large.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ if (was && *slot == was) *slot = nil; });
    });
}

// The question in `slot` when it is `about` this, or else a new one in its place, which `look` answers in the background. A late answer to
// the one before goes nowhere. Waits for a new one for `most` seconds.
static BloodcastQuestion *question(BloodcastQuestion *__strong *slot, NSString *about, double most, id (^look)(void)) {
    BloodcastQuestion *q = *slot;
    if (!q || ![q->about isEqualToString:about]) {
        q = *slot = [BloodcastQuestion new];
        q->about = about;
        // Several paths are nearly always in one folder.
        q->disk = disk_of([about componentsSeparatedByString:@"\n"].firstObject);
        q->look = look;
        q->since = CFAbsoluteTimeGetCurrent();
        q->there = dispatch_semaphore_create(0);
        begin(q, slot);
        if (q->begun) dispatch_semaphore_wait(q->there, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(most * NSEC_PER_SEC)));
    } else if (!q->begun) begin(q, slot);
    return q;
}

static bool is_silent(BloodcastQuestion *q, double most) { return !q->done && CFAbsoluteTimeGetCurrent() - q->since > most; }

#pragma mark What a file is

// Tells about one file in the background. The first one takes macOS 50 ms, in which nothing would move.
void bloodcast_facts_soon(void) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:@"/System/Library/CoreServices/SystemVersion.plist"];
        [url resourceValuesForKeys:@[NSURLLocalizedTypeDescriptionKey] error:nil];
        NSDateFormatter *when = [NSDateFormatter new];
        when.dateStyle = NSDateFormatterLongStyle;
        when.timeStyle = NSDateFormatterShortStyle;
        when.doesRelativeDateFormatting = YES;
        [when stringFromDate:NSDate.date];
        [NSByteCountFormatter stringFromByteCount:1 countStyle:NSByteCountFormatterCountStyleFile];
        MDItemRef item = MDItemCreateWithURL(NULL, (__bridge CFURLRef)url);
        if (!item) return;
        CFBridgingRelease(MDItemCopyAttribute(item, kMDItemLastUsedDate));
        CFRelease(item);
    } });
}

// What macOS and Spotlight know of the file at `path`, or an empty list when it is gone.
static NSArray<NSDictionary *> *known_of(NSString *path) {
    NSURL *url = [NSURL fileURLWithPath:path];
    NSDictionary *v = [url resourceValuesForKeys:@[NSURLLocalizedTypeDescriptionKey, NSURLFileSizeKey, NSURLIsDirectoryKey, NSURLContentModificationDateKey] error:nil];
    if (!v) return @[];
    MDItemRef item = MDItemCreateWithURL(NULL, (__bridge CFURLRef)url);
    if (!item) return @[v];
    NSDictionary *m = CFBridgingRelease(MDItemCopyAttributes(item, (__bridge CFArrayRef)@[(__bridge id)kMDItemPixelWidth, (__bridge id)kMDItemPixelHeight, (__bridge id)kMDItemDurationSeconds, (__bridge id)kMDItemNumberOfPages, (__bridge id)kMDItemLastUsedDate]));
    CFRelease(item);
    return m ? @[v, m] : @[v];
}

// Lines of a name, a tab and a value about the file at `path`, or nothing while it has not answered.
uint64_t bloodcast_file_facts(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    static BloodcastQuestion *asked;
    @autoreleasepool {
        NSString *p = bloodcast_text_of(path, len);
        BloodcastQuestion *q = question(&asked, p, kShown, ^{ return known_of(p); });
        if (!q->done) return 0;
        asked = nil;
        NSArray<NSDictionary *> *known = q->answer;
        NSDictionary *v = known.firstObject;
        if (!v) return bloodcast_put_text(@"gone\t1", out, cap);
        static NSDateFormatter *when;
        static uint32_t said_in;
        uint32_t turn;
        const char *language = bloodcast_language(&turn);
        if (!when || said_in != turn) {
            said_in = turn;
            when = [NSDateFormatter new];
            // In the language of Bloodcast, as the user's country has it. macOS goes by the languages that an app is made in.
            NSLocale *own = NSLocale.currentLocale;
            NSString *country = own.countryCode, *name = country && !strchr(language, '-') ? [NSString stringWithFormat:@"%s_%@", language, country] : @(language);
            // A locale made from its name does not know whether the user chose the other clock.
            bool whole = [[NSDateFormatter dateFormatFromTemplate:@"j" options:0 locale:own] rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"Hk"]].length;
            if (*language) when.locale = [NSLocale localeWithLocaleIdentifier:[name stringByAppendingString:whole ? @"@hours=h23" : @"@hours=h12"]];
            when.dateStyle = NSDateFormatterLongStyle;
            when.timeStyle = NSDateFormatterShortStyle;
            when.doesRelativeDateFormatting = YES;
        }
        NSMutableArray<NSString *> *all = [NSMutableArray array];
        void (^add)(NSString *, NSString *) = ^(NSString *name, NSString *value) { if (value.length) [all addObject:[NSString stringWithFormat:@"%@\t%@", name, [value stringByReplacingOccurrencesOfString:@"\n" withString:@" "]]]; };
        add(@"Where", p.stringByDeletingLastPathComponent.stringByAbbreviatingWithTildeInPath);
        add(@"Kind", v[NSURLLocalizedTypeDescriptionKey]);
        if (![v[NSURLIsDirectoryKey] boolValue]) add(@"Size", [NSByteCountFormatter stringFromByteCount:[v[NSURLFileSizeKey] longLongValue] countStyle:NSByteCountFormatterCountStyleFile]);
        NSDictionary *m = known.count > 1 ? known[1] : nil;
        if (m) {
            if (m[(__bridge id)kMDItemPixelWidth]) add(@"Dimensions", [NSString stringWithFormat:@"%@ × %@", m[(__bridge id)kMDItemPixelWidth], m[(__bridge id)kMDItemPixelHeight]]);
            double s = [m[(__bridge id)kMDItemDurationSeconds] doubleValue];
            if (s >= 1) add(@"Length", s >= 3600 ? [NSString stringWithFormat:@"%d:%02d:%02d", (int)s / 3600, (int)s / 60 % 60, (int)s % 60] : [NSString stringWithFormat:@"%d:%02d", (int)s / 60, (int)s % 60]);
            add(@"Pages", [m[(__bridge id)kMDItemNumberOfPages] stringValue]);
            if (m[(__bridge id)kMDItemLastUsedDate]) add(@"Last opened", [when stringFromDate:m[(__bridge id)kMDItemLastUsedDate]]);
        }
        add(@"Changed", [when stringFromDate:v[NSURLContentModificationDateKey]]);
        return bloodcast_put_text([all componentsJoinedByString:@"\n"], out, cap);
    }
}

// The apps that open the file at `path`, or with `https:` a web page, the usual one first: lines of a path, a tab and a name.
static NSString *openers_of(NSString *path) {
    NSURL *url = [path isEqualToString:@"https:"] ? [NSURL URLWithString:@"https://example.org"] : [NSURL fileURLWithPath:path];
    NSURL *usual = [NSWorkspace.sharedWorkspace URLForApplicationToOpenURL:url];
    NSMutableOrderedSet<NSURL *> *apps = [NSMutableOrderedSet orderedSet];
    if (usual) [apps addObject:usual];
    [apps addObjectsFromArray:[NSWorkspace.sharedWorkspace URLsForApplicationsToOpenURL:url]];
    NSMutableArray<NSString *> *all = [NSMutableArray array];
    NSMutableSet<NSString *> *names = [NSMutableSet set];
    for (NSURL *a in apps) {
        NSString *name = [NSFileManager.defaultManager displayNameAtPath:a.path];
        if ([name hasSuffix:@".app"]) name = name.stringByDeletingPathExtension;
        if ([names containsObject:name] || all.count == 9) continue;
        [names addObject:name];
        [all addObject:[NSString stringWithFormat:@"%@\t%@", a.path, name]];
    }
    return [all componentsJoinedByString:@"\n"];
}

// Writes them, or an empty line when there are none, or `silent` when the file does not answer, or nothing until then.
uint64_t bloodcast_openers(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    static BloodcastQuestion *asked;
    @autoreleasepool {
        NSString *p = bloodcast_text_of(path, len);
        BloodcastQuestion *q = question(&asked, p, kShown, ^{ return openers_of(p); });
        if (!q->done) return is_silent(q, kLongest) ? bloodcast_put_text(@"silent", out, cap) : 0;
        asked = nil;
        return bloodcast_put_text([q->answer length] ? q->answer : @"\n", out, cap);
    }
}

#pragma mark Before something is done with a file

// Files as they go to the clipboard, with the path of each on a line, and for a single image also what is in it, so that it can
// be pasted as either. Returns nil when one is gone.
static NSArray<NSPasteboardItem *> *items_of(NSString *paths) {
    NSMutableArray<NSPasteboardItem *> *items = [NSMutableArray array];
    NSURL *url = nil;
    for (NSString *one in [paths componentsSeparatedByString:@"\n"]) {
        url = [NSURL fileURLWithPath:one];
        if (![url checkResourceIsReachableAndReturnError:nil]) return nil;
        [items addObject:[NSPasteboardItem new]];
        [items.lastObject setString:url.absoluteString forType:NSPasteboardTypeFileURL];
    }
    UTType *type = nil;
    NSNumber *size = nil;
    [url getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    // A huge one is only handed on as a file: as a picture all of it would be in memory at once.
    if (items.count == 1 && size.unsignedLongLongValue <= 64 << 20) [url getResourceValue:&type forKey:NSURLContentTypeKey error:nil];
    if ([type conformsToType:UTTypePNG]) {
        NSData *d = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:nil];
        if (d) [items[0] setData:d forType:NSPasteboardTypePNG];
    } else if ([type conformsToType:UTTypeImage]) {
        NSData *d = [[NSImage alloc] initWithContentsOfURL:url].TIFFRepresentation;
        if (d) [items[0] setData:d forType:NSPasteboardTypeTIFF];
    }
    return items;
}

// What a path is asked for: it is typed, something is done with it, or it is copied.
enum { TYPED, CHOSEN, COPIED };
static BloodcastQuestion *g_paths[COPIED + 1];

// Whether the file at `path` is there, so that nobody has to wait for it on the main thread: 1 yes, 2 no, 0 when that is not known
// yet, or 3 when it takes long. With `why` COPIED it is several, each on a line, and they are made ready for `bloodcast_file_copy`.
uint64_t bloodcast_file_ready(uint64_t why, const uint8_t *path, size_t len) {
    if (why > COPIED) return 2;
    @autoreleasepool {
        NSString *p = bloodcast_text_of(path, len);
        BloodcastQuestion *q = question(&g_paths[why], p, kDone, ^id {
            struct stat st;
            return why == COPIED ? items_of(p) : stat(p.fileSystemRepresentation, &st) == 0 ? @YES : nil;
        });
        // A large picture takes its time too.
        if (!q->done) return is_silent(q, kLongest * (why == COPIED ? 2 : 1)) ? 3 : 0;
        if (why != COPIED) g_paths[why] = nil;
        return q->answer ? 1 : 2;
    }
}

// Where each path leads in truth, in the same order: an empty line for one that leads to nothing. All stay as they are when a disk among
// them does not answer. Writes nothing while that is not known yet. Every line ends with a line feed, here and in `paths`.
uint64_t bloodcast_real_paths(const uint8_t *paths, size_t len, uint8_t *out, size_t cap) {
    static BloodcastQuestion *asked;
    @autoreleasepool {
        NSString *all = bloodcast_text_of(paths, len);
        BloodcastQuestion *q = question(&asked, all, kShown, ^id {
            NSMutableString *real = [NSMutableString string];
            // A name can have any other end of a line in it.
            for (NSString *one in [[all substringToIndex:MAX(all.length, 1) - 1] componentsSeparatedByString:@"\n"]) {
                char *found = one.length ? realpath(one.fileSystemRepresentation, NULL) : NULL;
                [real appendFormat:@"%@\n", found ? @(found) ?: one : @""];
                free(found);
            }
            return real;
        });
        if (!q->done) return is_silent(q, kLongest) ? bloodcast_put_text(all, out, cap) : 0;
        asked = nil;
        return bloodcast_put_text(q->answer, out, cap);
    }
}

// Puts files on the clipboard, see `items_of`. Returns 0, with nothing changed, when one is gone.
uint64_t bloodcast_file_copy(const uint8_t *path, size_t len) {
    @autoreleasepool {
        NSString *p = bloodcast_text_of(path, len);
        BloodcastQuestion *q = g_paths[COPIED];
        NSArray *items = q && q->done && [q->about isEqualToString:p] ? q->answer : items_of(p);
        g_paths[COPIED] = nil;
        if (!items) return 0;
        NSPasteboard *pb = NSPasteboard.generalPasteboard;
        [pb clearContents];
        return [pb writeObjects:items];
    }
}
