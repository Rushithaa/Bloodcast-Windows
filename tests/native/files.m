// Checks which files are nobody's, and so stay out of Files, and what is found and comes first. For that it makes files in a new
// folder in the home folder, since Spotlight looks at no other, and deletes that folder again.
// Two of these can run at once.
#define LIST_ENDING [NSString stringWithFormat:@".checked%d", getpid()]
#include "../../native/mac/files_mac.m"
#include <dlfcn.h>
#include <libproc.h>
#include <pthread.h>
#include <signal.h>
#include <mach-o/dyld.h>

static _Atomic double g_time_shift;
CFAbsoluteTime CFAbsoluteTimeGetCurrent(void) {
    static CFAbsoluteTime (*real)(void);
    if (!real) real = dlsym(RTLD_NEXT, "CFAbsoluteTimeGetCurrent");
    return (real ? real() : 0) + atomic_load(&g_time_shift);
}

static int g_bad;
#include "folded.inc"
#include "../../native/new_file.h"
static bool g_woken;

// What the app has elsewhere.
void bloodcast_wake_loop(void) { g_woken = true; }
NSString *bloodcast_text_of(const uint8_t *b, size_t n) { return [[NSString alloc] initWithBytes:b length:n encoding:NSUTF8StringEncoding]; }
NSString *bloodcast_shown_name(NSString *path) { return [@"Shown " stringByAppendingString:path.lastPathComponent]; }
uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (d.length > cap) return 0;
    memcpy(out, d.bytes, d.length);
    return d.length;
}

const char *bloodcast_self_path(void) {
    static char path[PATH_MAX];
    uint32_t room = sizeof path;
    return _NSGetExecutablePath(path, &room) ? NULL : path;
}

static void make(NSString *folder, NSString *name, int days) {
    NSString *path = [folder stringByAppendingPathComponent:name];
    NSFileManager *files = NSFileManager.defaultManager;
    [files createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    if ([name hasSuffix:@"/"]) [files createDirectoryAtPath:path withIntermediateDirectories:YES attributes:nil error:nil];
    else [([name hasSuffix:@".plist"] ? [NSString stringWithFormat:@"<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>%@</string></dict></plist>", @(days)] : @"one") writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil];
    if (days) [files setAttributes:@{ NSFileModificationDate: [NSDate dateWithTimeIntervalSinceNow:-86400.0 * days] } ofItemAtPath:path error:nil];
}

// The list that is asked instead of Spotlight, if any.
static List *g_own;

// The names of what is found in `folder`, with bars between them.
static NSString *found_in(NSString *folder, NSString *query, char kind) {
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (NSString *line in g_own ? find_listed(g_own, query, kind, @"home", kListed) : find_files(query, kind, @"home", kListed)) if ([line hasPrefix:[folder stringByAppendingString:@"/"]]) [names addObject:[[line componentsSeparatedByString:@"\t"][0] lastPathComponent]];
    // The disk may keep the marks apart from their letters.
    return [names componentsJoinedByString:@"|"].precomposedStringWithCanonicalMapping;
}

static NSString *found_anywhere(NSString *folder, NSString *query, char kind) {
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (NSString *line in find_listed(g_own, query, kind, @"mac", kListed)) if ([line hasPrefix:[folder stringByAppendingString:@"/"]]) [names addObject:[[line componentsSeparatedByString:@"\t"][0] lastPathComponent]];
    return [names componentsJoinedByString:@"|"].precomposedStringWithCanonicalMapping;
}

// The large picture of a copy is made beside the main thread, and not for one that was deleted meanwhile.
static void check_copied_picture(void) {
    enum { W = 3000, H = 2000, BOX = 64 };
    static uint8_t out[BOX * BOX * 4];
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, W, H, 8, 0, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    CGContextSetRGBFillColor(c, 1, 0, 0, 1);
    CGContextFillRect(c, CGRectMake(0, 0, W, H));
    CGImageRef image = CGBitmapContextCreateImage(c);
    NSData *png = [[[NSBitmapImageRep alloc] initWithCGImage:image] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    CGImageRelease(image);
    CGContextRelease(c);
    for (uint64_t name = 41; name < 43; name++) {
        NSData *called = [[NSString stringWithFormat:@"#%llu", name] dataUsingEncoding:NSUTF8StringEncoding];
        uint64_t (^ask)(void) = ^{ return bloodcast_thumb(called.bytes, called.length, BOX, BOX, 1, 0, out, sizeof out); };
        bloodcast_keep_picture(name, png);
        if (ask() != 0) puts("FAIL  files: a copied picture holds up the main thread"), g_bad = 1;
        if (name == 42) bloodcast_pictures_keep((const uint8_t *)"0", 1);
        uint64_t is = 0;
        for (int i = 0; i < 300 && !(is = ask()); i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        const uint8_t *middle = out + (BOX / 2 * BOX + BOX / 2) * 4;
        if (name == 41 && (is != 1 || middle[0] != 255 || middle[1] || middle[3] != 255)) puts("FAIL  files: a copied picture never comes"), g_bad = 1;
        if (name == 42) {
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.5]];
            if (is != 2 || g_thumbs.count) puts("FAIL  files: a deleted picture is still there"), g_bad = 1;
        }
    }
}

static void expect(NSString *what, NSString *is, NSString *wanted) {
    if (![is isEqual:wanted]) printf("FAIL  files: %s gives %s and not %s\n", what.UTF8String, is.UTF8String, wanted.UTF8String), g_bad = 1;
}

static bool waits_for(NSString *folder, NSString *query, NSString *name) {
    for (int i = 0; i < 60; i++, usleep(250000)) if ([found_in(folder, query, 0) isEqual:name]) return true;
    return false;
}

static void check_kinds(void) {
    struct { NSString *name, *type; long long size; char kind; } all[] = {
        { @"a.ts", @"public.movie", 900, 't' }, { @"a.MTS", @"public.movie", 900, 't' }, { @"a.mts", @"public.movie", 90000000, 'v' }, { @"a.mp4", @"public.movie", 900, 'v' },
        { @"a.mkv", @"dyn.a", 900, 'v' }, { @"a.RAR", @"dyn.a", 900, 'z' }, { @"a.zst", @"dyn.a", 900, 'z' }, { @"a.tex", @"dyn.a", 900, 't' }, { @"a.opus", @"dyn.a", 900, 'a' }, { @"a.dwg", @"dyn.a", 900, 'o' },
        { @"a.mkv", @"public.folder", 0, 'd' }, { @"rar", @"dyn.a", 900, 'o' },
    };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) expect(all[i].name, [NSString stringWithFormat:@"%c", kind_of(@[all[i].type], all[i].name, all[i].size)], [NSString stringWithFormat:@"%c", all[i].kind]);
}

// Lists `folder` as if it were a home folder, with nothing in it that macOS asks about.
static void list_again(List *l, NSString *folder) {
    List now = {};
    g_list_top = folder.fileSystemRepresentation;
    list_files(&now, true, l, ^{});
    drop_list(l);
    *l = now;
}

static NSString *read_since(List *l, NSString *folder) {
    uint64_t before = g_list_read;
    list_again(l, folder);
    return @(g_list_read - before).stringValue;
}

