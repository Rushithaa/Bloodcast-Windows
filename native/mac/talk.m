// The talk between Bloodcast and an extension: the lock that its program runs in, and what it wants done for it, from the web,
// by a tool or by another app. Blood decides what each may have (extensions.blood), here it is done.
#import "shared.h"
#import "upload.h"
#import "altered.h"
#include "../converse.h"
#include "../new_file.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>

// What came for one want: its bytes, or why it did not as a number below 0, with what was said then. And the headers that were asked for,
// a line each.
@interface BloodcastCame : NSObject {
@public
    NSData *body, *head;
    long long error;
}
@end
@implementation BloodcastCame
@end

// What came so far for one question, in the order in which it was wanted, or NSNull while it is under way.
@interface BloodcastTalk : NSObject {
@public
    NSMutableArray *came;
    // Those that are at work.
    NSMutableArray<NSTask *> *tools;
    // One more than the place that the next answer goes to, or 0 for a new one.
    NSUInteger redo;
    Line *lines;
}
@end
@implementation BloodcastTalk
- (void)dealloc { lines_end(&lines); }
@end

static NSMutableDictionary<NSNumber *, BloodcastTalk *> *g_talks;
// Groups of tools that are ending, so that quitting ends them too.
static NSMutableArray<NSNumber *> *g_tool_groups;
#define MOST_CAME ((size_t)4 << 20)
// All of it is written out for the program each time that it starts.
#define MOST_IN_ALL ((size_t)16 << 20)

static NSArray<NSString *> *parts_of(const uint8_t *bytes, size_t len) {
    NSArray *all = [bloodcast_text_of(bytes, len) componentsSeparatedByString:@"\0"];
    return all.count ? [all subarrayWithRange:NSMakeRange(0, all.count - 1)] : all;
}

uint64_t bloodcast_talk_open(void) {
    static uint64_t talks;
    if (!g_talks) g_talks = [NSMutableDictionary dictionary];
    BloodcastTalk *t = [BloodcastTalk new];
    t->came = [NSMutableArray array];
    t->tools = [NSMutableArray array];
    g_talks[@(++talks)] = t;
    return talks;
}

// Nobody waits for it any more: what still runs for it is ended.
void bloodcast_talk_close(uint64_t talk) {
    BloodcastTalk *t = g_talks[@(talk)];
    if (!t) return;
    if (!g_tool_groups) g_tool_groups = [NSMutableArray array];
    for (NSTask *one in t->tools) {
        // It leads a group of its own. A moment later that ends with all in it, also what does not listen.
        pid_t group = one.processIdentifier;
        if (one.running) [one terminate];
        NSNumber *ending = @(group);
        [g_tool_groups addObject:ending];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            if (![g_tool_groups containsObject:ending]) return;
            kill(-group, SIGKILL);
            [g_tool_groups removeObject:ending];
        });
    }
    [g_talks removeObjectForKey:@(talk)];
}

uint64_t bloodcast_talk_ready(uint64_t talk) {
    BloodcastTalk *t = g_talks[@(talk)];
    return t && ![t->came containsObject:NSNull.null];
}

static BloodcastCame *came_at(uint64_t talk, uint64_t at) {
    BloodcastTalk *t = g_talks[@(talk)];
    id one = t && at < t->came.count ? t->came[at] : NSNull.null;
    return one == NSNull.null ? nil : one;
}

// 0 when what came at the place `at` can be read, the status that a site refused it with, or 1.
uint64_t bloodcast_talk_failed(uint64_t talk, uint64_t at) {
    BloodcastCame *one = came_at(talk, at);
    return one ? (uint64_t)-one->error : 1;
}

static uint64_t copied(NSData *d, uint8_t *out, size_t cap) {
    if (d.length > cap) return 0;
    if (d.length) memcpy(out, d.bytes, d.length);
    return d.length;
}

// What came there, or what was said when it was refused.
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    BloodcastCame *one = came_at(talk, at);
    return one ? copied(one->body, out, cap) : 0;
}

uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    BloodcastCame *one = came_at(talk, at);
    return one ? copied(one->head, out, cap) : 0;
}

// The program is told these in place of what was said with a refusal.
void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t len) {
    BloodcastCame *one = came_at(talk, at);
    if (!one) return;
    one->head = [NSData dataWithBytes:head length:head_len];
    if (one->error) one->body = [NSData dataWithBytes:body length:len];
}

