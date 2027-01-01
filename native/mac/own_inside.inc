// The words inside files without Spotlight, for those in the own list. Plain texts are read while the user waits, the newest first. Documents
// are read once, by a second Bloodcast, and what they say is kept.
#include "../inside.inc"
#include <sys/wait.h>

#pragma mark Reading a document, in the second Bloodcast

// A document that takes longer than this is given up.
#define DOCUMENT_SECONDS 20

@protocol PdfPage
- (NSString *)string;
@end
@protocol Pdf
- (instancetype)initWithURL:(NSURL *)url;
- (NSUInteger)pageCount;
- (id<PdfPage>)pageAtIndex:(NSUInteger)index;
@end

static NSString *text_of_pdf(NSURL *url) {
    // Loaded only here, for the first Bloodcast needs none of it.
    [[NSBundle bundleWithPath:@"/System/Library/Frameworks/PDFKit.framework"] load];
    id<Pdf> pdf = [(id<Pdf>)[NSClassFromString(@"PDFDocument") alloc] initWithURL:url];
    NSMutableString *all = [NSMutableString string];
    for (NSUInteger i = 0; i < pdf.pageCount && all.length < INSIDE_MOST; i++) @autoreleasepool { [all appendFormat:@"%@\n", [pdf pageAtIndex:i].string ?: @""]; }
    return all;
}

// The type is said, since macOS would fetch what a page of HTML names that only calls itself a document.
static NSString *text_of_rich(NSURL *url) {
    NSAttributedStringDocumentType type = [url.pathExtension.lowercaseString isEqual:@"rtf"] ? NSRTFTextDocumentType : NSDocFormatTextDocumentType;
    return [[NSAttributedString alloc] initWithURL:url options:@{ NSDocumentTypeDocumentOption: type } documentAttributes:nil error:nil].string;
}