// What only the own list has to get right: it takes over what is the same, sees what is not, and comes back whole from the disk.
static void check_list(NSString *folder) {
    List l = {};
    g_own = &l;
    list_again(&l, folder);
    expect(@"listing again", read_since(&l, folder), @"0");
    make(folder, @"Deep/er/zqdeep one.txt", 0);
    expect(@"folders read after two new ones", read_since(&l, folder), @"3");
    expect(@"a new file", found_in(folder, @"zqdeep", 0), @"zqdeep one.txt");
    [NSFileManager.defaultManager moveItemAtPath:[folder stringByAppendingPathComponent:@"Deep/er"] toPath:[folder stringByAppendingPathComponent:@"Deep/est"] error:nil];
    make(folder, @"Deep/est/Zqdeep two.txt", 9);
    expect(@"folders read after a new name", read_since(&l, folder), @"2");
    expect(@"files under a new name", found_in(folder, @"zqdeep", 0), @"zqdeep one.txt|Zqdeep two.txt");
    make(folder, @"Deep/est/Zqđến Tiếng Việt.txt", 0);
    make(folder, @"Deep/est/zqκαφές ёлка.txt", 0);
    make(folder, @"Deep/est/zq한국어 がっこう.txt", 0);
    make(folder, @"Deep/est/node_modules/zqnobody.txt", 0);
    make(folder, @"Deep/est/.zqhidden/zqnobody.txt", 0);
    list_again(&l, folder);
    expect(@"Vietnamese", found_in(folder, @"zqden tieng viet", 0), @"Zqđến Tiếng Việt.txt");
    expect(@"Greek and Russian", found_in(folder, @"zqκαφες елка", 0), @"zqκαφές ёлка.txt");
    expect(@"Korean and Japanese", found_in(folder, @"한국어 がっこう", 0), @"zq한국어 がっこう.txt");
    expect(@"what is nobody's", found_in(folder, @"zqnobody", 0), @"");
    make(folder, @"Deep/est/Zqcafe\u0301 apart.txt", 0);
    make(folder, @"Deep/est/zq中文 文件.txt", 0);
    make(folder, @"Deep/est/zq日本語 ファイル.txt", 0);
    make(folder, @"Deep/est/zq😀 emoji.txt", 0);
    NSString *longname = [[@"" stringByPaddingToLength:230 withString:@"q" startingAtIndex:0] stringByAppendingString:@"zqlongname.txt"];
    make(folder, [@"Deep/est/" stringByAppendingString:longname], 0);
    make(folder, @"Deep/est/zqonly.", 0);
    make(folder, @"Deep/est/.zqdotfile.txt", 0);
    list_again(&l, folder);
    expect(@"accent in one piece", found_in(folder, @"zqcafé apart", 0), @"Zqcafé apart.txt");
    expect(@"accent apart", found_in(folder, @"zqcafe\u0301 apart", 0), @"Zqcafé apart.txt");
    expect(@"Chinese", found_in(folder, @"zq中文 文件", 0), @"zq中文 文件.txt");
    expect(@"Japanese", found_in(folder, @"zq日本語 ファイル", 0), @"zq日本語 ファイル.txt");
    expect(@"emoji", found_in(folder, @"zq😀 emoji", 0), @"zq😀 emoji.txt");
    expect(@"a very long name", found_in(folder, @"zqlongname", 0), longname);
    expect(@"a name of an ending only", found_in(folder, @"zqonly", 0), @"zqonly.");
    expect(@"a leading dot", found_in(folder, @"zqdotfile", 0), @"");
    save_list(&l, true);
    List back = saved_list(true);
    if (back.file_count != l.file_count || back.folder_count != l.folder_count || back.name_len != l.name_len || !back.name_len || memcmp(back.names, l.names, l.name_len) || memcmp(back.files, l.files, l.file_count * sizeof *l.files)) puts("FAIL  files: the list does not come back from the disk"), g_bad = 1;
    drop_list(&back);
    truncate(list_path(true).fileSystemRepresentation, 900);
    back = saved_list(true);
    if (back.folder_count) puts("FAIL  files: half a list is taken for one"), g_bad = 1;
    save_list(&l, true);
    int fd = open(list_path(true).fileSystemRepresentation, O_WRONLY);
    uint32_t wrong[64];
    memset(wrong, 0x7F, sizeof wrong);
    pwrite(fd, wrong, sizeof wrong, (off_t)(sizeof(ListHead) + l.name_len + 24));
    close(fd);
    back = saved_list(true);
    if (back.folder_count) puts("FAIL  files: a broken list is taken for one"), g_bad = 1;
    unlink(list_path(true).fileSystemRepresentation);
    [NSFileManager.defaultManager removeItemAtPath:[folder stringByAppendingPathComponent:@"Deep"] error:nil];
    list_again(&l, folder);
    expect(@"what is gone", found_in(folder, @"zqdeep", 0), @"");
    drop_list(&l);
    g_own = NULL;
}

// The answer to `query` as the app gets it, once it names `wanted`, or the last one.
static NSString *answer_as(NSString *how, NSString *query, NSString *wanted) {
    NSString *asked = [NSString stringWithFormat:@"%@\nmac\n0o\n%@", how, query], *last = @"none";
    bloodcast_look_for((const uint8_t *)asked.UTF8String, strlen(asked.UTF8String));
    for (int i = 0; i < 200; i++) {
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        NSMutableData *told = [NSMutableData dataWithLength:bloodcast_found(NULL, 0)];
        if (!told.length) continue;
        uint64_t n = bloodcast_found(told.mutableBytes, told.length);
        NSArray<NSString *> *lines = [[[NSString alloc] initWithBytes:told.bytes length:n encoding:NSUTF8StringEncoding] componentsSeparatedByString:@"\n"];
        expect(@"what was asked for", lines[0], [asked stringByReplacingOccurrencesOfString:@"\n" withString:@"\t"]);
        NSMutableArray<NSString *> *names = [NSMutableArray array];
        for (NSUInteger k = 1; k < lines.count; k++) [names addObject:[[lines[k] componentsSeparatedByString:@"\t"][0] lastPathComponent]];
        last = [names componentsJoinedByString:@"|"];
        if ([last isEqual:wanted]) break;
    }
    return last;
}

static NSString *answer_to(NSString *query, NSString *wanted) { return answer_as(@"few\n-", query, wanted); }

static void wait_for_list(void) { for (int i = 0; i < 200 && g_list_making; i++) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]]; }

static void let_list_age(void) { dispatch_sync(search_queue(false), ^{ g_list_made = 0; }); }

