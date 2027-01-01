// Files, screenshots and pictures: asking Spotlight, thumbnails, Quick Look, what a file is, the text in
// screenshots, and copied pictures. Everything happens on this Mac, off the main thread where it can take a
// while, and `bloodcast_wake_loop` tells the loop to come for the outcome.
#import "shared.h"
#import <CoreServices/CoreServices.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import <QuickLookUI/QuickLookUI.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <Vision/Vision.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <sys/stat.h>

// Spotlight stops at this many matches on the whole Mac, and only then leaves out those outside the place that
// is searched. So it is far above what is needed, and the newest come first.
static const CFIndex kGather = 50000;
static const NSUInteger kShots = 3000;
// One more than are shown, which tells that there are more: `MOST_FILES` in `look.blood`.
static const NSUInteger kListed = 91;
// A letter or two is in nearly every name, so words shorter than this have to start one.
static const NSUInteger kShort = 3;

// Text in screenshots, by path, with the time the file was last changed in front.
static NSMutableDictionary<NSString *, NSString *> *g_texts;
static NSTask *g_reader;
static NSUInteger g_unread;
// When the reader was started, until it gives its first answer.
static CFAbsoluteTime g_first_since;

#pragma mark Looking for files

// To look inside files can take seconds, and nobody who looks for a name should wait for that.
static dispatch_queue_t search_queue(bool inside) {
    static dispatch_queue_t q[2];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        for (int i = 0; i < 2; i++) q[i] = dispatch_queue_create("bloodcast.search", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    });
    return q[inside];
}

static NSString *quoted(NSString *word) {
    NSMutableString *s = [word mutableCopy];
    for (NSString *c in @[@"\\", @"\"", @"*", @"'"]) [s replaceOccurrencesOfString:c withString:[@"\\" stringByAppendingString:c] options:0 range:NSMakeRange(0, s.length)];
    return s;
}

static NSArray<NSString *> *words_in(NSString *query) {
    return [[query componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceCharacterSet] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]];
}

#include "file_kinds.inc"

// macOS has two ways to write the same place. This is the short one.
static NSString *short_path(NSString *path) {
    NSString *data = @"/System/Volumes/Data/";
    return [path hasPrefix:data] ? [path substringFromIndex:data.length - 1] : path;
}

// Whether a file is in one of the folders that are left out: `places` has them after the place.
static bool is_left_out(NSString *path, NSArray<NSString *> *places) {
    path = short_path(path);
    for (NSUInteger i = 1; i < places.count; i++) if ([path hasPrefix:places[i]] && (path.length == places[i].length || [path characterAtIndex:places[i].length] == '/')) return true;
    return false;
}

static NSArray<NSString *> *scope_for(NSString *place) {
    NSString *home = NSHomeDirectory();
    if ([place isEqualToString:@"mac"]) return nil;
    if ([place isEqualToString:@"documents"]) return @[[home stringByAppendingPathComponent:@"Desktop"], [home stringByAppendingPathComponent:@"Documents"], [home stringByAppendingPathComponent:@"Downloads"]];
    return @[home];
}

// Parts of apps, caches and what tools keep for themselves are nobody's files.
static bool is_clutter(NSString *path) {
    if ([path containsString:@"/node_modules/"] || [path containsString:@"/."] || [path containsString:@".app/"]) return true;
    path = short_path(path);
    // Only the system's own and that of each person, since a folder of books may have the same name.
    NSArray<NSString *> *parts = path.pathComponents;
    bool library = [path hasPrefix:@"/Library/"] || [path hasPrefix:@"/System/Library/"] || [path hasPrefix:[NSHomeDirectory() stringByAppendingString:@"/Library/"]]
        || (parts.count > 4 && [parts[1] isEqualToString:@"Users"] && [parts[3] isEqualToString:@"Library"]);
    // Files in iCloud Drive live there too.
    return library && ![path containsString:@"/Library/Mobile Documents/"] && ![path containsString:@"/Library/CloudStorage/"];
}

static const NSStringCompareOptions kLoose = NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch;

static NSCharacterSet *signs(void) {
    static NSCharacterSet *all;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ all = NSCharacterSet.alphanumericCharacterSet.invertedSet; });
    return all;
}

// Without signs, and without accents that stand apart from their letter.
static NSUInteger letters_in(NSString *text) {
    NSUInteger n = 0;
    for (NSUInteger i = 0; i < text.length; i++) {
        unichar c = [text characterAtIndex:i];
        n += (c < 0x300 || c > 0x36F) && ![signs() characterIsMember:c];
    }
    return n;
}

// What is typed, ready to be compared with thousands of names.
typedef struct { NSArray<NSString *> *words; NSString *all; NSUInteger letters; } Typed;

static Typed typed_as(NSArray<NSString *> *words) {
    NSString *all = [words componentsJoinedByString:@" "];
    return (Typed){ words, all, letters_in(all) };
}

// How well a name fits: whole, whole but for its signs, from its start, from the start of a word, or anywhere.
static double fit_in(NSString *name, Typed t) {
    double sum = 0;
    bool starts = true;
    for (NSString *w in t.words) {
        NSRange r = [name rangeOfString:w options:kLoose];
        if (r.location == NSNotFound) return -1;
        bool start = r.location == 0 || [signs() characterIsMember:[name characterAtIndex:r.location - 1]];
        starts = starts && start;
        sum += r.location == 0 ? 3 : start ? 2 : 1;
    }
    NSString *bare = name.stringByDeletingPathExtension;
    // Only a name with little more in it can be all of it.
    if (starts && bare.length <= 2 * t.all.length + 4) {
        if ([bare compare:t.all options:kLoose] == NSOrderedSame || [name compare:t.all options:kLoose] == NSOrderedSame) return 7.5;
        if (t.letters && (letters_in(bare) == t.letters || letters_in(name) == t.letters)) return 6;
    }
    return sum / t.words.count + 0.5 * MIN(1.0, (double)t.all.length / MAX(1, bare.length));
}