// What is wanted next answers at the place `at`, in place of what came there.
void bloodcast_talk_redo(uint64_t talk, uint64_t at) {
    BloodcastTalk *t = g_talks[@(talk)];
    if (t && at < t->came.count && came_at(talk, at)) t->redo = at + 1;
}

// Takes a place for what is wanted next, and returns what fills it, once: with bytes, a number below 0 or both with headers.
static void (^place(uint64_t talk))(id) {
    BloodcastTalk *t = g_talks[@(talk)];
    NSUInteger at = t->redo ? t->redo - 1 : t->came.count;
    t->redo = 0;
    t->came[at] = NSNull.null;
    __weak BloodcastTalk *weak = t;
    return ^(id what) {
        BloodcastTalk *still = weak;
        if (!still || still->came[at] != NSNull.null) return;
        BloodcastCame *one = [what isKindOfClass:BloodcastCame.class] ? what : [BloodcastCame new];
        if ([what isKindOfClass:NSData.class]) one->body = what;
        else if (one != what) one->error = what ? [what longLongValue] : -1;
        size_t all = one->body.length;
        for (id other in still->came) if (other != NSNull.null) all += ((BloodcastCame *)other)->body.length;
        if (all > MOST_IN_ALL) one->body = nil, one->error = -1;
        still->came[at] = one;
    };
}

// --- From the web

// Keeps what came as the file `name` in the folder of the extension, and never where a link of it leads. Nor does it wait for
// somebody to read a pipe of that name.
static BOOL keep(NSData *data, NSString *folder, NSString *name) {
    static _Atomic unsigned number;
    int at = open(folder.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (at < 0) return NO;
    // Whole or not at all: the program may read the old one meanwhile.
    char temp[40];
    snprintf(temp, sizeof temp, ".save-%d-%u", getpid(), ++number);
    struct stat st;
    BOOL free = fstatat(at, name.fileSystemRepresentation, &st, AT_SYMLINK_NOFOLLOW) || (S_ISREG(st.st_mode) && st.st_nlink == 1);
    int fd = free ? openat(at, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600) : -1;
    BOOL ok = NO;
    if (fd >= 0) {
        ok = [[[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES] writeData:data error:nil] && !renameat(at, temp, at, name.fileSystemRepresentation);
        if (!ok) unlinkat(at, temp, 0);
    }
    close(at);
    return ok;
}

// What the first six parts ask for: the address, the method, the headers a line each, the body, the folder of the extension, and the
// name of the file to keep it in, or nothing to hand it over.
static NSMutableURLRequest *asked_by(NSArray<NSString *> *p) {
    NSURL *url = p.count >= 6 ? [NSURL URLWithString:p[0]] : nil;
    if (!url) return nil;
    NSMutableURLRequest *ask = [NSMutableURLRequest requestWithURL:url];
    ask.HTTPMethod = p[1];
    [ask setValue:@"application/json, */*" forHTTPHeaderField:@"Accept"];
    for (NSString *line in [p[2] componentsSeparatedByString:@"\n"]) {
        NSRange colon = [line rangeOfString:@":"];
        if (colon.location == NSNotFound || !colon.location) continue;
        [ask setValue:[[line substringFromIndex:NSMaxRange(colon)] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] forHTTPHeaderField:[line substringToIndex:colon.location]];
    }
    return ask;
}

// How much may come for what else is wanted.
static NSUInteger most_for(NSString *more) {
    for (NSString *line in [more componentsSeparatedByString:@"\n"]) if ([line hasPrefix:@"most "]) return (NSUInteger)MAX([line substringFromIndex:5].longLongValue, 0);
    return MOST_CAME;
}

// Hands what a site says to `fill`, or keeps it as the file that the parts name. A large one is written beside, or the search would wait.
static void (^taken(NSArray<NSString *> *p, void (^fill)(id)))(NSData *, NSInteger, NSString *) {
    NSString *folder = p[4], *name = p[5];
    return ^(NSData *data, NSInteger code, NSString *head) {
        BloodcastCame *one = [BloodcastCame new];
        one->error = code >= 300 ? -code : data ? 0 : -1;
        one->head = [head dataUsingEncoding:NSUTF8StringEncoding];
        one->body = data;
        if (one->error || !name.length) { fill(one); return; }
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            BOOL kept = keep(data, folder, name);
            dispatch_async(dispatch_get_main_queue(), ^{
                one->body = kept ? [name dataUsingEncoding:NSUTF8StringEncoding] : nil;
                if (!kept) one->error = -1;
                fill(one);
                bloodcast_wake_loop();
            });
        });
    };
}