// From what is typed to the answer, with the list made on the way.
static void check_answers(NSString *folder) {
    g_list_top = folder.fileSystemRepresentation;
    expect(@"the first answer", answer_to(@"zqv dots", @"Zqv-Dots.dwg|zqv other dots here.txt"), @"Zqv-Dots.dwg|zqv other dots here.txt");
    wait_for_list();
    make(folder, @"zqnew one.txt", 0);
    // Within ten seconds a list is taken for what is there.
    let_list_age();
    expect(@"a file that came since", answer_to(@"zqnew", @"zqnew one.txt"), @"zqnew one.txt");
    wait_for_list();
    [NSFileManager.defaultManager removeItemAtPath:[folder stringByAppendingPathComponent:@"zqnew one.txt"] error:nil];
    expect(@"a file that is gone, still in the list", answer_to(@"zqnew", @""), @"");
    if (access(list_path(true).fileSystemRepresentation, F_OK)) puts("FAIL  files: the first list is not kept"), g_bad = 1;
    let_list_age();
    expect(@"before the clock went back", answer_to(@"zqclock", @""), @"");
    wait_for_list();
    make(folder, @"zqclock one.txt", 0);
    dispatch_sync(search_queue(false), ^{ g_list_made -= 20; });
    atomic_store(&g_time_shift, -3600);
    NSString *clocked = answer_to(@"zqclock", @"zqclock one.txt");
    atomic_store(&g_time_shift, 0);
    expect(@"a file that came while the clock went back", clocked, @"zqclock one.txt");
    NSString *shut = [folder stringByAppendingPathComponent:@"zqshut"];
    [NSFileManager.defaultManager createDirectoryAtPath:shut withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0} error:nil];
    let_list_age();
    answer_to(@"zqshut", @"zqshut");
    wait_for_list();
    dispatch_sync(search_queue(false), ^{
        expect(@"a folder that cannot be listed", refused_folder(EACCES), shut);
        expect(@"a folder that macOS guards", refused_folder(EPERM) ?: @"none", @"none");
    });
    rmdir(shut.fileSystemRepresentation);
    if (spotlight_knows(folder.stringByDeletingLastPathComponent)) {
        CFAbsoluteTime from = CFAbsoluteTimeGetCurrent();
        for (int i = 0; i < 20; i++) spotlight_knows(NSHomeDirectory());
        printf("      files: whether Spotlight knows anything takes %.1f ms\n", (CFAbsoluteTimeGetCurrent() - from) * 50);
    }
    if (spotlight_knows(@"/private/tmp/bloodcast-nowhere")) puts("FAIL  files: Spotlight knows a folder that is not there"), g_bad = 1;
    for (NSString *p in @[list_path(false), list_path(true), documents_path()]) {
        NSString *half = [p stringByAppendingString:@".new"];
        [NSFileManager.defaultManager createDirectoryAtPath:half.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
        [@"half" writeToFile:half atomically:NO encoding:NSUTF8StringEncoding error:nil];
    }
    bloodcast_own_list(0);
    dispatch_sync(search_queue(false), ^{});
    if (!access(list_path(true).fileSystemRepresentation, F_OK) || g_list.folder_count) puts("FAIL  files: the list is not forgotten"), g_bad = 1;
    for (NSString *p in @[list_path(false), list_path(true), documents_path()]) {
        if (!access([[p stringByAppendingString:@".new"] fileSystemRepresentation], F_OK)) puts("FAIL  files: half a list or document cache is still there"), g_bad = 1;
    }
}

static bool ran(NSString *program, NSArray<NSString *> *arguments, NSString *folder) {
    NSTask *t = [NSTask new];
    t.executableURL = [NSURL fileURLWithPath:program];
    t.arguments = arguments;
    t.currentDirectoryURL = [NSURL fileURLWithPath:folder];
    t.standardOutput = NSFileHandle.fileHandleWithNullDevice;
    if (![t launchAndReturnError:nil]) return false;
    [t waitUntilExit];
    return t.terminationStatus == 0;
}

static void write_to(NSString *folder, NSString *name, NSString *text, int days) {
    make(folder, name, 0);
    [text writeToFile:[folder stringByAppendingPathComponent:name] atomically:NO encoding:NSUTF8StringEncoding error:nil];
    [NSFileManager.defaultManager setAttributes:@{ NSFileModificationDate: [NSDate dateWithTimeIntervalSinceNow:-86400.0 * days] } ofItemAtPath:[folder stringByAppendingPathComponent:name] error:nil];
}

static void write_bytes(NSString *folder, NSString *name, NSData *data, int days) {
    make(folder, name, 0);
    NSString *path = [folder stringByAppendingPathComponent:name];
    [data writeToFile:path atomically:NO];
    [NSFileManager.defaultManager setAttributes:@{ NSFileModificationDate: [NSDate dateWithTimeIntervalSinceNow:-86400.0 * days] } ofItemAtPath:path error:nil];
}

static void draw_pdf(NSString *path, NSArray<NSString *> *pages) {
    CGRect page = CGRectMake(0, 0, 600, 400);
    CGContextRef c = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], &page, NULL);
    for (NSString *text in pages) {
        CGPDFContextBeginPage(c, NULL);
        [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithCGContext:c flipped:NO]];
        [text drawInRect:CGRectMake(40, 40, 520, 320) withAttributes:@{ NSFontAttributeName: [NSFont fontWithName:@"Helvetica" size:14] }];
        CGPDFContextEndPage(c);
    }
    [NSGraphicsContext setCurrentContext:nil];
    CGPDFContextClose(c);
    CGContextRelease(c);
}

static NSUInteger documents_kept(void) {
    KeptTexts k = open_texts(documents_path().fileSystemRepresentation);
    NSUInteger n = k.count;
    close_texts(&k);
    return n;
}

static int open_fds(void) { int n = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, NULL, 0); return n > 0 ? n / (int)sizeof(struct proc_fdinfo) : -1; }

static void check_handles(NSString *folder) {
    NSString *docx = [folder stringByAppendingPathComponent:@"word.docx"];
    const DocumentKind *kind = document_kind(docx.UTF8String);
    if (!kind) return;
    int before = open_fds();
    for (int i = 0; i < 200; i++) @autoreleasepool { (void)text_of_parts(docx, kind); }
    usleep(50000);
    if (open_fds() > before + 4) puts("FAIL  files: the parts of a document keep file descriptors"), g_bad = 1;
    before = open_fds();
    for (int i = 0; i < 30; i++) @autoreleasepool {
        Helper h = new_helper();
        if (h.task) { char *text = ask_helper(&h, docx, 0); free(text); }
        end_helper(&h);
    }
    usleep(50000);
    if (open_fds() > before + 4) puts("FAIL  files: a document reader keeps file descriptors"), g_bad = 1;
}

// unzip takes such names for patterns, which others may fit.
static void check_signs(NSString *folder) {
    NSString *in = [folder stringByAppendingPathComponent:@"Signs [1]"];
    const char *names[] = { "plan 1.docx", "plan [1].docx", "plan *.docx", "plan ?.docx", "plan [\\1].docx", "plan \\.docx" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        write_to(in, @"word/document.xml", [NSString stringWithFormat:@"<w:p><w:t>zqsign%zu</w:t></w:p>", i], 0);
        // Under a plain name first, for zip has patterns too.
        ran(@"/usr/bin/zip", @[@"-qrm", @"new.zip", @"word"], in);
        [NSFileManager.defaultManager moveItemAtPath:[in stringByAppendingPathComponent:@"new.zip"] toPath:[in stringByAppendingPathComponent:@(names[i])] error:nil];
    }
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        NSData *said = text_of_document([in stringByAppendingPathComponent:@(names[i])]);
        expect([@"the words of " stringByAppendingString:@(names[i])], [@((const char *)said.bytes ?: "") stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet], [NSString stringWithFormat:@"zqsign%zu", i]);
    }
    [NSFileManager.defaultManager removeItemAtPath:in error:nil];
}