// ł, ø, đ and ß are letters of their own for macOS, though not for Spotlight, and a curly apostrophe is another sign.
static NSString *latin(NSString *text) { return [text stringByApplyingTransform:@"Latin-ASCII" reverse:NO] ?: text; }

// `plain` is what is typed in plain letters.
static double fit_of(NSString *name, Typed typed, Typed plain) {
    double fit = fit_in(name, typed);
    return fit < 0 ? fit_in(latin(name), plain) : fit;
}

// Has the newest matches come first, by the date `by`, also when there are more than Spotlight may give.
CF_RETURNS_RETAINED static MDQueryRef newest_first(NSString *condition, NSArray *values, CFStringRef by) {
    MDQueryRef q = MDQueryCreate(NULL, (__bridge CFStringRef)condition, (__bridge CFArrayRef)values, (__bridge CFArrayRef)@[(__bridge id)by]);
    if (!q) return NULL;
    MDQuerySetSortOptionFlagsForAttribute(q, by, kMDQueryReverseSortOrderFlag);
    MDQuerySetMaxCount(q, kGather);
    return q;
}

static NSString *line_for(NSString *path, char kind, NSDate *when, long long size) {
    static NSDateFormatter *time, *day;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        time = [NSDateFormatter new];
        time.dateStyle = NSDateFormatterNoStyle;
        time.timeStyle = NSDateFormatterShortStyle;
        day = [NSDateFormatter new];
        day.dateStyle = NSDateFormatterFullStyle;
        day.timeStyle = NSDateFormatterNoStyle;
        day.doesRelativeDateFormatting = YES;
    });
    return [NSString stringWithFormat:@"%@\t%c\t%lld\t%lld\t%@\t%@", path, kind, (long long)when.timeIntervalSince1970, size, [time stringFromDate:when], [day stringFromDate:when]];
}

static void look_in(MDQueryRef q, NSString *place) { MDQuerySetSearchScope(q, (__bridge CFArrayRef)(scope_for(place) ?: @[(__bridge id)kMDQueryScopeComputer]), 0); }

typedef struct { double rank; CFIndex at; CFAbsoluteTime when; } Ranked;

static int best_first(const void *a, const void *b) {
    const Ranked *x = a, *y = b;
    return x->rank != y->rank ? (x->rank < y->rank ? 1 : -1) : x->at < y->at ? -1 : x->at > y->at;
}

static NSArray<NSString *> *find_files(NSString *query, char kind, NSString *place, NSUInteger most) {
    NSArray<NSString *> *words = words_in(query);
    NSString *kind_word = folder_word(words);
    NSMutableArray<NSString *> *all = [NSMutableArray array], *latin_words = [NSMutableArray array], *but_kind = [NSMutableArray array];
    for (NSString *w in words) {
        [latin_words addObject:latin(w)];
        if (w != kind_word) [but_kind addObject:latin(w)];
    }
    Typed typed = typed_as(words), plain = typed_as(latin_words), folder = typed_as(but_kind);
    for (NSString *w in words) {
        NSString *fits = [NSString stringWithFormat:w.length < kShort ? @"\"%@*\"cdw" : @"\"*%@*\"cd", quoted(w)];
        // By its file name macOS finds no sign at the end of a word, and no apostrophe near its start.
        bool shown = [signs() characterIsMember:[w characterAtIndex:w.length - 1]] || [w rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"'’"]].location != NSNotFound;
        NSString *named = [NSString stringWithFormat:@"%@ == %@", shown ? @"kMDItemDisplayName" : @"kMDItemFSName", fits];
        [all addObject:w == kind_word ? [NSString stringWithFormat:@"(%@ || %@)", named, condition_for('d')] : named];
    }
    NSString *only = condition_for(kind);
    if (only) [all addObject:only];
    if (!words.count) [all addObject:only ? @"kMDItemFSContentChangeDate >= $time.today(-60)" : @"kMDItemLastUsedDate >= $time.today(-60)"];
    if (kind != 'd' && !words.count) [all addObject:@"kMDItemContentTypeTree != \"public.folder\""];
    [all addObject:@"kMDItemContentTypeTree != \"com.apple.application\""];
    NSArray *values = @[(__bridge id)kMDItemFSName, (__bridge id)kMDItemFSContentChangeDate, (__bridge id)kMDItemLastUsedDate, (__bridge id)kMDItemFSSize, (__bridge id)kMDItemContentTypeTree];
    MDQueryRef q = newest_first([all componentsJoinedByString:@" && "], values, words.count || only ? kMDItemFSContentChangeDate : kMDItemLastUsedDate);
    if (!q) return @[];
    NSArray<NSString *> *places = [place componentsSeparatedByString:@"\x1F"];
    look_in(q, places[0]);
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    if (MDQueryExecute(q, kMDQuerySynchronous)) {
        CFIndex n = MDQueryGetResultCount(q);
        Ranked *ranked = calloc((size_t)MAX(n, 1), sizeof *ranked);
        CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
        for (CFIndex i = 0; i < n; i++) {
            NSString *name = (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, kMDItemFSName, i);
            NSDate *used = (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, kMDItemLastUsedDate, i), *changed = (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, kMDItemFSContentChangeDate, i);
            // Not at all is long ago.
            CFAbsoluteTime when = MAX(used ? used.timeIntervalSinceReferenceDate : -HUGE_VAL, changed ? changed.timeIntervalSinceReferenceDate : -HUGE_VAL);
            double days = MIN(MAX(0, (now - when) / 86400), 100000);
            double fit = words.count ? fit_of(name ?: @"", typed, plain) : 0;
            if (fit < 0 && kind_word) fit = fit_in(latin(name ?: @""), folder);
            // What was used lately is worth about as much as a better place in the name.
            ranked[i] = (Ranked){ words.count ? fit + 1.2 / (1 + days / 14) : -days, i, isfinite(when) ? when : NSDate.distantPast.timeIntervalSinceReferenceDate };
        }
        qsort(ranked, (size_t)n, sizeof *ranked, best_first);
        for (CFIndex at = 0; at < n && out.count < most; at++) {
            CFIndex i = ranked[at].at;
            MDItemRef item = (MDItemRef)MDQueryGetResultAtIndex(q, i);
            NSString *path = CFBridgingRelease(MDItemCopyAttribute(item, kMDItemPath));
            if (!path || is_clutter(path) || is_left_out(path, places) || [path containsString:@"\t"] || [path containsString:@"\n"]) continue;
            NSArray *tree = (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, kMDItemContentTypeTree, i);
            NSNumber *size = (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, kMDItemFSSize, i);
            [out addObject:line_for(path, kind_of(tree, path, size.longLongValue), [NSDate dateWithTimeIntervalSinceReferenceDate:ranked[at].when], size.longLongValue)];
        }
        free(ranked);
    }
    CFRelease(q);
    return out;
}