// Whether what comes is put into a folder that the user chose, as a new file (`new_file.h`).
static BOOL is_new(NSString *more) { return [[more componentsSeparatedByString:@"\n"] containsObject:@"new"]; }

// Marks the file as one from the web, as a browser does. macOS looks at such a program before it is started, and asks.
static void mark_as_loaded(int fd) {
    char mark[64];
    int n = snprintf(mark, sizeof mark, "0081;%08llx;Bloodcast;", (unsigned long long)time(NULL));
    fsetxattr(fd, "com.apple.quarantine", mark, (size_t)n, 0, 0);
}

// Gets a file for the folder that the parts name, which Blood followed to its end: no link is on the way there any more. It is written
// while it comes, for it can be large. All of it is done beside, since macOS may ask the user whether we may write there.
static void to_new_file(NSMutableURLRequest *ask, NSArray<NSString *> *p, NSString *more, void (^fill)(id)) {
    NSString *folder = p[4], *wanted = p[5];
    void (^say)(id) = ^(id what) { dispatch_async(dispatch_get_main_queue(), ^{ fill(what); bloodcast_wake_loop(); }); };
    dispatch_queue_t beside = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    dispatch_async(beside, ^{
        NewFile *f = new_begin(open(folder.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_NOFOLLOW_ANY | O_CLOEXEC));
        if (!f) { say(@-1); return; }
        mark_as_loaded(f->fd);
        NSString *all = [more stringByAppendingFormat:@"\ninto %d", f->fd];
        dispatch_async(dispatch_get_main_queue(), ^{
            bloodcast_ask_for(ask, nil, most_for(more), all, ^(NSData *data, NSInteger code, NSString *head) {
                BloodcastCame *one = [BloodcastCame new];
                BOOL came = data && code >= 200 && code < 300;
                one->error = came ? 0 : code >= 300 ? -code : -1;
                one->head = [head dataUsingEncoding:NSUTF8StringEncoding];
                if (!came) one->body = data;
                dispatch_async(beside, ^{
                    char name[NEW_NAME];
                    BOOL there = new_end(f, came ? wanted.fileSystemRepresentation : NULL, name);
                    if (there) one->body = [[folder stringByAppendingPathComponent:@(name)] dataUsingEncoding:NSUTF8StringEncoding];
                    else if (came) one->error = -1;
                    say(one);
                });
            });
        });
    });
}

// Gets something for `talk`. A seventh part says what else is wanted (upload.h).
void bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len) {
    if (!g_talks[@(talk)]) return;
    void (^fill)(id) = place(talk);
    NSArray<NSString *> *p = parts_of(bytes, len);
    NSMutableURLRequest *ask = p.count == 6 || p.count == 7 ? asked_by(p) : nil;
    if (!ask) { fill(@-1); return; }
    if (p[3].length) ask.HTTPBody = [p[3] dataUsingEncoding:NSUTF8StringEncoding];
    NSString *more = p.count > 6 ? p[6] : @"";
    if (is_new(more)) { to_new_file(ask, p, more, fill); return; }
    bloodcast_ask_for(ask, nil, most_for(more), more, taken(p, fill));
}

// Sends files for `talk`. After the six parts come the folder of the extension, what else is wanted, and four for each piece (sent.h). A disk that does
// not answer keeps only this waiting.
void bloodcast_talk_send(uint64_t talk, const uint8_t *bytes, size_t len) {
    if (!g_talks[@(talk)]) return;
    void (^fill)(id) = place(talk);
    NSArray<NSString *> *p = parts_of(bytes, len);
    NSMutableURLRequest *ask = p.count > 8 ? asked_by(p) : nil;
    if (!ask) { fill(@-1); return; }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BloodcastUpload *upload = [[BloodcastUpload alloc] initWithParts:[p subarrayWithRange:NSMakeRange(8, p.count - 8)] own:p[6]];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (upload) { bloodcast_ask_for(ask, upload, most_for(p[7]), p[7], taken(p, fill)); return; }
            fill(@-1);
            bloodcast_wake_loop();
        });
    });
}