// What is not known about a document is not kept, and it is left alone for a while.
static void check_given_up(NSString *in) {
    NSString *paper = [in stringByAppendingPathComponent:@"paper.pdf"];
    Helper h = new_helper();
    kill(h.task.processIdentifier, SIGKILL);
    usleep(20000);
    char *text = ask_helper(&h, paper, atomic_load(&g_asked));
    if (text) puts("FAIL  files: a document whose reader ended says something"), g_bad = 1;
    free(text);
    end_helper(&h);
    give_up("/zq one.pdf", 5);
    if (!is_given_up("/zq one.pdf", 5) || is_given_up("/zq one.pdf", 6) || is_given_up("/zq two.pdf", 5)) puts("FAIL  files: the wrong document is given up"), g_bad = 1;
    for (size_t i = 0; i < sizeof given_up / sizeof *given_up; i++) given_up[i].since -= GIVEN_UP_SECONDS;
    if (is_given_up("/zq one.pdf", 5)) puts("FAIL  files: a document is given up for good"), g_bad = 1;
}

static void check_inside(NSString *folder) {
    g_bad |= wrongly_folded();
    check_signs(folder);
    NSString *in = [folder stringByAppendingPathComponent:@"Inside [1]"], *(^says_it)(NSString *, NSString *) = ^(NSString *query, NSString *wanted) { return answer_as(@"files\nw", query, wanted); };
    write_to(in, @"plain.txt", @"The zqwalrus said “zqquoted” things, and 今日は猫を見た. Ședință.", 1);
    write_to(in, @"other.md", @"Nothing of it: xzqwalrus.", 2);
    write_to(in, @"source.txt", @"A zqwalrus and the café.\nZqsecond line", 0);
    for (NSString *type in @[@"docx", @"odt", @"rtf", @"doc"]) if (!ran(@"/usr/bin/textutil", @[@"-convert", type, @"source.txt", @"-output", [@"word." stringByAppendingString:type]], in)) puts("      files: textutil makes no documents here");
    [NSFileManager.defaultManager removeItemAtPath:[in stringByAppendingPathComponent:@"source.txt"] error:nil];
    write_to(in, @"xl/sharedStrings.xml", @"<sst><si><r><t>zqwal</t></r><r><t>rus</t></r></si><si><t>R&amp;D &#x7A;qcell</t></si></sst>", 0);
    write_to(in, @"ppt/slides/slide1.xml", @"<p:sld><a:p><a:r><a:t>zqwalrus</a:t></a:r></a:p><a:p><a:r><a:t>zqslide</a:t></a:r></a:p></p:sld>", 0);
    write_to(in, @"OEBPS/one.xhtml", @"<html><style>zqstyle</style><p>zqwalrus</p><p>zqbook</p></html>", 0);
    ran(@"/usr/bin/zip", @[@"-qrm", @"sheet.xlsx", @"xl"], in), ran(@"/usr/bin/zip", @[@"-qrm", @"slides.pptx", @"ppt"], in), ran(@"/usr/bin/zip", @[@"-qrm", @"book.epub", @"OEBPS"], in);
    draw_pdf([in stringByAppendingPathComponent:@"paper.pdf"], @[@"First page", @"A zqwalrus in the zqoffice, and an exam-\nple of zqfinancial offers"]);
    write_to(in, @"broken.pdf", @"%PDF-1.7 zqwalrus", 0);
    NSMutableData *le = [NSMutableData dataWithBytes:"\xFF\xFE" length:2], *be = [NSMutableData dataWithBytes:"\xFE\xFF" length:2];
    [le appendData:[@"zqle two café 今日は" dataUsingEncoding:NSUTF16LittleEndianStringEncoding]];
    [be appendData:[@"zqbe two café 今日は" dataUsingEncoding:NSUTF16BigEndianStringEncoding]];
    NSMutableData *bom8 = [NSMutableData dataWithBytes:"\xEF\xBB\xBF" length:3];
    [bom8 appendData:[@"zqmark two café" dataUsingEncoding:NSUTF8StringEncoding]];
    write_bytes(in, @"le.txt", le, 6);
    write_bytes(in, @"be.txt", be, 7);
    write_bytes(in, @"no.txt", [@"zqno two café" dataUsingEncoding:NSUTF16LittleEndianStringEncoding], 8);
    write_bytes(in, @"bom.txt", bom8, 9);
    write_bytes(in, @"latin.txt", [@"zqlatin two café" dataUsingEncoding:NSISOLatin1StringEncoding], 10);
    write_bytes(in, @"bin.dat", [NSData dataWithBytes:"zqbin\0\0\0" length:8], 11);
    NSArray<NSString *> *all = @[@"word.docx", @"word.odt", @"word.rtf", @"word.doc", @"sheet.xlsx", @"slides.pptx", @"book.epub", @"paper.pdf"];
    for (NSUInteger i = 0; i < all.count; i++) [NSFileManager.defaultManager setAttributes:@{ NSFileModificationDate: [NSDate dateWithTimeIntervalSinceNow:-3600.0 * (i + 1)] } ofItemAtPath:[in stringByAppendingPathComponent:all[i]] error:nil];
    let_list_age();
    NSString *wanted = [[all componentsJoinedByString:@"|"] stringByAppendingString:@"|plain.txt"];
    expect(@"a word in every kind of document", says_it(@"zqwalrus", wanted), wanted);
    check_handles(in);
    check_given_up(in);
    // With the broken one, and the sheet that is there already.
    expect(@"documents that are kept", @(documents_kept()).stringValue, @"10");
    struct { NSString *query, *names; } asked[] = {
        { @"ZQWALRUS cafe", @"word.docx|word.odt|word.rtf|word.doc" }, { @"zqsecond line", @"word.docx|word.odt|word.rtf|word.doc" }, { @"zqcell r&d", @"sheet.xlsx" }, { @"zqslide", @"slides.pptx" }, { @"zqbook", @"book.epub" }, { @"zqstyle", @"" },
        { @"zqoffice", @"paper.pdf" }, { @"zqfinancial example", @"paper.pdf" }, { @"zqquoted", @"plain.txt" }, { @"sedinta", @"plain.txt" }, { @"猫", @"plain.txt" }, { @"zqnowhere", @"" },
        { @"zqle café", @"le.txt" }, { @"zqle 今日", @"le.txt" }, { @"zqbe café", @"be.txt" }, { @"zqno café", @"no.txt" }, { @"zqmark café", @"bom.txt" }, { @"zqlatin café", @"latin.txt" }, { @"zqbin", @"" },
    };
    for (size_t i = 0; i < sizeof asked / sizeof *asked; i++) expect([@"inside files, asked for " stringByAppendingString:asked[i].query], says_it(asked[i].query, asked[i].names), asked[i].names);
    NSMutableData *novel = [NSMutableData dataWithLength:INSIDE_MOST + 9];
    memset(novel.mutableBytes, 'a', novel.length);
    expect(@"nothing found, and no long text there", says_it(@"zqnowhere", @""), @"");
    write_bytes(in, @"picture.dat", [NSMutableData dataWithLength:INSIDE_MOST + 9], 12);
    let_list_age();
    expect(@"nothing found, and what is long is no text", says_it(@"zqnowhere", @""), @"");
    write_bytes(in, @"novel.txt", novel, 12);
    let_list_age();
    expect(@"nothing found, and a text that is too long", says_it(@"zqnowhere", @"?"), @"?");
    [NSFileManager.defaultManager removeItemAtPath:[in stringByAppendingPathComponent:@"novel.txt"] error:nil];
    let_list_age();
    struct stat kept;
    if (stat(documents_path().fileSystemRepresentation, &kept) || (kept.st_mode & 0777) != 0600) puts("FAIL  files: others can read what documents say"), g_bad = 1;
    [NSFileManager.defaultManager removeItemAtPath:[in stringByAppendingPathComponent:@"paper.pdf"] error:nil];
    ran(@"/usr/bin/zip", @[@"-qd", @"slides.pptx", @"ppt/slides/slide1.xml"], in);
    let_list_age();
    expect(@"a document that is gone", says_it(@"zqoffice", @""), @"");
    expect(@"a document that changed", says_it(@"zqslide", @""), @"");
    if ([[NSData dataWithContentsOfFile:documents_path()] rangeOfData:[NSData dataWithBytes:"zqoffice" length:8] options:0 range:NSMakeRange(0, (NSUInteger)[NSFileManager.defaultManager attributesOfItemAtPath:documents_path() error:nil].fileSize)].length) puts("FAIL  files: what a document said is kept without it"), g_bad = 1;
    truncate(documents_path().fileSystemRepresentation, 40);
    expect(@"documents after the kept file broke", says_it(@"zqbook", @"book.epub"), @"book.epub");
    // An older Bloodcast kept what it took for the words.
    struct stat book;
    stat([in stringByAppendingPathComponent:@"book.epub"].fileSystemRepresentation, &book);
    unlink(documents_path().fileSystemRepresentation);
    int old = open(documents_path().fileSystemRepresentation, O_WRONLY | O_CREAT, 0600);
    write_text(old, book.st_mtimespec.tv_sec, [in stringByAppendingPathComponent:@"book.epub"].fileSystemRepresentation, "");
    close(old);
    expect(@"documents after an older Bloodcast", says_it(@"zqbook", @"book.epub"), @"book.epub");
    NSString *lockfx = [in stringByAppendingPathComponent:@"lockfx"], *bombfx = [in stringByAppendingPathComponent:@"bombfx"];
    NSMutableData *huge = [NSMutableData dataWithLength:18 * 1024 * 1024];
    memset(huge.mutableBytes, 'z', huge.length);
    memcpy(huge.mutableBytes, "zqbombword", 10);
    write_to([bombfx stringByAppendingPathComponent:@"word"], @"document.xml", @"", 0);
    [huge writeToFile:[bombfx stringByAppendingPathComponent:@"word/document.xml"] atomically:NO];
    ran(@"/usr/bin/zip", @[@"-q", [in stringByAppendingPathComponent:@"bomb.docx"], @"word/document.xml"], bombfx);
    [NSFileManager.defaultManager removeItemAtPath:bombfx error:nil];
    let_list_age();
    expect(@"nothing found, and a document that is too long", says_it(@"zqnowhere", @"?"), @"?");
    expect(@"a zip bomb is bounded", says_it(@"zqbombword", @"bomb.docx"), @"bomb.docx");
    [NSFileManager.defaultManager removeItemAtPath:[in stringByAppendingPathComponent:@"bomb.docx"] error:nil];
    write_to([lockfx stringByAppendingPathComponent:@"word"], @"document.xml", @"<w:document><w:p><w:r><w:t>zqlockedword</w:t></w:r></w:p></w:document>", 0);
    ran(@"/usr/bin/zip", @[@"-q", @"-P", @"topsecret", [in stringByAppendingPathComponent:@"locked.docx"], @"word/document.xml"], lockfx);
    [NSFileManager.defaultManager removeItemAtPath:lockfx error:nil];
    NSDictionary *lockinfo = @{(__bridge NSString *)kCGPDFContextUserPassword: @"secret", (__bridge NSString *)kCGPDFContextOwnerPassword: @"owner"};
    CGRect page = CGRectMake(0, 0, 600, 400);
    CGContextRef locked = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:[in stringByAppendingPathComponent:@"locked.pdf"]], &page, (__bridge CFDictionaryRef)lockinfo);
    CGPDFContextBeginPage(locked, NULL);
    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithCGContext:locked flipped:NO]];
    [@"zqlockedpdf" drawInRect:CGRectMake(40, 40, 520, 320) withAttributes:@{NSFontAttributeName: [NSFont fontWithName:@"Helvetica" size:14]}];
    [NSGraphicsContext setCurrentContext:nil];
    CGPDFContextEndPage(locked);
    CGPDFContextClose(locked);
    CGContextRelease(locked);
    let_list_age();
    expect(@"a locked document", says_it(@"zqlockedword", @""), @"");
    expect(@"a locked PDF", says_it(@"zqlockedpdf", @""), @"");
    pid_t kids[64];
    if (proc_listchildpids(getpid(), kids, sizeof kids) > 0) puts("FAIL  files: a reader stays behind"), g_bad = 1;
    bloodcast_own_list(0);
    dispatch_sync(search_queue(false), ^{});
    if (!access(documents_path().fileSystemRepresentation, F_OK)) puts("FAIL  files: what documents say is not forgotten"), g_bad = 1;
    [NSFileManager.defaultManager removeItemAtPath:in error:nil];
}