// Ends `t` and waits for it, since a task that nobody waits for keeps its pipes. NSTask itself takes much longer to notice the end.
static void stop_task(NSTask *t) {
    pid_t pid = t.processIdentifier;
    if (pid <= 0 || waitpid(pid, NULL, WNOHANG)) return;
    [t terminate];
    for (int i = 0; i < 100; i++) {
        if (waitpid(pid, NULL, WNOHANG)) return;
        usleep(1000);
    }
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

static NSData *text_of_parts(NSString *path, const DocumentKind *kind) {
    NSTask *t = [NSTask new];
    t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/unzip"];
    char *archive = path_for_unzip(path.fileSystemRepresentation);
    NSMutableArray<NSString *> *arguments = [NSMutableArray arrayWithObjects:@"-p", @(archive), nil];
    free(archive);
    for (int i = 0; i < 4 && kind->parts[i]; i++) [arguments addObject:@(kind->parts[i])];
    t.arguments = arguments;
    NSPipe *out = [NSPipe pipe];
    t.standardInput = NSFileHandle.fileHandleWithNullDevice;
    t.standardOutput = out;
    t.standardError = NSFileHandle.fileHandleWithNullDevice;
    if (![t launchAndReturnError:nil]) return nil;
    NSMutableData *all = [NSMutableData data];
    for (NSData *some; all.length < 16 * INSIDE_MOST && (some = out.fileHandleForReading.availableData).length;) [all appendData:some];
    [out.fileHandleForReading closeFile];
    stop_task(t);
    return all;
}

// What the document at `path` says, folded and on one line, or nil when nothing here could read it.
static NSData *text_of_document(NSString *path) {
    const DocumentKind *kind = document_kind(path.UTF8String);
    NSURL *url = [NSURL fileURLWithPath:path];
    alarm(DOCUMENT_SECONDS);
    NSString *text = kind->how == 'P' ? text_of_pdf(url) : kind->how == 'R' ? text_of_rich(url) : nil;
    NSData *parts = kind->how == 'Z' ? text_of_parts(path, kind) : nil;
    if (kind->how == 'Z' && !parts) return nil;
    NSMutableData *raw = [parts ?: [text.precomposedStringWithCanonicalMapping dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:YES] mutableCopy] ?: [NSMutableData data];
    [raw appendBytes:"" length:1];
    if (kind->how == 'Z') drop_tags(raw.mutableBytes);
    mend_text(raw.mutableBytes);
    NSMutableData *folded = [NSMutableData dataWithLength:MIN(raw.length + 8, INSIDE_MOST)];
    folded.length = fold(raw.bytes, folded.mutableBytes, folded.length);
    alarm(0);
    return folded;
}

#pragma mark Having documents read

typedef struct { NSTask *task; int to; FILE *from; } Helper;

static void end_helper(Helper *h) {
    if (h->to >= 0) close(h->to);
    if (h->from) fclose(h->from);
    stop_task(h->task);
    *h = (Helper){ nil, -1, NULL };
}

static Helper new_helper(void) {
    Helper h = { nil, -1, NULL };
    const char *self = bloodcast_self_path();
    if (!self) return h;
    NSTask *t = [NSTask new];
    t.executableURL = [NSURL fileURLWithPath:@(self)];
    t.arguments = @[@READER];
    t.qualityOfService = NSQualityOfServiceUserInitiated;
    NSPipe *in = [NSPipe pipe], *out = [NSPipe pipe];
    t.standardInput = in;
    t.standardOutput = out;
    t.standardError = NSFileHandle.fileHandleWithNullDevice;
    if (![t launchAndReturnError:nil]) return h;
    int from = fcntl(out.fileHandleForReading.fileDescriptor, F_DUPFD_CLOEXEC, 0);
    h = (Helper){ t, fcntl(in.fileHandleForWriting.fileDescriptor, F_DUPFD_CLOEXEC, 0), from < 0 ? NULL : fdopen(from, "r") };
    [in.fileHandleForWriting closeFile];
    [out.fileHandleForReading closeFile];
    if (h.to >= 0) fcntl(h.to, F_SETNOSIGPIPE, 1);
    if (h.to < 0 || !h.from) end_helper(&h);
    return h;
}

// What `h` says of the document at `path`, to free, or NULL when it ended over it or something newer than `mine` was asked for.
static char *ask_helper(Helper *h, NSString *path, uint64_t mine) {
    NSData *line = [[path stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
    char *said = NULL;
    size_t cap = 0;
    if (!write_whole(h->to, line.bytes, line.length)) return NULL;
    struct pollfd come = { fileno(h->from), POLLIN, 0 };
    while (poll(&come, 1, 30) <= 0) if (atomic_load(&g_asked) != mine) return NULL;
    ssize_t n = getline(&said, &cap, h->from);
    char *tab = n > 0 && said[n - 1] == '\n' ? strchr(said, '\t') : NULL;
    if (!tab) return free(said), NULL;
    said[n - 1] = 0;
    memmove(said, tab + 1, strlen(tab + 1) + 1);
    return said;
}

// Has the documents `paths` read, a few at once, and says for each what is in it, or NULL when that took too long or went wrong.
static void read_documents(NSArray<NSString *> *paths, uint64_t mine, void (^said)(NSUInteger at, const char *text)) {
    __block _Atomic NSUInteger next = 0;
    dispatch_apply(MIN(3, paths.count / 4 + 1), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t unused) {
        (void)unused;
        Helper h = { nil, -1, NULL };
        for (NSUInteger i; (i = atomic_fetch_add(&next, 1)) < paths.count && atomic_load(&g_asked) == mine;) {
            @autoreleasepool {
                if (!h.task.running) end_helper(&h), h = new_helper();
                if (!h.task) break;
                char *text = ask_helper(&h, paths[i], mine);
                if (!text && atomic_load(&g_asked) != mine) break;
                // It may be about to end.
                if (!text) end_helper(&h);
                said(i, text);
                free(text);
            }
        }
        end_helper(&h);
    });
}

#pragma mark Looking inside

static NSString *documents_path(void) { return [cache_path().stringByDeletingLastPathComponent stringByAppendingPathComponent:[@"documents" stringByAppendingString:LIST_ENDING]]; }

static int newest_changed_first(const void *a, const void *b) {
    const ListedFile *x = a, *y = b;
    return x->changed != y->changed ? (x->changed < y->changed ? 1 : -1) : (x->name > y->name) - (x->name < y->name);
}

// Whether a file with this name may have words in it.
static bool may_say(const char *name, NSMutableDictionary<NSString *, NSNumber *> *known) {
    const char *dot = strrchr(name, '.');
    NSString *ending = dot ? @(dot + 1).lowercaseString : @"";
    NSNumber *may = known[ending ?: @""];
    if (may) return may.boolValue;
    char kind = kind_of(tree_of(ending ?: @""), [@"a." stringByAppendingString:ending ?: @""], 0);
    known[ending ?: @""] = @(kind == 't' || kind == 'o');
    return kind == 't' || kind == 'o';
}

// The files that may have words in them, the newest first.
static ListedFile *readable_files(const List *l, const bool *unwanted, size_t *count) {
    ListedFile *all = malloc(MAX(l->file_count, 1) * sizeof *all);
    if (!all) abort();
    *count = 0;
    NSMutableDictionary<NSString *, NSNumber *> *known = [NSMutableDictionary dictionary];
    for (size_t i = 0; i < l->file_count; i++) {
        @autoreleasepool {
            ListedFile e = l->files[i];
            if (!(e.name & IS_FOLDER) && !(unwanted && unwanted[e.folder]) && may_say(l->names + NAME_AT(e), known)) all[(*count)++] = e;
        }
    }
    qsort(all, *count, sizeof *all, newest_changed_first);
    return all;
}

typedef enum { SAYS_NO, SAYS_SO, UNREAD } Said;
typedef struct { Said said; time_t changed; off_t size; } Looked;

static Said look_into(const char *path, const Words *w, const KeptTexts *kept, char *raw, char *folded, struct stat *st) {
    if (!document_kind(path)) return file_says(path, w, raw, folded, st) ? SAYS_SO : SAYS_NO;
    // What is only in iCloud stays there.
    if (lstat(path, st) || !S_ISREG(st->st_mode) || st->st_size > DOCUMENT_MOST || st->st_flags & SF_DATALESS || access(path, R_OK)) return SAYS_NO;
    const char *text = kept_text(kept, path, st->st_mtime);
    return !text ? is_given_up(path, st->st_mtime) ? SAYS_NO : UNREAD : document_says(text, w) ? SAYS_SO : SAYS_NO;
}

static NSArray<NSString *> *lines_of(NSDictionary<NSNumber *, NSString *> *found) {
    NSArray<NSNumber *> *order = [found.allKeys sortedArrayUsingSelector:@selector(compare:)];
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (NSNumber *at in order) if (lines.count < kListed) [lines addObject:found[at]];
    return lines;
}

// Files in the list that have every word of the query in them. `so_far` gets those that are found already, now and then.
static NSArray<NSString *> *find_inside_listed(const List *l, NSString *query, NSString *place, uint64_t mine, void (^so_far)(NSArray<NSString *> *lines)) {
    NSArray<NSString *> *places = [place componentsSeparatedByString:@"\x1F"];
    Words words;
    split_words(&words, query.precomposedStringWithCanonicalMapping.UTF8String ?: "");
    if (!words.count) return @[];
    g_cut_short = false;
    bool *unwanted = unwanted_folders(l, places, scope_for(places[0]));
    size_t count, each = 32, at = 0;
    ListedFile *files = readable_files(l, unwanted, &count);
    NSString *kept_in = documents_path();
    [NSFileManager.defaultManager createDirectoryAtPath:kept_in.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
    KeptTexts kept = current_texts(kept_in.fileSystemRepresentation);
    NSMutableDictionary<NSNumber *, NSString *> *found = [NSMutableDictionary dictionary];
    NSMutableArray<NSString *> *unread = [NSMutableArray array];
    NSMutableArray<NSArray<NSNumber *> *> *unread_as = [NSMutableArray array];
    NSString *(^path_at)(size_t) = ^NSString *(size_t i) {
        char path[PATH_MAX];
        return listed_path(l, files[i].folder, path, sizeof path) && strlcat(path, l->names + NAME_AT(files[i]), sizeof path) < sizeof path ? @(path) : nil;
    };
    __block CFAbsoluteTime next = CFAbsoluteTimeGetCurrent() + 0.1;
    __block NSUInteger told = 0;
    void (^tell)(void) = ^{
        if (found.count == told || CFAbsoluteTimeGetCurrent() < next) return;
        told = found.count;
        next = CFAbsoluteTimeGetCurrent() + 0.3;
        so_far(lines_of(found));
    };
    const Words *w = &words;
    const KeptTexts *k = &kept;
    Looked *looked = calloc(each * 32, sizeof *looked);
    if (!looked) abort();
    while (at < count && found.count < kListed && atomic_load(&g_asked) == mine) {
        size_t from = at, to = MIN(count, at + each * 32);
        dispatch_apply((to - from + each - 1) / each, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t part) {
            int was_fetched = getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD);
            setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, IOPOL_MATERIALIZE_DATALESS_FILES_OFF);
            char path[PATH_MAX], *raw = malloc(INSIDE_MOST + 1), *folded = malloc(INSIDE_MOST + 8);
            if (!raw || !folded) abort();
            for (size_t i = from + part * each; i < MIN(to, from + (part + 1) * each); i++) {
                looked[i - from].said = SAYS_NO;
                struct stat st;
                if (atomic_load(&g_asked) != mine || !listed_path(l, files[i].folder, path, sizeof path) || strlcat(path, l->names + NAME_AT(files[i]), sizeof path) >= sizeof path) continue;
                Said said = look_into(path, w, k, raw, folded, &st);
                if (said != SAYS_NO) looked[i - from] = (Looked){ said, st.st_mtime, st.st_size };
            }
            free(raw), free(folded);
            setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, was_fetched);
        });
        for (; at < to; at++) {
            Looked *one = &looked[at - from];
            NSString *path = one->said == SAYS_NO ? nil : path_at(at);
            if (!path || is_clutter(path) || is_left_out(path, places)) continue;
            if (one->said == UNREAD) [unread addObject:path], [unread_as addObject:@[@(at), @(one->changed), @(one->size)]];
            else found[@(at)] = line_for(path, kind_listed(path, false, one->size), [NSDate dateWithTimeIntervalSince1970:one->changed], one->size);
        }
        tell();
    }
    read_documents(unread, mine, ^(NSUInteger i, const char *text) {
        NSString *path = unread[i];
        time_t changed = unread_as[i][1].longValue;
        long long size = unread_as[i][2].longLongValue;
        if (!text) return give_up(path.fileSystemRepresentation, changed);
        bool fits = document_says(text, w);
        @synchronized (found) {
            keep_text(kept_in.fileSystemRepresentation, changed, path.fileSystemRepresentation, text);
            if (fits) found[unread_as[i][0]] = line_for(path, kind_listed(path, false, size), [NSDate dateWithTimeIntervalSince1970:changed], size);
            tell();
        }
    });
    close_texts(&kept);
    free(looked), free(files), free(unwanted);
    return lines_of(found);
}