// Looks at a picture for `talk`, or makes a copy of it (altered.h). It takes a while, and must not keep the search waiting.
void bloodcast_talk_image(uint64_t talk, const uint8_t *bytes, size_t len) {
    if (!g_talks[@(talk)]) return;
    void (^fill)(id) = place(talk);
    NSArray<NSString *> *p = parts_of(bytes, len);
    // One after the other: each can take half a GB while it is unpacked.
    static dispatch_queue_t line;
    if (!line) line = dispatch_queue_create("picture", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    dispatch_async(line, ^{
        @autoreleasepool {
            NSData *said = bloodcast_altered(p);
            dispatch_async(dispatch_get_main_queue(), ^{
                fill(said ?: @-1);
                bloodcast_wake_loop();
            });
        }
    });
}

// Says and hears something on the line to an address, that stays open for the next time (converse.h). The parts are the address, `bytes`
// when they are written in hexadecimal, and the steps.
void bloodcast_talk_line(uint64_t talk, const uint8_t *bytes, size_t len) {
    BloodcastTalk *t = g_talks[@(talk)];
    if (!t) return;
    void (^fill)(id) = place(talk);
    const char *to = (const char *)bytes, *how = len && !bytes[len - 1] ? to + strlen(to) + 1 : NULL, *end = to + len;
    if (!how || how >= end) { fill(@-1); return; }
    const char *steps = how + strlen(how) + 1;
    NSData *all = [NSData dataWithBytes:steps length:(size_t)(end - steps)];
    BOOL raw = *how != 0;
    Line *line = line_for(&t->lines, to);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char *said = line_talk(line, all.bytes, all.length, raw);
        line_drop(line);
        NSData *heard = said ? [NSData dataWithBytesNoCopy:said length:strlen(said) freeWhenDone:YES] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{
            fill(heard ?: @-1);
            bloodcast_wake_loop();
        });
    });
}

// --- By a tool or another app