#include "links.inc"

static void check_going(void) {
    NSString *home = [NSHomeDirectory() stringByAppendingString:@"/"];
    struct { NSString *folder; const char *name; bool mounted; Going goes; } all[] = {
        { home, "Documents", false, GOES_IN_LATER }, { home, "Code", false, GOES_IN }, { home, "Pictures", false, GOES_IN }, { [home stringByAppendingString:@"Code/"], "Documents", false, GOES_IN },
        { [home stringByAppendingString:@"Library/"], "CloudStorage", false, GOES_IN_LATER }, { [home stringByAppendingString:@"Library/"], "Mail", false, STAYS_OUT }, { [home stringByAppendingString:@"Code/Library/"], "Mail", false, GOES_IN },
        { [home stringByAppendingString:@"Music/"], "Music", false, STAYS_OUT }, { [home stringByAppendingString:@"Movies/"], "TV", false, STAYS_OUT }, { [home stringByAppendingString:@"Music/"], "Mine", false, GOES_IN },
        { @"/", "System", false, STAYS_OUT }, { @"/", "Volumes", false, GOES_IN_LATER }, { @"/", "Users", false, GOES_IN }, { @"/Users/other/Library/", "Mail", false, STAYS_OUT }, { [home stringByAppendingString:@"Code/"], "node_modules", false, STAYS_OUT },
        { [home stringByAppendingString:@"Code/"], "Server", true, STAYS_OUT }, { @"/Volumes/", "Server that is not there", true, STAYS_OUT },
    };
    g_list_top = "/";
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) expect([NSString stringWithFormat:@"going from %@ into %s", all[i].folder, all[i].name], @(going_into(all[i].folder.fileSystemRepresentation, all[i].name, all[i].mounted)).stringValue, @(all[i].goes).stringValue);
}