#include "found_apps.inc"

static _Atomic uint64_t g_asked;

// Files that have every word in them, those that were changed last first. It ends when something newer than `mine` was asked for.
static NSArray<NSString *> *find_inside(NSString *query, NSString *place, uint64_t mine) {
    NSMutableArray<NSString *> *all = [NSMutableArray arrayWithObject:@"kMDItemContentTypeTree != \"com.apple.application\""], *out = [NSMutableArray array];
    for (NSString *w in words_in(query)) [all addObject:[NSString stringWithFormat:@"kMDItemTextContent == \"%@*\"cdw", quoted(w)]];
    NSArray<NSString *> *places = [place componentsSeparatedByString:@"\x1F"];
    // A common word is in tens of thousands, which takes seconds. The newest few thousand nearly always have enough.
    for (CFIndex most = 5000; out.count < kListed && most <= kGather && atomic_load(&g_asked) == mine; most *= 10) {
        MDQueryRef q = all.count > 1 ? newest_first([all componentsJoinedByString:@" && "], nil, kMDItemFSContentChangeDate) : NULL;
        if (!q) break;
        MDQuerySetMaxCount(q, most);
        look_in(q, places[0]);
        [out removeAllObjects];
        CFIndex n = MDQueryExecute(q, kMDQuerySynchronous) ? MDQueryGetResultCount(q) : 0;
        for (CFIndex i = 0; i < n && out.count < kListed && atomic_load(&g_asked) == mine; i++) {
            @autoreleasepool {
                MDItemRef item = (MDItemRef)MDQueryGetResultAtIndex(q, i);
                NSString *path = CFBridgingRelease(MDItemCopyAttribute(item, kMDItemPath));
                if (!path || is_clutter(path) || is_left_out(path, places) || [path containsString:@"\t"] || [path containsString:@"\n"]) continue;
                NSDate *changed = CFBridgingRelease(MDItemCopyAttribute(item, kMDItemFSContentChangeDate));
                NSNumber *size = CFBridgingRelease(MDItemCopyAttribute(item, kMDItemFSSize));
                [out addObject:line_for(path, kind_of(CFBridgingRelease(MDItemCopyAttribute(item, kMDItemContentTypeTree)), path, size.longLongValue), changed, size.longLongValue)];
            }
        }
        CFRelease(q);
    }
    return out;
}

static NSString *key_of(NSString *path, NSDate *changed) { return [NSString stringWithFormat:@"%lld:%@", (long long)changed.timeIntervalSince1970, path]; }

static void read_texts(NSArray<NSString *> *keys, uint64_t since);
static void load_texts(uint64_t since);

// Every screenshot: when it was made, its path, when it changed, its size and what it is.
static NSArray<NSArray *> *known_shots(void) {
    NSMutableArray<NSArray *> *out = [NSMutableArray array];
    MDQueryRef q = newest_first(@"kMDItemIsScreenCapture == 1", @[(__bridge id)kMDItemFSCreationDate, (__bridge id)kMDItemFSContentChangeDate, (__bridge id)kMDItemFSSize, (__bridge id)kMDItemContentTypeTree], kMDItemFSCreationDate);
    if (!q) return out;
    MDQuerySetSearchScope(q, (__bridge CFArrayRef)@[NSHomeDirectory()], 0);
    for (CFIndex i = 0, n = MDQueryExecute(q, kMDQuerySynchronous) ? MDQueryGetResultCount(q) : 0; i < n; i++) {
        NSString *path = CFBridgingRelease(MDItemCopyAttribute((MDItemRef)MDQueryGetResultAtIndex(q, i), kMDItemPath));
        id (^value)(CFStringRef) = ^id(CFStringRef name) { return (__bridge id)MDQueryGetAttributeValueOfResultAtIndex(q, name, i); };
        if (path) [out addObject:@[value(kMDItemFSCreationDate) ?: NSDate.distantPast, path, value(kMDItemFSContentChangeDate) ?: NSDate.distantPast, value(kMDItemFSSize) ?: @0, value(kMDItemContentTypeTree) ?: @[]]];
    }
    CFRelease(q);
    return out;
}