// `text` as a string in the rules of a lock.
static NSString *quoted(NSString *text) {
    return [NSString stringWithFormat:@"\"%@\"", [[text stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""]];
}

// How every lock begins: with what a program reads so that it starts at all. It learns nothing of the others that run, for what
// they were given can hold a key.
static NSString *const SYSTEM_READS = @"(version 1)(deny default)(allow file-read* file-map-executable (subpath \"/usr/lib\") (subpath \"/usr/share\") (subpath \"/System\") (subpath \"/private/var/db/timezone\")"
    " (subpath \"/private/var/db/dyld\") (literal \"/\") (literal \"/dev/null\") (literal \"/dev/random\") (literal \"/dev/urandom\") (literal \"/private/etc/localtime\"))"
    // Where the link leads that the time zones lie behind. Nothing else of it.
    "(allow file-read-metadata (literal \"/var\"))"
    "(allow sysctl-read (sysctl-name-prefix \"hw.\") (sysctl-name-prefix \"machdep.cpu.\") (sysctl-name-prefix \"kern.os\") (sysctl-name \"kern.version\") (sysctl-name \"sysctl.proc_translated\"))"
    "(deny process-info*)(allow process-info* (target self))";

static void work(uint64_t talk, NSString *program, NSArray<NSString *> *with, NSString *said, NSString *folder, NSDictionary *around) {
    BloodcastTalk *t = g_talks[@(talk)];
    void (^fill)(id) = place(talk);
    NSTask *task = [NSTask new];
    NSPipe *in = [NSPipe pipe], *out = [NSPipe pipe];
    task.executableURL = [NSURL fileURLWithPath:program];
    task.arguments = with;
    if (around) task.environment = around;
    if (folder.length) task.currentDirectoryURL = [NSURL fileURLWithPath:folder];
    task.standardInput = in;
    task.standardOutput = out;
    task.standardError = NSFileHandle.fileHandleWithNullDevice;
    if (![task launchAndReturnError:nil]) { fill(@-1); return; }
    [t->tools addObject:task];
    // A tool that reads nothing must not end Bloodcast, or keep it waiting.
    fcntl(in.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1);
    dispatch_queue_t beside = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    dispatch_async(beside, ^{
        [in.fileHandleForWriting writeData:[said dataUsingEncoding:NSUTF8StringEncoding] error:nil];
        [in.fileHandleForWriting closeAndReturnError:nil];
    });
    dispatch_async(beside, ^{
        NSMutableData *all = [NSMutableData data];
        for (;;) {
            NSData *more = [out.fileHandleForReading readDataUpToLength:65536 error:nil];
            if (!more.length) break;
            if (all.length + more.length > MOST_CAME) { [task terminate]; all = nil; break; }
            [all appendData:more];
        }
        [task waitUntilExit];
        BOOL well = all && task.terminationReason == NSTaskTerminationReasonExit && task.terminationStatus == 0;
        dispatch_async(dispatch_get_main_queue(), ^{
            [t->tools removeObject:task];
            fill(well ? all : @-1);
            bloodcast_wake_loop();
        });
    });
}

// Where the command line tool called `name` is, or nil.
static NSString *tool_at(NSString *name) {
    if (!name.length || [name containsString:@"/"]) return nil;
    for (NSString *place in @[@"/usr/bin", @"/bin", @"/usr/sbin", @"/sbin", @"/opt/homebrew/bin", @"/usr/local/bin"]) {
        NSString *path = [place stringByAppendingPathComponent:name];
        if ([NSFileManager.defaultManager isExecutableFileAtPath:path]) return path;
    }
    return nil;
}

// Runs AppleScript for `talk`. The parts: the script, and the names of the apps that it may tell something. It is locked: without
// that, a script can start a shell, open an address and read every file. It can use all that Apple’s frameworks can, so it only
// reaches what brings it to an app, and what looks at the signature of the additions of AppleScript: no screen, no keychain.
void bloodcast_talk_script(uint64_t talk, const uint8_t *bytes, size_t len) {
    if (!g_talks[@(talk)]) return;
    NSArray<NSString *> *p = parts_of(bytes, len);
    if (!p.count) { place(talk)(@-1); return; }
    NSMutableString *rules = [NSMutableString stringWithFormat:@"%@(allow file-read* file-map-executable (subpath \"/usr/bin\") (subpath \"/Library/ScriptingAdditions\"))(allow process-exec* (literal \"/usr/bin/osascript\"))"
        "(allow mach-lookup (global-name \"com.apple.coreservices.appleevents\") (global-name \"com.apple.coreservices.launchservicesd\") (global-name \"com.apple.trustd.agent\"))", SYSTEM_READS];
    for (NSUInteger i = 1; i < p.count; i++) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSString *app = [NSWorkspace.sharedWorkspace fullPathForApplication:p[i]];
#pragma clang diagnostic pop
        NSString *name = app ? [NSBundle bundleWithPath:app].bundleIdentifier : nil;
        if (name) [rules appendFormat:@"(allow appleevent-send (appleevent-destination %@))(allow file-read* (subpath %@))", quoted(name), quoted(app)];
    }
    work(talk, @"/usr/bin/sandbox-exec", @[@"-p", rules, @"/usr/bin/osascript", @"-"], p[0], nil, @{ @"HOME": NSHomeDirectory(), @"LANG": @"en_US.UTF-8" });
}

// --- The program itself

static NSString *real(NSString *path) {
    char out[PATH_MAX];
    return realpath(path.fileSystemRepresentation, out) ? [NSFileManager.defaultManager stringWithFileSystemRepresentation:out length:strlen(out)] : path;
}

// What is started for the extension in `folder`: its own program, or for one that is only a recipe the program of Bloodcast that
// follows recipes. That one is let into the lock of the extension and learns no more than its own would.
static NSString *program_of(NSString *folder) {
    NSString *own = [folder stringByAppendingPathComponent:@"run"];
    struct stat st;
    if (!lstat(own.fileSystemRepresentation, &st)) return S_ISREG(st.st_mode) ? own : nil;
    if (lstat([folder stringByAppendingPathComponent:@"recipe.txt"].fileSystemRepresentation, &st) || !S_ISREG(st.st_mode)) return nil;
    return real([NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"recipe"]);
}