static void check_found(NSString *folder) {
    struct { NSString *name; int days; } files[] = {
        { @"Zqv-Dots.dwg", 400 }, { @"zqv other dots here.txt", 0 }, { @"Zqw_Budget.v2.xlsx", 300 }, { @"zqw about the budget.v2 meeting.txt", 0 }, { @"zqu dots.txt", 500 }, { @"Zqu_Dots.txt", 0 },
        { @"zqx 100% done.txt", 0 }, { @"zqx C++ notes.txt", 0 }, { @"zqx F# (new).txt", 0 }, { @"zqx O'Brien.txt", 0 }, { @"zqx O’Brennan.txt", 0 }, { @"zqx L'été.txt", 0 },
        { @"xzqłódźkay.txt", 900 }, { @"zqt Zqłódźka.txt", 0 }, { @"xxzqorstedyy.txt", 900 }, { @"zqt Zqørsted.txt", 0 }, { @"zqt Zqstraße.txt", 0 },
        { @"zqs taxes/", 0 }, { @"zqs taxes.txt", 0 }, { @"zqr new folder/", 0 }, { @"zqr new folder.txt", 9 },
        { @"zqkind.ts", 0 }, { @"zqkind.mkv", 0 }, { @"zqkind.rar", 0 }, { @"zqkind.tex", 0 }, { @"zqkind.png", 0 },
        // The number is what the app calls itself.
        { @"One/Zqapp.app/Contents/Info.plist", 1 }, { @"Two/Zqapp.app/Contents/Info.plist", 1 }, { @"Zqother.app/Contents/Info.plist", 2 }, { @"Zqother.app/Contents/Zqpart.app/Contents/Info.plist", 3 },
        { @"Zq.xcarchive/Products/Applications/Zqkept.app/Contents/Info.plist", 4 }, { @"Zqphone.app/Info.plist", 5 }, { @".Trash/Zqgone.app/Contents/Info.plist", 6 }, { @"zqlast.txt", 0 },
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) make(folder, files[i].name, files[i].days);
    struct { NSString *query; char kind; NSString *names; } asked[] = {
        { @"zqv dots", 0, @"Zqv-Dots.dwg|zqv other dots here.txt" }, { @"dots zqv", 0, @"Zqv-Dots.dwg|zqv other dots here.txt" }, { @"zqw budget v2", 0, @"Zqw_Budget.v2.xlsx|zqw about the budget.v2 meeting.txt" }, { @"zqu dots", 0, @"zqu dots.txt|Zqu_Dots.txt" },
        { @"zqx 100%", 0, @"zqx 100% done.txt" }, { @"zqx c++", 0, @"zqx C++ notes.txt" }, { @"zqx f#", 0, @"zqx F# (new).txt" }, { @"zqx (new)", 0, @"zqx F# (new).txt" }, { @"zqx o'brien", 0, @"zqx O'Brien.txt" }, { @"zqx o'brennan", 0, @"zqx O’Brennan.txt" }, { @"zqx o’brien", 0, @"zqx O'Brien.txt" }, { @"zqx l'été", 0, @"zqx L'été.txt" },
        { @"zqlodzka", 0, @"zqt Zqłódźka.txt|xzqłódźkay.txt" }, { @"zqorsted", 0, @"zqt Zqørsted.txt|xxzqorstedyy.txt" }, { @"zqstrasse", 0, @"zqt Zqstraße.txt" },
        { @"folder zqs taxes", 0, @"zqs taxes" }, { @"zqs taxes folder", 0, @"zqs taxes" }, { @"zqs taxes", 'd', @"zqs taxes" }, { @"zqr new folder", 0, @"zqr new folder|zqr new folder.txt" },
        { @"zqkind", 'v', @"zqkind.mkv" }, { @"zqkind", 'z', @"zqkind.rar" }, { @"zqkind .ts", 't', @"zqkind.ts" }, { @"zqkind .tex", 't', @"zqkind.tex" }, { @"zqapp", 0, @"" },
    };
    List own = {};
    list_again(&own, folder);
    g_own = &own;
    for (size_t i = 0; i < sizeof asked / sizeof *asked; i++) expect([@"the own list, asked for " stringByAppendingString:asked[i].query], found_in(folder, asked[i].query, asked[i].kind), asked[i].names);
    g_own = NULL;
    drop_list(&own);
    check_list(folder);
    check_answers(folder);
    check_inside(folder);
    if (!waits_for(folder, @"zqlast", @"zqlast.txt") || !waits_for(folder, @"zqkind png", @"zqkind.png")) { puts("      files: Spotlight does not look at new files here, so what it finds is not checked"); return; }
    for (size_t i = 0; i < sizeof asked / sizeof *asked; i++) expect(asked[i].query, found_in(folder, asked[i].query, asked[i].kind), asked[i].names);
    NSMutableArray<NSString *> *apps = [NSMutableArray array];
    // Spotlight takes a while for an app on a busy Mac.
    for (int i = 0; i < 40 && apps.count < 2; i++) {
        if (i) usleep(250000);
        [apps removeAllObjects];
        for (NSString *path in find_apps()) if ([path hasPrefix:folder]) [apps addObject:path.lastPathComponent];
    }
    expect(@"looking for apps", [[apps sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@"|"], @"Zqapp.app|Zqother.app");
    g_woken = false;
    bloodcast_look_for_apps();
    for (int i = 0; i < 100 && !g_woken; i++) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    NSMutableData *told = [NSMutableData dataWithLength:bloodcast_apps_found(NULL, 0)];
    uint64_t n = bloodcast_apps_found(told.mutableBytes, told.length);
    NSString *lines = [[NSString alloc] initWithBytes:told.bytes length:n encoding:NSUTF8StringEncoding];
    if (![lines containsString:[NSString stringWithFormat:@"\n%@/Zqother.app\tShown Zqother\n", folder]] || bloodcast_apps_found(NULL, 0)) puts("FAIL  files: the list of apps is not handed over once"), g_bad = 1;
}

static void check_shots(void) {
    NSMutableArray<NSArray *> *shots = [NSMutableArray array];
    for (int i = 0; i < 2000; i++) [shots addObject:@[[NSDate dateWithTimeIntervalSince1970:i * 60], [NSString stringWithFormat:@"/Users/nobody/Desktop/zqshot %d.mov", i], NSDate.distantPast, @1, @[@"public.movie"]]];
    CFAbsoluteTime from = CFAbsoluteTimeGetCurrent();
    NSArray<NSString *> *lines = shots_from(shots, @"", false, 0);
    printf("      files: 2000 screenshots take %.0f ms\n", (CFAbsoluteTimeGetCurrent() - from) * 1000);
    expect(@"screenshots shown of 2000", @(lines.count).stringValue, @"2000");
    expect(@"the oldest of them", [[lines.lastObject componentsSeparatedByString:@"\t"][0] lastPathComponent], @"zqshot 0.mov");
}

static void check_own_more(void) {
    char made[64];
    snprintf(made, sizeof made, "/tmp/bloodcast-own.XXXXXX");
    if (!mkdtemp(made)) { puts("FAIL  files: no temp folder for the own list"); g_bad = 1; return; }
    NSString *root = @(made);
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *many = [root stringByAppendingPathComponent:@"many"];
    [files createDirectoryAtPath:many withIntermediateDirectories:YES attributes:nil error:nil];
    for (int i = 0; i < 1500; i++) {
        char name[64];
        snprintf(name, sizeof name, "zqthousand %04d.txt", i);
        [@"" writeToFile:[many stringByAppendingPathComponent:@(name)] atomically:NO encoding:NSUTF8StringEncoding error:nil];
    }
    NSString *deep = root;
    for (int i = 0; i < 200; i++) deep = [deep stringByAppendingPathComponent:(i & 1) ? @"d" : @"e"];
    [files createDirectoryAtPath:deep withIntermediateDirectories:YES attributes:nil error:nil];
    [@"x" writeToFile:[deep stringByAppendingPathComponent:@"zqdeepbottom.txt"] atomically:NO encoding:NSUTF8StringEncoding error:nil];
    char one[PATH_MAX], two[PATH_MAX];
    snprintf(one, sizeof one, "%s/loopdir", root.fileSystemRepresentation);
    mkdir(one, 0700);
    snprintf(two, sizeof two, "%s/loopdir/back", root.fileSystemRepresentation);
    symlink("..", two);
    snprintf(two, sizeof two, "%s/loopfile", root.fileSystemRepresentation);
    symlink("loopfile", two);
    snprintf(one, sizeof one, "%s/noperm", root.fileSystemRepresentation);
    mkdir(one, 0700);
    snprintf(two, sizeof two, "%s/noperm/zqnopermfile.txt", root.fileSystemRepresentation);
    [@"x" writeToFile:@(two) atomically:NO encoding:NSUTF8StringEncoding error:nil];
    chmod(one, 000);
    NSString *churn = [root stringByAppendingPathComponent:@"churn"];
    [files createDirectoryAtPath:churn withIntermediateDirectories:YES attributes:nil error:nil];
    for (int i = 0; i < 100; i++) {
        char name[64];
        snprintf(name, sizeof name, "base %03d.txt", i);
        [@"" writeToFile:[churn stringByAppendingPathComponent:@(name)] atomically:NO encoding:NSUTF8StringEncoding error:nil];
    }
    List l = {};
    g_list_top = root.fileSystemRepresentation;
    g_own = &l;
    list_again(&l, root);
    expect(@"thousands in one folder", found_anywhere(root, @"zqthousand 1499", 0), @"zqthousand 1499.txt");
    expect(@"two hundred folders deep", found_anywhere(root, @"zqdeepbottom", 0), @"zqdeepbottom.txt");
    expect(@"a folder that can't be read", found_anywhere(root, @"zqnopermfile", 0), @"");
    if (l.folder_count < 200 || !is_sound(&l)) puts("FAIL  files: the list with loops and depth is not whole"), g_bad = 1;
    __block _Atomic int stop = 0;
    dispatch_group_t group = dispatch_group_create();
    dispatch_group_async(group, dispatch_get_global_queue(0, 0), ^{
        for (int i = 0; !atomic_load(&stop); i++) {
            char a[64], b[64];
            snprintf(a, sizeof a, "churn-%d.txt", i % 60);
            snprintf(b, sizeof b, "moved-%d.txt", i % 60);
            NSString *pa = [churn stringByAppendingPathComponent:@(a)], *pb = [churn stringByAppendingPathComponent:@(b)];
            [@"" writeToFile:pa atomically:NO encoding:NSUTF8StringEncoding error:nil];
            [files moveItemAtPath:pa toPath:pb error:nil];
            if (i % 3 == 0) [files removeItemAtPath:pb error:nil];
        }
    });
    for (int r = 0; r < 3; r++) {
        list_again(&l, root);
        if (!is_sound(&l)) puts("FAIL  files: the list is broken while files change"), g_bad = 1;
    }
    atomic_store(&stop, 1);
    dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
    drop_list(&l);
    g_own = NULL;
    chmod(one, 0700);
    [files removeItemAtPath:root error:nil];
}

static void check_cache_links(void) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *folder = cache_path().stringByDeletingLastPathComponent, *target = [folder stringByAppendingPathComponent:@"target"];
    [files createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
    [@"mine" writeToFile:target atomically:NO encoding:NSUTF8StringEncoding error:nil];
    NSString *lp = list_path(true), *lhalf = [lp stringByAppendingString:@".new"];
    unlink(lp.fileSystemRepresentation), unlink(lhalf.fileSystemRepresentation);
    [files createSymbolicLinkAtPath:lhalf withDestinationPath:target error:nil];
    List l = {};
    save_list(&l, true);
    if (![[NSString stringWithContentsOfFile:target encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]) puts("FAIL  files: saving the own list writes through a link"), g_bad = 1;
    unlink(lp.fileSystemRepresentation), unlink(lhalf.fileSystemRepresentation);
    NSString *df = documents_path(), *dhalf = [df stringByAppendingString:@".new"];
    unlink(df.fileSystemRepresentation), unlink(dhalf.fileSystemRepresentation);
    const char raw[] = "100\0/nowhere/bloodcast-gone.txt\0words\0";
    [[NSData dataWithBytes:raw length:sizeof raw - 1] writeToFile:df atomically:NO];
    [files createSymbolicLinkAtPath:dhalf withDestinationPath:target error:nil];
    KeptTexts k = current_texts(df.fileSystemRepresentation);
    close_texts(&k);
    if (![[NSString stringWithContentsOfFile:target encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]) puts("FAIL  files: saving the document cache writes through a link"), g_bad = 1;
    unlink(df.fileSystemRepresentation), unlink(dhalf.fileSystemRepresentation), unlink(target.fileSystemRepresentation);
    if (!g_bad) puts("ok    the own list and document cache do not write through links");
}

static void quiet_signal(int sig) { (void)sig; }
typedef struct { int fd; size_t len; pthread_t writer; } Drain;
static void *drain_pipe(void *data) {
    Drain *d = data;
    // The pipe is full, so the writer waits in the middle of its write.
    usleep(100000);
    pthread_kill(d->writer, SIGUSR1);
    char part[4096];
    size_t got = 0;
    while (got < d->len) {
        ssize_t n = read(d->fd, part, sizeof part < d->len - got ? sizeof part : d->len - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += (size_t)n;
    }
    return NULL;
}

static void check_interrupted_write(void) {
    int ends[2];
    if (pipe(ends) != 0) return;
    const int flags = fcntl(ends[1], F_GETFL, 0);
    fcntl(ends[1], F_SETFL, flags | O_NONBLOCK);
    char fill[4096];
    memset(fill, 'x', sizeof fill);
    while (write(ends[1], fill, sizeof fill) > 0) {}
    fcntl(ends[1], F_SETFL, flags);
    struct sigaction action = {}, old;
    action.sa_handler = quiet_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGUSR1, &action, &old);
    const size_t total = 1u << 20;
    char *data = malloc(total);
    memset(data, 'z', total);
    pthread_t reader;
    Drain d = { ends[0], total, pthread_self() };
    pthread_create(&reader, NULL, drain_pipe, &d);
    const bool wrote = write_whole(ends[1], data, total);
    sigaction(SIGUSR1, &old, NULL);
    if (!wrote) close(ends[1]);
    pthread_join(reader, NULL);
    close(ends[0]);
    if (wrote) close(ends[1]);
    free(data);
    if (!wrote) puts("FAIL  files: a signal during a write loses what was written"), g_bad = 1;
    else puts("ok    a signal during a write keeps what was written");
}

static void check_texts_cache(void) {
    NSString *c = cache_path(), *half = [c stringByAppendingString:@".new"];
    NSFileManager *files = NSFileManager.defaultManager;
    [files createDirectoryAtPath:c.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [@"gone\ttext\n" writeToFile:c atomically:NO encoding:NSUTF8StringEncoding error:nil];
    [@"half\ttext\n" writeToFile:half atomically:NO encoding:NSUTF8StringEncoding error:nil];
    bloodcast_texts_forget();
    if (access(c.fileSystemRepresentation, F_OK) == 0) puts("FAIL  files: the screenshot texts are still there"), g_bad = 1;
    if (access(half.fileSystemRepresentation, F_OK) == 0) puts("FAIL  files: half a file of screenshot texts is still there"), g_bad = 1;
    if (!g_bad) puts("ok    texts cache is forgotten");
    NSString *target = [NSHomeDirectory() stringByAppendingPathComponent:@"target"];
    [@"mine" writeToFile:target atomically:NO encoding:NSUTF8StringEncoding error:nil];
    [files createSymbolicLinkAtPath:half withDestinationPath:target error:nil];
    save_texts();
    if (![[NSString stringWithContentsOfFile:target encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]) puts("FAIL  files: saving the screenshot texts writes through a link"), g_bad = 1;
    if (!g_bad) puts("ok    the texts cache does not write through a link");
}

// Names of 100 smiling faces, which is more than a disk takes, twice in the same folder.
static void check_long_names(const char *folder) {
    for (size_t shift = 0; shift < 4; shift++) {
        char wanted[420], name[NEW_NAME];
        memset(wanted, 'a', shift);
        for (size_t i = 0; i < 100; i++) memcpy(wanted + shift + i * 4, "\xF0\x9F\x99\x82", 4);
        strcpy(wanted + shift + 400, ".txt");
        for (int nth = 1; nth < 3; nth++) {
            NewFile *f = new_begin(open(folder, O_RDONLY | O_DIRECTORY));
            if (!f || !new_end(f, wanted, name) || strlen(name) < 250 || !is_utf8((const unsigned char *)name, strlen(name)) || !strstr(name, nth > 1 ? " 2.txt" : ".txt")) printf("FAIL  files: one with a name that is too long is not kept: %s\n", f ? name : ""), g_bad = 1;
        }
    }
    char wanted[420] = "note.", name[NEW_NAME];
    for (size_t i = 0; i < 100; i++) memcpy(wanted + 5 + i * 3, "\xE6\x97\xA5", 4);
    NewFile *f = new_begin(open(folder, O_RDONLY | O_DIRECTORY));
    if (!f || !new_end(f, wanted, name) || !is_utf8((const unsigned char *)name, strlen(name))) puts("FAIL  files: one with an ending that is too long is not kept"), g_bad = 1;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "texts")) {
        @autoreleasepool { check_texts_cache(); return g_bad; }
    }
    if (bloodcast_reader()) return 0;
    @autoreleasepool {
        NSString *home = NSHomeDirectory();
        struct { NSString *path; bool clutter; } all[] = {
            // A folder that someone calls Library is theirs.
            { [home stringByAppendingString:@"/Documents/Library/Books/one.txt"], false }, { @"/Users/other/Documents/Library/one.txt", false }, { @"/Volumes/Disk/Library/one.txt", false },
            { [home stringByAppendingString:@"/Library"], false }, { @"/Users/Shared/one/Library/two.txt", false },
            { [home stringByAppendingString:@"/Library/Caches/one.txt"], true }, { @"/Users/other/Library/Mail/one.txt", true }, { @"/Library/Fonts/one.ttf", true }, { @"/System/Library/one.txt", true },
            { @"/System/Volumes/Data/Users/other/Library/Mail/one.txt", true }, { @"/System/Volumes/Data/Library/Fonts/one.ttf", true }, { @"/System/Volumes/Data/Users/other/Documents/Library/one.txt", false },
            { [home stringByAppendingString:@"/Library/Mobile Documents/com~apple~CloudDocs/one.txt"], false }, { [home stringByAppendingString:@"/Library/CloudStorage/Drive/one.txt"], false },
            { [home stringByAppendingString:@"/Code/node_modules/one.js"], true }, { [home stringByAppendingString:@"/.config/one"], true }, { @"/Applications/One.app/Contents/one", true },
        };
        for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (is_clutter(all[i].path) != all[i].clutter) printf("FAIL  files: %s is %s\n", all[i].path.UTF8String, all[i].clutter ? "clutter" : "somebody's"), g_bad = 1;
        NSArray<NSString *> *places = @[@"home", @"/Users/one/Code", @"/Users/one/Old"];
        if (!is_left_out(@"/Users/one/Code/a/b.txt", places) || !is_left_out(@"/Users/one/Old", places) || !is_left_out(@"/System/Volumes/Data/Users/one/Code/b.txt", places) || is_left_out(@"/Users/one/Codes/a.txt", places) || is_left_out(@"/Users/one/Documents/Code/a.txt", places) || is_left_out(@"home/a.txt", places)) puts("FAIL  files: what is left out"), g_bad = 1;
        check_kinds();
        check_shots();
        check_copied_picture();
        check_cache_links();
        check_interrupted_write();
        check_going();
        char cut[6] = { 'z', (char)0xC3, 0, 'x', 'y', 0 }, other[6] = { 'z', (char)0xCC, 0, 'x', 'y', 0 }, plain[16];
        fold(cut, plain, sizeof plain);
        if (strcmp(plain, "z\xC3")) puts("FAIL  files: a letter cut in half read past its end"), g_bad = 1;
        fold(other, plain, sizeof plain);
        if (strcmp(plain, "z\xCC")) puts("FAIL  files: an accent cut in half read past its end"), g_bad = 1;
        char *tag = malloc(100003);
        memset(tag, ':', 100002), tag[0] = '<', tag[100001] = '>', tag[100002] = 0;
        drop_tags(tag);
        if (*tag) puts("FAIL  files: a tag of many parts is not dropped"), g_bad = 1;
        free(tag);
        char made[1024];
        snprintf(made, sizeof made, "%s/bloodcast-check.XXXXXX", home.fileSystemRepresentation);
        if (mkdtemp(made)) {
            char both[1100];
            snprintf(both, sizeof both, "%s/both", made);
            const char *kept_in = both;
            dispatch_apply(2000, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t i) { keep_text(kept_in, (int64_t)i, "/a document", "its words"); });
            KeptTexts all = open_texts(both);
            if (all.count != 2000) printf("FAIL  files: of 2000 documents kept at once, %zu are there\n", all.count), g_bad = 1;
            close_texts(&all), unlink(both);
            check_found(@(made));
            check_long_names(made);
            if (![NSFileManager.defaultManager removeItemAtPath:@(made) error:nil]) printf("FAIL  files: %s stays behind\n", made), g_bad = 1;
        }
        check_own_more();
        check_links();
        if (!g_bad) puts("ok    files");
        return g_bad;
    }
}