// Those of `shots` that fit, newest first. A word fits its name, the text in it, or the day it was taken, as "friday",
// "yesterday" or "december".
static NSArray<NSString *> *shots_from(NSArray<NSArray *> *shots, NSString *query, bool read, uint64_t since) {
    NSMutableArray<NSString *> *out = [NSMutableArray array], *unread = [NSMutableArray array];
    NSArray<NSString *> *words = words_in(query);
    static NSDateFormatter *day;
    if (!day) { day = [NSDateFormatter new]; day.dateFormat = @"EEEE d MMMM yyyy"; }
    for (NSArray *a in [shots sortedArrayUsingComparator:^NSComparisonResult(NSArray *x, NSArray *y) { return [y[0] compare:x[0]]; }]) {
        NSString *path = a[1], *key = key_of(path, a[2]), *text = nil;
        if (is_clutter(path) || [path containsString:@"\t"] || [path containsString:@"\n"]) continue;
        char kind = kind_of(a[4], path, LLONG_MAX);
        @synchronized (NSApp) { text = g_texts[key]; }
        if (!text && kind == 'i' && unread.count < 400) [unread addObject:key];
        NSString *hay = !words.count ? @"" : [@[path.lastPathComponent, text ?: @"", [day stringFromDate:a[0]], [NSCalendar.currentCalendar isDateInToday:a[0]] ? @"today" : [NSCalendar.currentCalendar isDateInYesterday:a[0]] ? @"yesterday" : @""] componentsJoinedByString:@" "];
        bool fits = true;
        for (NSString *w in words) fits = fits && [hay rangeOfString:w options:NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch].location != NSNotFound;
        if (fits && out.count < kShots) [out addObject:line_for(path, kind, a[0], [a[3] longLongValue])];
    }
    if (read && unread.count) dispatch_async(dispatch_get_main_queue(), ^{ read_texts(unread, since); });
    return out;
}

// Counts how often the texts were let go, so that a search or a reading that was under way then keeps nothing.
static _Atomic uint64_t g_forgotten;
static NSString *g_found;

// Whether Spotlight knows any folder in `place`. It knows none while it is off, and when it has just begun.
static bool spotlight_knows(NSString *place) {
    MDQueryRef q = MDQueryCreate(NULL, CFSTR("kMDItemContentTypeTree == \"public.folder\""), NULL, NULL);
    if (!q) return false;
    MDQuerySetSearchScope(q, (__bridge CFArrayRef)@[place], 0);
    MDQuerySetMaxCount(q, 1);
    bool any = MDQueryExecute(q, kMDQuerySynchronous) && MDQueryGetResultCount(q);
    CFRelease(q);
    return any;
}

static NSString *refused_folder(int as);
static bool was_cut_short(void);

// Hands over what was found, or why there is nothing, unless something newer than `mine` was asked for.
static void hand_over(NSArray<NSString *> *asked, NSArray<NSString *> *lines, uint64_t mine) {
    if (!lines.count) {
        NSString *why = [asked[3] hasSuffix:@"o"] ? refused_folder(EPERM) ?: [asked[1] isEqualToString:@"w"] && was_cut_short() ? @"long" : nil : spotlight_knows(NSHomeDirectory()) ? nil : @"spotlight";
        if (why) lines = @[[@"?\t" stringByAppendingString:why]];
    }
    NSString *all = [[@[[asked componentsJoinedByString:@"\t"]] arrayByAddingObjectsFromArray:lines] componentsJoinedByString:@"\n"];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (atomic_load(&g_asked) != mine) return;
        g_found = all;
        bloodcast_wake_loop();
    });
}

static void look_in_list(NSArray<NSString *> *p, uint64_t mine, uint64_t since);

// Looks for files, in the background. `what` is, line by line: "files", "few" or "screenshots", what kind of
// file as a letter, "-" for any or "w" for the words in it, the place with what is left out there behind 0x1F, whether to read the text in screenshots as 1 or 0, with an "o" behind to ask no Spotlight but look in the own list, and the query. A newer request
// takes the place of an older one, and an empty one only ends that. The outcome comes through `bloodcast_found`.
void bloodcast_look_for(const uint8_t *what, size_t len) {
    NSArray<NSString *> *p = [bloodcast_text_of(what, len) componentsSeparatedByString:@"\n"];
    uint64_t mine = atomic_fetch_add(&g_asked, 1) + 1, since = g_forgotten;
    if (p.count < 5) return;
    bool own = [p[3] hasSuffix:@"o"];
    dispatch_async(search_queue([p[1] isEqualToString:@"w"] && !own), ^{
        if (atomic_load(&g_asked) != mine) return;
        @autoreleasepool {
            if ([p[0] isEqualToString:@"screenshots"]) load_texts(since);
            if (own) { look_in_list(p, mine, since); return; }
            hand_over(p, [p[0] isEqualToString:@"screenshots"] ? shots_from(known_shots(), p[4], [p[3] hasPrefix:@"1"], since)
                : [p[1] isEqualToString:@"w"] ? find_inside(p[4], p[2], mine)
                : find_files(p[4], [p[1] isEqualToString:@"-"] ? 0 : (char)[p[1] characterAtIndex:0], p[2], [p[0] isEqualToString:@"few"] ? 5 : kListed), mine);
        }
    });
}