// The rules for the extension in `folder`: it reads the system and itself, and writes to `kept`. `more` has the folders that it
// said it needs, each with `r` or `w` in front. In none of them it gets to `own`, which is all of Bloodcast, or changes itself.
// What the system, a terminal or another app starts by itself is not for it to write, however a link leads there: all hidden files of the
// home folder, its Library but for what people make, and programs. In step with `starts_things` in src/commands/bounds.blood.
static NSString *untouched(NSString *home) {
    NSMutableString *r = [NSMutableString stringWithString:@"(deny file-write*"];
    for (NSString *path in @[@"/Library", @"/System", @"/Applications", @"/usr", @"/opt", @"/bin", @"/sbin", @"/private/etc"]) [r appendFormat:@" (subpath %@)", quoted(path)];
    for (NSString *name in @[@"Applications", @"bin"]) [r appendFormat:@" (subpath %@)", quoted([home stringByAppendingPathComponent:name])];
    NSString *library = [home stringByAppendingPathComponent:@"Library"];
    [r appendFormat:@" (require-all (subpath %@)", quoted(library)];
    for (NSString *name in @[@"Mobile Documents", @"CloudStorage", @"Application Support", @"Containers", @"Group Containers"]) [r appendFormat:@" (require-not (subpath %@))", quoted([library stringByAppendingPathComponent:name])];
    // A quotation mark would end the pattern. Any sign may stand there.
    NSString *plain = [[NSRegularExpression escapedPatternForString:home] stringByReplacingOccurrencesOfString:@"\"" withString:@"."];
    [r appendFormat:@") (regex #\"^%@/[.]\"))", plain];
    return r;
}

static NSString *rules_for(NSString *own, NSString *program, NSString *folder, NSString *kept, NSArray<NSString *> *more) {
    NSMutableString *r = [SYSTEM_READS mutableCopy];
    for (NSString *one in more) {
        NSString *path = one.length < 3 ? @"/" : real([one substringFromIndex:1]);
        if ([path isEqual:@"/"]) continue;
        path = quoted(path);
        [r appendFormat:[one hasPrefix:@"w"] ? @"(allow file-read* file-write* (subpath %@))" : @"(allow file-read* (subpath %@))", path];
        [r appendFormat:@"(allow file-read-metadata (path-ancestors %@))", path];
    }
    if (more.count) {
        // Bloodcast's own folder lies in the home folder, unless it is a link.
        [r appendString:untouched(own.stringByDeletingLastPathComponent)];
        if (![real(NSHomeDirectory()) isEqual:own.stringByDeletingLastPathComponent]) [r appendString:untouched(real(NSHomeDirectory()))];
    }
    // Nor are they moved out of these rules, with what is around them.
    for (NSString *path in @[own, folder, program]) [r appendFormat:@"(deny file-write* (path-ancestors %@))(deny file-read* file-write* (subpath %@))", quoted(path), quoted(path)];
    // It makes only files and folders, and says nothing about a file that macOS would act on.
    [r appendFormat:@"(allow process-exec* file-read* (literal %@))(allow file-read* (subpath %@))(allow file-read* file-write* (subpath %@))"
        "(deny file-link file-write-xattr file-write-flags)(deny file-write-create (require-not (require-any (vnode-type REGULAR-FILE) (vnode-type DIRECTORY))))", quoted(program), quoted(folder), quoted(kept)];
    return r;
}

// What a tool in the lock may do beside that: it is any of those that are installed, and can hand over to another one, as a script does
// to what runs it. All of it stays in the same lock: no other files, no internet, no other app, and nothing beside it is started.
static NSString *const TOOL_READS = @"(allow process-exec* file-read* file-map-executable (subpath \"/usr/bin\") (subpath \"/bin\") (subpath \"/usr/sbin\") (subpath \"/sbin\")"
    " (subpath \"/opt/homebrew/bin\") (subpath \"/opt/homebrew/lib\") (subpath \"/opt/homebrew/opt\") (subpath \"/opt/homebrew/share\") (subpath \"/opt/homebrew/Cellar\")"
    " (subpath \"/usr/local/bin\") (subpath \"/usr/local/lib\") (subpath \"/usr/local/opt\") (subpath \"/usr/local/share\") (subpath \"/usr/local/Cellar\"))"
    "(allow file-read-metadata (literal \"/opt\") (literal \"/opt/homebrew\") (literal \"/usr\") (literal \"/usr/local\"))(allow file-read* (subpath \"/private/etc/ssl\"))"
    // Memory, and the addresses of this Mac in its network. Nothing of what else runs.
    "(allow sysctl-read (sysctl-name-prefix \"sysctl.\") (sysctl-name-prefix \"vm.\") (sysctl-name-prefix \"net.routetable\") (sysctl-name \"kern.hostname\"))";

// Runs a tool for `talk`. The parts: the folder of the extension, what the tool reads, its name, and what it is given. With `more` it
// runs in the lock of the extension: these are its folders and the files that the user chose, each with `r` or `w` in front.
void bloodcast_talk_tool(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *bytes, size_t len) {
    if (!g_talks[@(talk)]) return;
    NSArray<NSString *> *p = parts_of(bytes, len), *folders = parts_of(more, more_len);
    NSString *program = p.count > 2 ? tool_at(p[2]) : nil;
    if (!program) { place(talk)(@-1); return; }
    NSArray<NSString *> *with = [p subarrayWithRange:NSMakeRange(3, p.count - 3)];
    if (!folders.count) { work(talk, program, with, p[1], p[0], nil); return; }
    NSString *kept = real(p[0]), *folder = kept.stringByDeletingLastPathComponent, *own = folder.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
    struct stat st;
    if (lstat(p[0].fileSystemRepresentation, &st) || !S_ISDIR(st.st_mode)) { place(talk)(@-1); return; }
    NSString *rules = [rules_for(own, real(program), folder, kept, folders) stringByAppendingString:TOOL_READS];
    work(talk, @"/usr/bin/sandbox-exec", [@[@"-p", rules, program] arrayByAddingObjectsFromArray:with], p[1], kept,
         @{ @"HOME": NSHomeDirectory(), @"LANG": @"en_US.UTF-8", @"PATH": @"/usr/bin:/bin:/usr/sbin:/sbin:/opt/homebrew/bin:/usr/local/bin" });
}

// Before each part a line with its length. For one that failed its number comes first, and the length only when something was said. The
// headers that were asked for stand before it, with their length behind the word.
static NSData *told(BloodcastTalk *t, NSData *facts) {
    NSMutableData *all = [NSMutableData data];
    void (^add)(NSString *) = ^(NSString *text) { [all appendData:[text dataUsingEncoding:NSUTF8StringEncoding]]; };
    add([NSString stringWithFormat:@"%lu\n", (unsigned long)facts.length]);
    [all appendData:facts];
    if (t) for (NSUInteger at = 0; at < t->came.count; at++) {
        BloodcastCame *one = t->came[at] == NSNull.null ? nil : t->came[at];
        unsigned long long len = one ? one->body.length : 0;
        long long error = one ? one->error : -1;
        if (error) add([NSString stringWithFormat:@"%lld", error]);
        if (!error || len) add([NSString stringWithFormat:error ? @" %llu" : @"%llu", len]);
        if (one && one->head.length) add([NSString stringWithFormat:@" headers %lu", (unsigned long)one->head.length]);
        add(@"\n");
        if (one && one->head.length) [all appendData:one->head];
        if (len) [all appendData:one->body];
    }
    return all;
}

static uint64_t g_program;

// Nothing goes on when Bloodcast is gone.
void bloodcast_talk_end_all(void) {
    bloodcast_run_stop(g_program, 1);
    for (BloodcastTalk *t in g_talks.allValues) for (NSTask *one in t->tools) kill(-one.processIdentifier, SIGKILL);
    for (NSNumber *group in g_tool_groups) kill(-group.intValue, SIGKILL);
    [g_tool_groups removeAllObjects];
}

// Starts the program of an extension in its lock. `parts` is its folder and what it is given. It reads `facts` and what came for
// `talk`, or for 0 nothing more. Returns its run number, or 0 when it did not start.
uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *parts, size_t len, const uint8_t *facts, size_t facts_len) {
    NSArray<NSString *> *p = parts_of(parts, len);
    if (p.count < 2 || p.count > 12 || ![p[0] hasPrefix:@"/"]) return 0;
    NSString *folder = real(p[0]), *kept = [folder stringByAppendingPathComponent:@"kept"];
    mkdir(kept.fileSystemRepresentation, 0700);
    // It could have made a link of it, to be let in elsewhere.
    struct stat st;
    if (lstat(kept.fileSystemRepresentation, &st) || !S_ISDIR(st.st_mode)) return 0;
    NSString *program = program_of(folder), *own = real([p[0] stringByDeletingLastPathComponent].stringByDeletingLastPathComponent);
    if (!program) return 0;
    NSString *rules = rules_for(own, program, folder, kept, parts_of(more, more_len));
    const char *argv[20] = { "sandbox-exec", "-p", rules.UTF8String, program.fileSystemRepresentation };
    int n = 4;
    for (NSUInteger i = 1; i < p.count; i++) argv[n++] = p[i].UTF8String;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ atexit(bloodcast_talk_end_all); });
    return g_program = bloodcast_spawn_told("/usr/bin/sandbox-exec", (char *const *)argv, told(g_talks[@(talk)], [NSData dataWithBytes:facts length:facts_len]), kept.fileSystemRepresentation);
}