// Writes what was found, once: a line with the request, its parts separated by tabs, then for each file its path,
// kind, time and size. When there is none, "?" and why: "spotlight", the folder that macOS guards, or "long" when texts were not read to their end. Returns the length, or 0 while there is nothing new. When `out` is too small it only
// returns the length.
uint64_t bloodcast_found(uint8_t *out, size_t cap) {
    if (!g_found) return 0;
    size_t need = [g_found lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (need > cap) return need;
    uint64_t n = bloodcast_put_text(g_found, out, cap);
    g_found = nil;
    return n;
}

#pragma mark One folder

// Apps, and documents that are folders inside. Only names with an ending are.
static bool folder_is_file(const char *folder, const char *name) {
    if (!strchr(name + 1, '.')) return false;
    @autoreleasepool {
        NSString *path = [@(folder) stringByAppendingPathComponent:@(name)];
        NSNumber *package = nil;
        [[NSURL fileURLWithPath:path isDirectory:YES] getResourceValue:&package forKey:NSURLIsPackageKey error:nil];
        return package.boolValue;
    }
}
#include "../folders.inc"
static NSString *cache_path(void);
#include "own_list.inc"

#pragma mark The text in screenshots

// Reading text takes a lot of memory for a while, so a second Bloodcast does it, and gives everything back when
// it ends. It reads paths and answers each with the path, a tab and the text on one line.
#define READER "--read-text"
// The same for one picture, which comes as its input. It answers with the lines.
#define READ_ONE "--read-picture"

// The lines in a picture, or nil when it is none. With `correct` a word that makes no sense becomes a likely one.
static NSArray<NSString *> *lines_in(VNImageRequestHandler *picture, BOOL correct) {
    VNRecognizeTextRequest *ask = [VNRecognizeTextRequest new];
    ask.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    ask.usesLanguageCorrection = correct;
    ask.automaticallyDetectsLanguage = YES;
    if (![picture performRequests:@[ask] error:nil]) return nil;
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (VNRecognizedTextObservation *o in ask.results) if ([o topCandidates:1].firstObject) [lines addObject:[o topCandidates:1].firstObject.string];
    return lines;
}

#include "own_inside.inc"

static bool was_cut_short(void) { return g_cut_short; }

uint64_t bloodcast_reader(void) {
    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    if (arguments.count < 2) return 0;
    if ([arguments[1] isEqualToString:@READ_ONE]) {
        NSData *d = [NSFileHandle.fileHandleWithStandardInput readDataToEndOfFile];
        NSArray<NSString *> *lines = d.length ? lines_in([[VNImageRequestHandler alloc] initWithData:d options:@{}], YES) : nil;
        if (!lines) exit(1);
        printf("%s\n", [lines componentsJoinedByString:@"\n"].UTF8String);
        return 1;
    }
    if (![arguments[1] isEqualToString:@READER]) return 0;
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;
    while ((n = getline(&line, &cap, stdin)) > 0) {
        @autoreleasepool {
            NSString *path = [[NSString alloc] initWithBytes:line length:(NSUInteger)(line[n - 1] == '\n' ? n - 1 : n) encoding:NSUTF8StringEncoding];
            if (!path) continue;
            if (document_kind(path.UTF8String)) {
                NSData *text = text_of_document(path);
                if (!text) exit(1);
                printf("%s\t%.*s\n", path.UTF8String, (int)text.length, (const char *)text.bytes);
                fflush(stdout);
                continue;
            }
            NSArray<NSString *> *words = lines_in([[VNImageRequestHandler alloc] initWithURL:[NSURL fileURLWithPath:path] options:@{}], NO);
            NSString *text = [[words ?: @[] componentsJoinedByString:@" "] stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
            // Not in the middle of a character.
            if (text.length > 6000) text = [text substringToIndex:[text rangeOfComposedCharacterSequenceAtIndex:6000].location];
            printf("%s\t%s\n", path.UTF8String, text.UTF8String);
            fflush(stdout);
        }
    }
    free(line);
    return 1;
}

static NSString *cache_path(void) {
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/io.github.chloevpin.bloodcast/screenshots.tsv"];
}

static void save_texts(void);

// The texts are kept between starts in a file that only the user can read. Those of files that changed or went
// are left out.
static void load_texts(uint64_t since) {
    if (g_texts) return;
    NSMutableDictionary *all = [NSMutableDictionary dictionary];
    bool dropped = false;
    for (NSString *line in [[NSString stringWithContentsOfFile:cache_path() encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) {
        NSRange tab = [line rangeOfString:@"\t"], colon = [line rangeOfString:@":"];
        if (tab.location == NSNotFound || colon.location == NSNotFound || colon.location + 1 >= tab.location) continue;
        NSString *key = [line substringToIndex:tab.location];
        struct stat now;
        if (stat([key substringFromIndex:colon.location + 1].fileSystemRepresentation, &now) == 0 && now.st_mtimespec.tv_sec == line.longLongValue) all[key] = [line substringFromIndex:tab.location + 1];
        else dropped = true;
    }
    @synchronized (NSApp) {
        g_texts = g_forgotten == since ? all : [NSMutableDictionary dictionary];
        // What was in a screenshot goes with it.
        if (dropped && g_forgotten == since) save_texts();
    }
}

static void save_texts(void) {
    NSMutableString *all = [NSMutableString string];
    @synchronized (NSApp) { [g_texts enumerateKeysAndObjectsUsingBlock:^(NSString *k, NSString *t, BOOL *stop) { (void)stop; [all appendFormat:@"%@\t%@\n", k, t]; }]; }
    NSString *path = cache_path(), *half = [path stringByAppendingString:@".new"];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
    unlink(half.fileSystemRepresentation);
    int fd = open(half.fileSystemRepresentation, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    NSData *d = [all dataUsingEncoding:NSUTF8StringEncoding];
    bool whole = write(fd, d.bytes, d.length) == (ssize_t)d.length;
    if (close(fd) != 0) whole = false;
    if (!whole || rename(half.fileSystemRepresentation, path.fileSystemRepresentation) != 0) unlink(half.fileSystemRepresentation);
}

// Has the texts of the screenshots `keys` read, one after the other, unless they were let go after `since`.
static void read_texts(NSArray<NSString *> *keys, uint64_t since) {
    const char *self = bloodcast_self_path();
    if (g_reader || !self || g_forgotten != since) return;
    NSTask *t = [NSTask new];
    t.executableURL = [NSURL fileURLWithPath:@(self)];
    t.arguments = @[@READER];
    t.qualityOfService = NSQualityOfServiceUtility;
    NSPipe *in = [NSPipe pipe], *out = [NSPipe pipe];
    t.standardInput = in;
    t.standardOutput = out;
    t.standardError = NSFileHandle.fileHandleWithNullDevice;
    if (![t launchAndReturnError:nil]) return;
    fcntl(in.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1);
    g_reader = t;
    g_unread = keys.count;
    g_first_since = CFAbsoluteTimeGetCurrent();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        // One at a time: what waits in the pipe could fill it up on both ends.
        int copy = dup(out.fileHandleForReading.fileDescriptor);
        FILE *from = copy < 0 ? NULL : fdopen(copy, "r");
        char *line = NULL;
        size_t cap = 0;
        NSUInteger done = 0;
        for (NSString *k in keys) {
            NSString *path = [k substringFromIndex:[k rangeOfString:@":"].location + 1];
            NSData *d = [[path stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
            if (!from || write(in.fileHandleForWriting.fileDescriptor, d.bytes, d.length) != (ssize_t)d.length) break;
            ssize_t n = getline(&line, &cap, from);
            if (n <= 0) break;
            NSString *said = [[NSString alloc] initWithBytes:line length:(NSUInteger)(n - 1) encoding:NSUTF8StringEncoding];
            NSRange tab = [said rangeOfString:@"\t"];
            NSString *text = said && tab.location != NSNotFound ? [said substringFromIndex:tab.location + 1] : @"";
            @synchronized (NSApp) {
                if (g_forgotten != since) break;
                g_texts[k] = text;
                // Quitting halfway must not cost all of it.
                if (++done % 25 == 0) save_texts();
            }
            dispatch_async(dispatch_get_main_queue(), ^{ if (g_unread) g_unread--; g_first_since = 0; bloodcast_wake_loop(); });
        }
        free(line);
        if (from) fclose(from);
        [out.fileHandleForReading closeFile];
        [in.fileHandleForWriting closeFile];
        stop_task(t);
        @synchronized (NSApp) { if (g_forgotten == since) save_texts(); }
        dispatch_async(dispatch_get_main_queue(), ^{ g_reader = nil; g_unread = 0; g_first_since = 0; bloodcast_wake_loop(); });
    });
}

// How many screenshots are still to be read.
uint64_t bloodcast_texts_unread(void) { return g_unread; }

// Whether the first one takes long. macOS then gets its text recognition ready for a new app, for up to a minute.
uint64_t bloodcast_texts_state(void) { return g_first_since > 0 && CFAbsoluteTimeGetCurrent() - g_first_since > 3; }

// Stops reading, and forgets every text, also on disk.
void bloodcast_texts_forget(void) {
    [g_reader terminate];
    @synchronized (NSApp) {
        g_forgotten++;
        [g_texts removeAllObjects];
        NSString *path = cache_path();
        [NSFileManager.defaultManager removeItemAtPath:path error:nil];
        [NSFileManager.defaultManager removeItemAtPath:[path stringByAppendingString:@".new"] error:nil];
    }
}

#pragma mark Copied pictures

static NSMutableDictionary<NSNumber *, NSData *> *g_pictures;

void bloodcast_keep_picture(uint64_t name, NSData *png) {
    if (!g_pictures) g_pictures = [NSMutableDictionary dictionary];
    g_pictures[@(name)] = png;
}

// Puts a kept picture back on the clipboard. Returns 0 when it is gone.
uint64_t bloodcast_picture_copy(uint64_t name) {
    NSData *d = g_pictures[@(name)];
    if (!d) return 0;
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb clearContents];
    return [pb setData:d forType:NSPasteboardTypePNG];
}

NSData *bloodcast_picture(uint64_t name) { return g_pictures[@(name)]; }

// Lets go of every picture but those in `keep`, numbers separated by spaces.
void bloodcast_pictures_keep(const uint8_t *keep, size_t len) {
    if (!g_pictures.count) return;
    if ([bloodcast_text_of(keep, len) isEqualToString:@"0"]) { [g_pictures removeAllObjects]; return; }
    NSSet<NSString *> *names = [NSSet setWithArray:[bloodcast_text_of(keep, len) componentsSeparatedByString:@" "]];
    for (NSNumber *n in g_pictures.allKeys) if (![names containsObject:n.stringValue]) [g_pictures removeObjectForKey:n];
}

// Reads the text in the picture at `path`, or with none in the copied picture `name`, for `bloodcast_run_read`. Returns
// the number of the run, or 0 when the picture is gone.
uint64_t bloodcast_read_picture(uint64_t name, const uint8_t *path, size_t len) {
    const char *self = bloodcast_self_path();
    NSData *d = len ? nil : g_pictures[@(name)];
    int in = -1, to = -1, ends[2];
    if (!self) return 0;
    if (len) in = open(bloodcast_text_of(path, len).fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    else if (d && pipe(ends) == 0) {
        in = ends[0];
        to = ends[1];
        fcntl(in, F_SETFD, FD_CLOEXEC);
        fcntl(to, F_SETFD, FD_CLOEXEC);
        fcntl(to, F_SETNOSIGPIPE, 1);
    }
    if (in < 0) return 0;
    uint64_t run = bloodcast_spawn_kept(self, (char *[]){(char *)self, READ_ONE, NULL}, in);
    close(in);
    // What was copied never reaches the disk. A pipe only holds the start of it, so this waits for the reader.
    if (to >= 0) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        for (size_t done = 0; run && done < d.length;) {
            ssize_t n = write(to, (const char *)d.bytes + done, d.length - done);
            if (n > 0) done += (size_t)n;
            else if (errno != EINTR) break;
        }
        close(to);
    });
    return run;
}

// The pictures as one block of bytes and back, for the hand-over to a fresh Bloodcast: each with its length first.
NSData *bloodcast_pictures_packed(void) {
    NSMutableData *all = [NSMutableData data];
    for (NSData *d in g_pictures.allValues) {
        uint64_t n = d.length;
        [all appendBytes:&n length:sizeof n];
        [all appendData:d];
    }
    return all;
}
void bloodcast_pictures_unpack(const uint8_t *bytes, size_t len) {
    if (!g_pictures && len) g_pictures = [NSMutableDictionary dictionary];
    while (len > sizeof(uint64_t)) {
        uint64_t n;
        memcpy(&n, bytes, sizeof n);
        if (n == 0) return;
        bytes += sizeof n;
        len -= sizeof n;
        if (n > len) return;
        NSData *d = [NSData dataWithBytes:bytes length:n];
        g_pictures[@(bloodcast_picture_name(d))] = d;
        bytes += n;
        len -= n;
    }
}

#pragma mark Thumbnails

// Finished ones that nobody came for yet, by what was asked for. A null is one that cannot be made.
static NSMutableDictionary<NSString *, id> *g_thumbs;
static NSMutableSet<NSString *> *g_making;

// The colors as they are, without how much of them is seen.
static void straighten(uint8_t *out, size_t count) {
    for (size_t i = 0; i < count; i++) {
        uint8_t *p = out + i * 4;
        if (p[3] > 0 && p[3] < 255) for (int k = 0; k < 3; k++) p[k] = (uint8_t)MIN(255, (p[k] * 255 + p[3] / 2) / p[3]);
    }
}

#include "../drawn_picture.inc"

static void fill_thumb(CGImageRef image, double w, double h, double scale, double radius, uint8_t *out) {
    size_t pw = (size_t)lround(w * scale), ph = (size_t)lround(h * scale);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(out, pw, ph, 8, pw * 4, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    if (!c) return;
    double iw = CGImageGetWidth(image), ih = CGImageGetHeight(image), by = MIN(MIN(pw / iw, ph / ih), scale);
    double dw = MAX(1, round(iw * by)), dh = MAX(1, round(ih * by));
    CGRect at = CGRectMake(floor((pw - dw) / 2), floor((ph - dh) / 2), dw, dh);
    CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
    double r = MIN(corner_of(radius, dw / scale, dh / scale) * scale, MIN(dw, dh) / 2);
    CGPathRef round_ = CGPathCreateWithRoundedRect(at, r, r, NULL);
    CGContextSaveGState(c);
    CGContextAddPath(c, round_);
    CGContextClip(c);
    CGContextDrawImage(c, at, image);
    CGContextRestoreGState(c);
    CGPathRelease(round_);
    CGContextRelease(c);
    straighten(out, pw * ph);
}

#include "extension_pictures.inc"

// Draws the picture of a file, or of the kept picture `#number`, into a box of `w` x `h` points at `scale`, as
// straight-alpha sRGB RGBA. Returns 1 when it is there, 0 while it is being made, or 2 when there is none.
uint64_t bloodcast_thumb(const uint8_t *name, size_t len, float w, float h, float scale, float radius, uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSString *n = bloodcast_text_of(name, len);
        size_t need = (size_t)lround(w * scale) * (size_t)lround(h * scale) * 4;
        if (!n || need > cap) return 2;
        memset(out, 0, need);
        NSNumber *copy = [n hasPrefix:@"#"] ? @([n substringFromIndex:1].longLongValue) : nil;
        NSData *d = copy ? g_pictures[copy] : nil;
        if (copy && !d) return 2;
        NSString *key = [NSString stringWithFormat:@"%.0f %.0f %.1f %@", w, h, scale, n];
        if (!g_thumbs) { g_thumbs = [NSMutableDictionary dictionary]; g_making = [NSMutableSet set]; }
        id done = g_thumbs[key];
        if (done) {
            [g_thumbs removeObjectForKey:key];
            if (done == NSNull.null) return 2;
            fill_thumb((__bridge CGImageRef)done, w, h, scale, radius, out);
            return 1;
        }
        if ([g_making containsObject:key]) return 0;
        [g_making addObject:key];
        void (^take)(id) = ^(id image) {
            dispatch_async(dispatch_get_main_queue(), ^{
                [g_making removeObject:key];
                // Those that scrolled away before they were done are nobody's any more.
                if (g_thumbs.count > 40) [g_thumbs removeAllObjects];
                if (!copy || g_pictures[copy]) g_thumbs[key] = image ?: NSNull.null;
                bloodcast_wake_loop();
            });
        };
        if (copy) {
            // One after the other: a large one takes half a second and hundreds of megabytes.
            static dispatch_queue_t line;
            if (!line) line = dispatch_queue_create("copied pictures", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL_WITH_AUTORELEASE_POOL, QOS_CLASS_USER_INITIATED, 0));
            dispatch_async(line, ^{
                CGImageSourceRef s = CGImageSourceCreateWithData((__bridge CFDataRef)d, NULL);
                take(s ? CFBridgingRelease(CGImageSourceCreateThumbnailAtIndex(s, 0, (__bridge CFDictionaryRef)@{(__bridge id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (__bridge id)kCGImageSourceThumbnailMaxPixelSize: @(MAX(w, h) * scale)})) : nil);
                if (s) CFRelease(s);
            });
            return 0;
        }
        QLThumbnailGenerationRequest *ask = [[QLThumbnailGenerationRequest alloc] initWithFileAtURL:[NSURL fileURLWithPath:n] size:CGSizeMake(w, h) scale:scale representationTypes:QLThumbnailGenerationRequestRepresentationTypeThumbnail];
        [QLThumbnailGenerator.sharedGenerator generateBestRepresentationForRequest:ask completionHandler:^(QLThumbnailRepresentation *made, NSError *error) {
            (void)error;
            take((__bridge id)made.CGImage);
        }];
        return 0;
    }
}

// Moves the file at `path` to the Trash, from where it can be put back. Returns 0 when that did not work.
uint64_t bloodcast_trash(const uint8_t *path, size_t len) {
    return [NSFileManager.defaultManager trashItemAtURL:[NSURL fileURLWithPath:bloodcast_text_of(path, len)] resultingItemURL:nil error:nil];
}

#pragma mark Quick Look

@interface BloodcastLook : NSObject <QLPreviewPanelDataSource>
@property(nonatomic) NSURL *url;
@end
@implementation BloodcastLook
- (NSInteger)numberOfPreviewItemsInPreviewPanel:(QLPreviewPanel *)p { (void)p; return self.url ? 1 : 0; }
- (id<QLPreviewItem>)previewPanel:(QLPreviewPanel *)p previewItemAtIndex:(NSInteger)i { (void)p; (void)i; return self.url; }
@end

static BloodcastLook *g_look;

// Shows the file at `path` in Quick Look, above the palette, which keeps the keyboard: so the arrows go on to
// the next file, and it follows. An empty path closes it.
void bloodcast_look(const uint8_t *path, size_t len) {
    NSString *p = bloodcast_text_of(path, len);
    if (!p.length) {
        if (g_look && QLPreviewPanel.sharedPreviewPanelExists) {
            QLPreviewPanel.sharedPreviewPanel.dataSource = nil;
            [QLPreviewPanel.sharedPreviewPanel orderOut:nil];
        }
        g_look = nil;
        return;
    }
    if (!g_look) g_look = [BloodcastLook new];
    g_look.url = [NSURL fileURLWithPath:p];
    QLPreviewPanel *panel = QLPreviewPanel.sharedPreviewPanel;
    panel.dataSource = g_look;
    panel.level = bloodcast_palette_window().level + 1;
    panel.hidesOnDeactivate = NO;
    panel.becomesKeyOnlyIfNeeded = YES;
    panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    [panel reloadData];
    if (!panel.visible) [panel orderFront:nil];
}

// Whether Quick Look is on screen: 0 no, for the user can close it with its own button, 1 yes, or 2 yes, but
// another app is in front.
uint64_t bloodcast_looking(void) {
    if (!g_look || !QLPreviewPanel.sharedPreviewPanelExists || !QLPreviewPanel.sharedPreviewPanel.visible) return 0;
    return NSApp.active ? 1 : 2;
}

#pragma mark Who has the keyboard

static NSSet<NSNumber *> *g_above;

// The windows of other apps in front of the palette, such as the Dock's, without the small ones.
static NSSet<NSNumber *> *windows_above(void) {
    NSMutableSet *out = [NSMutableSet new];
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenAboveWindow, (CGWindowID)bloodcast_palette_window().windowNumber));
    for (NSDictionary *w in all) {
        CGRect r = CGRectZero;
        CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString *)kCGWindowBounds], &r);
        if (r.size.width < 200 || r.size.height < 40 || [w[(__bridge NSString *)kCGWindowOwnerPID] intValue] == getpid()) continue;
        [out addObject:w[(__bridge NSString *)kCGWindowNumber]];
    }
    return out;
}

// Goes to the Finder, as a click on another app does, for the self-check.
void bloodcast_leave(void) {
    NSRunningApplication *finder = [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.finder"].firstObject;
    if (!finder) return;
    [NSApp yieldActivationToApplication:finder];
    [finder activateWithOptions:0];
}

// The palette got the keyboard.
void bloodcast_has_keys(void) { g_above = windows_above(); }

// Where the keyboard went when the palette lost it: 0 nowhere, for macOS takes it for a moment now and then, and Quick
// Look does when it opens slowly; 1 to a window of another app that came in front, such as Spotlight's; or 2 to another
// app or window.
uint64_t bloodcast_keys_went(void) {
    // While menus are searched another app is in front all along.
    uint64_t lent = bloodcast_menus_lent();
    if (lent) return lent == 1 ? 0 : 1;
    if (!NSApp.active || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != getpid()) return 2;
    NSWindow *key = NSApp.keyWindow;
    if (key && key != bloodcast_palette_window() && ![key isKindOfClass:QLPreviewPanel.class]) return 2;
    return [windows_above() isSubsetOfSet:g_above ?: NSSet.set] ? 0 : 1;
}
