// Checks that reading a copy never holds up the main thread: neither a large picture, nor an app that promised what it copied and hangs.
// The clipboard is one of its own.
#import "../../native/mac/shared.h"
#include <objc/runtime.h>
#include <signal.h>
#include <spawn.h>
#include "stand_ins.inc"

uint64_t bloodcast_clipboard_ready(int64_t stamp, uint64_t most);
int64_t bloodcast_clipboard_files(int64_t stamp, uint8_t *out, size_t cap);
int64_t bloodcast_clipboard_text(int64_t stamp, uint8_t *out, size_t cap);
int64_t bloodcast_clipboard_picture(int64_t stamp, uint8_t *out, size_t cap);
int64_t bloodcast_clipboard_style(int64_t stamp, uint64_t most, uint8_t *out, size_t cap);
uint64_t bloodcast_style_copy(uint64_t style, const uint8_t *text, size_t len);
uint64_t bloodcast_kept_copy(const uint8_t *name, size_t len);
uint64_t bloodcast_clipboard_empty(void);

static NSPasteboard *g_board;
static NSData *g_kept;
static bool g_secret;
static NSPasteboard *made_up(id self, SEL name) { (void)self, (void)name; return g_board; }
int64_t bloodcast_clipboard_stamp(void) { return (g_board.changeCount + 1) * (g_secret ? -1 : 1); }
int64_t bloodcast_lent_stamp(void) { return 0; }
void bloodcast_keep_picture(uint64_t name, NSData *png) { (void)name; g_kept = png; }
NSData *bloodcast_picture(uint64_t name) { return name == 7 ? g_kept : nil; }

@interface Promise : NSObject <NSPasteboardItemDataProvider>
@end
@implementation Promise
- (void)pasteboard:(NSPasteboard *)pb item:(NSPasteboardItem *)item provideDataForType:(NSPasteboardType)type { (void)pb; [item setString:@"late" forType:type]; }
@end

// Another process: it promises a text on the clipboard `name`, and hangs.
static int promise(const char *name) {
    static Promise *p;
    p = [Promise new];
    NSPasteboard *pb = [NSPasteboard pasteboardWithName:@(name)];
    NSPasteboardItem *item = [NSPasteboardItem new];
    [item setDataProvider:p forTypes:@[NSPasteboardTypeString]];
    [pb clearContents];
    [pb writeObjects:@[item]];
    sleep(20);
    return 0;
}

static double g_took, g_held;
// The Macs of GitHub stand still by themselves now and then. Who waits for an app that hangs stands still for much longer.
static double patience(void) { return getenv("CI") ? 0.25 : 0.05; }
// How `ready` answers, once it says something else than 0, with the main thread going on. Keeps the longest time in which it stood still.
static uint64_t wait_for(uint64_t most, bool late) {
    double start = CFAbsoluteTimeGetCurrent(), before = start;
    g_held = 0;
    for (;;) {
        uint64_t said = bloodcast_clipboard_ready(bloodcast_clipboard_stamp(), most);
        double now = CFAbsoluteTimeGetCurrent();
        g_held = MAX(g_held, now - before);
        before = now;
        g_took = now - start;
        if ((said && !(late && said == 2)) || now - start > 20) return said;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
    }
}
static uint64_t ready(uint64_t most) { return wait_for(most, false); }
// Bloodcast looks again when that takes long.
static uint64_t ready_late(uint64_t most) { return wait_for(most, true); }
static NSString *took(int64_t (*from)(int64_t, uint8_t *, size_t)) {
    uint8_t out[4096];
    int64_t n = from(bloodcast_clipboard_stamp(), out, sizeof out);
    return n < 0 ? @"-1" : bloodcast_text_of(out, (size_t)n);
}
static pid_t g_child;
static void end(int code) {
    if (g_child) kill(g_child, SIGKILL);
    [g_board releaseGlobally];
    exit(code);
}
static void expect(const char *what, bool ok) {
    if (ok) return;
    fprintf(stderr, "clipboard: FAILED %s (%.0f ms, stood still for %.0f ms)\n", what, g_took * 1e3, g_held * 1e3);
    end(1);
}
static void copy(NSString *text) {
    [g_board clearContents];
    [g_board setString:text forType:NSPasteboardTypeString];
}

static uint64_t kept_copy(NSString *name) {
    NSData *d = [name dataUsingEncoding:NSUTF8StringEncoding];
    return bloodcast_kept_copy(d.bytes, d.length);
}

// What an extension keeps goes on the clipboard only when it is a picture, and in its own folder.
static void what_is_kept(void) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *own = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString], *kept = [own stringByAppendingPathComponent:@"kept"];
    [files createDirectoryAtPath:kept withIntermediateDirectories:YES attributes:nil error:nil];
    NSBitmapImageRep *made = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:8 pixelsHigh:5 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:32 bitsPerPixel:32];
    memset(made.bitmapData, 200, 160);
    NSData *png = [made representationUsingType:NSBitmapImageFileTypePNG properties:@{}], *gif = [made representationUsingType:NSBitmapImageFileTypeGIF properties:@{}];
    NSString *(^put)(NSString *, NSData *) = ^(NSString *name, NSData *data) { [data writeToFile:[kept stringByAppendingPathComponent:name] atomically:NO]; return [NSString stringWithFormat:@"%@\n%@", kept, name]; };
    expect("a picture that is kept is copied as it is", kept_copy(put(@"a.png", png)) == 1 && [[g_board dataForType:NSPasteboardTypePNG] isEqual:png]);
    expect("one that can move goes as that and as a PNG", kept_copy(put(@"b.gif", gif)) == 1 && [[g_board dataForType:@"com.compuserve.gif"] isEqual:gif] && [NSBitmapImageRep imageRepWithData:[g_board dataForType:NSPasteboardTypePNG]].pixelsWide == 8);
    copy(@"mine");
    [png writeToFile:[own stringByAppendingPathComponent:@"other.png"] atomically:NO];
    symlink("../other.png", [kept stringByAppendingPathComponent:@"link.png"].fileSystemRepresentation);
    link([own stringByAppendingPathComponent:@"other.png"].fileSystemRepresentation, [kept stringByAppendingPathComponent:@"hard.png"].fileSystemRepresentation);
    NSString *(^named)(NSString *) = ^(NSString *name) { return [NSString stringWithFormat:@"%@\n%@", kept, name]; };
    bool none = !kept_copy(put(@"c.png", [@"a text and no picture, though it says that it is one" dataUsingEncoding:NSUTF8StringEncoding])) && !kept_copy(put(@"d.png", [png subdataWithRange:NSMakeRange(0, 20)])) && !kept_copy(@"") && !kept_copy(named(@"none.png"));
    expect("what is no picture is not", none && [[g_board stringForType:NSPasteboardTypeString] isEqual:@"mine"]);
    expect("nor is one from elsewhere", !kept_copy(named(@"link.png")) && !kept_copy(named(@"hard.png")) && !kept_copy(named(@"../other.png")) && [[g_board stringForType:NSPasteboardTypeString] isEqual:@"mine"]);
    expect("nothing is left on an empty clipboard", bloodcast_clipboard_empty() == 1 && !g_board.pasteboardItems.count);
    [files removeItemAtPath:own error:nil];
}

int main(int count, char **args) {
    @autoreleasepool {
        if (count > 1) return promise(args[1]);
        g_board = [NSPasteboard pasteboardWithUniqueName];
        class_replaceMethod(object_getClass(NSPasteboard.class), @selector(generalPasteboard), (IMP)made_up, "@@:");

        what_is_kept();
        copy(@"one");
        expect("a text is read", ready(1000) == 1 && [took(bloodcast_clipboard_files) isEqual:@""] && [took(bloodcast_clipboard_text) isEqual:@"one"]);
        expect("a text is handed over once", [took(bloodcast_clipboard_text) isEqual:@"-1"]);
        ready(0);
        copy(@"two");
        expect("another copy is not taken for the one before", [took(bloodcast_clipboard_text) isEqual:@"-1"] && ready(0) == 1 && [took(bloodcast_clipboard_text) isEqual:@"two"]);
        copy(@"secret");
        ready(0);
        g_secret = true;
        expect("what is marked as a secret late is not told", ready(0) == 1 && [took(bloodcast_clipboard_text) isEqual:@"-1"]);
        g_secret = false;

        // How a text looks is kept beside it, and comes back with it.
        NSData *html = [@"<b>four</b>" dataUsingEncoding:NSUTF8StringEncoding], *rtf = [@"{\\rtf1 {\\b four}}" dataUsingEncoding:NSUTF8StringEncoding];
        static uint8_t about[64];
        memset(about, 0, sizeof about);
        int64_t (^style)(uint64_t) = ^(uint64_t most) {
            int64_t n = -2;
            for (int i = 0; i < 200 && n == -2; i++) if ((n = bloodcast_clipboard_style(bloodcast_clipboard_stamp(), most, about, sizeof about)) == -2) usleep(5000);
            return n;
        };
        copy(@"plain");
        expect("a plain text has no look", ready(0) == 1 && style(1000) == 0 && [took(bloodcast_clipboard_text) isEqual:@"plain"]);
        copy(@"four");
        [g_board setData:html forType:NSPasteboardTypeHTML];
        [g_board setData:rtf forType:NSPasteboardTypeRTF];
        expect("one that takes too much is left out", ready(0) == 1 && style(10) == 0);
        expect("the look of a text is kept", style(1000) > 0 && [@((const char *)about) containsString:@"\t"] && g_kept.length == 8 + html.length + rtf.length && [took(bloodcast_clipboard_text) isEqual:@"four"]);
        copy(@"else");
        expect("nothing changes when it is gone", !bloodcast_style_copy(8, (const uint8_t *)"four", 4) && [[g_board stringForType:NSPasteboardTypeString] isEqual:@"else"]);
        expect("the text comes back as it looked", bloodcast_style_copy(7, (const uint8_t *)"four", 4) == 1 && [[g_board stringForType:NSPasteboardTypeString] isEqual:@"four"] && [[g_board dataForType:NSPasteboardTypeHTML] isEqual:html] && [[g_board dataForType:NSPasteboardTypeRTF] isEqual:rtf]);
        g_kept = nil;
        copy([@"" stringByPaddingToLength:5000 withString:@"long " startingAtIndex:0]);
        uint8_t large[5000];
        expect("a text that does not fit tells how long it is", ready(0) == 1 && bloodcast_clipboard_text(bloodcast_clipboard_stamp(), large, 4096) == 5000 && bloodcast_clipboard_text(bloodcast_clipboard_stamp(), large, sizeof large) == 5000);

        // As AppKit reads them on the main thread.
        [g_board clearContents];
        [g_board writeObjects:@[@"five", @"six"]];
        expect("two texts are one with two lines", [[g_board stringForType:NSPasteboardTypeString] isEqual:@"five\nsix"] && ready(0) == 1 && [took(bloodcast_clipboard_text) isEqual:@"five\nsix"]);
        [g_board clearContents];
        [g_board setData:[@"h\u00e9llo" dataUsingEncoding:NSUTF16LittleEndianStringEncoding] forType:@"public.utf16-plain-text"];
        expect("a text of an old app is read", ready(0) == 1 && [took(bloodcast_clipboard_text) isEqual:@"h\u00e9llo"]);
        [g_board clearContents];
        [g_board writeObjects:@[[NSURL fileURLWithPath:@"/etc/hosts"], [NSURL fileURLWithPath:@"/usr/bin"]]];
        expect("files are read", ready(0) == 1 && [took(bloodcast_clipboard_files) isEqual:@"/etc/hosts\n/usr/bin"]);
        NSMutableArray *many = [NSMutableArray array];
        for (int i = 0; i < 2000; i++) [many addObject:[NSURL fileURLWithPath:[NSString stringWithFormat:@"/tmp/a file with quite a long name in a folder, number %d.txt", i]]];
        [g_board clearContents];
        [g_board writeObjects:many];
        static uint8_t paths[200000];
        int64_t whole = ready_late(0) == 1 ? bloodcast_clipboard_files(bloodcast_clipboard_stamp(), paths, 100000) : 0;
        expect("files that do not fit tell how long they are", whole > 100000 && bloodcast_clipboard_files(bloodcast_clipboard_stamp(), paths, sizeof paths) == whole);
        expect("and are all there then", [[bloodcast_text_of(paths, (size_t)whole) componentsSeparatedByString:@"\n"] count] == 2000);

        // What gives no text of its own.
        NSString *(^only)(NSDictionary *) = ^(NSDictionary<NSString *, id> *types) {
            [g_board clearContents];
            for (NSString *type in types) [g_board setData:[types[type] isKindOfClass:NSData.class] ? types[type] : [types[type] dataUsingEncoding:NSUTF8StringEncoding] forType:type];
            return ready(1 << 30) == 1 ? took(bloodcast_clipboard_text) : @"late";
        };
        for (NSArray<NSString *> *page in @[
            @[@"<b>four</b>", @"four"], @[@"<p>One &amp; two</p><p>caf\u00e9<br>x</p>", @"One & two\ncaf\u00e9\nx"], @[@"<ul><li>a</li><li>b</li></ul>", @"a\nb"],
            @[@"<html><head><title>no</title><style>p{}</style></head><body><script>1</script><p>yes</p></body></html>", @"yes"], @[@"<p>open <i>end", @"open end"], @[@"<pre>a  b\n  c</pre>", @"a  b\n  c"], @[@"<table><tr><td>1</td><td>2</td></tr><tr><td>3</td><td>4</td></tr></table>", @"1\t2\n3\t4"], @[@"", @""],
            @[@"2 < 3 &#38; 5<!-- <p>no</p> --> <a title=\"a>b\" href='x'>link</a>&nbsp;&mdash;", @"2 < 3 & 5 link \u2014"], @[@"<SCRIPT>if (a<b) '</p>'</SCRIPT><div>yes", @"yes"], @[@"a<", @"a"], @[@"a<b", @"a"], @[@"</", @""],
            @[[[@"" stringByPaddingToLength:500000 withString:@"<div>" startingAtIndex:0] stringByAppendingString:@"deep"], @"deep"],
        ]) {
            NSString *got = only(@{NSPasteboardTypeHTML: page[0]});
            if (![got isEqual:page[1]]) fprintf(stderr, "%s -> %s\n", page[0].UTF8String, got.UTF8String);
            expect("a page alone gives its words", [got isEqual:page[1]]);
        }
        expect("a link alone gives its address", [only(@{NSPasteboardTypeURL: @"https://example.com/a?b=c"}) isEqual:@"https://example.com/a?b=c"]);
        expect("a text comes before both", [only(@{NSPasteboardTypeURL: @"https://example.com", NSPasteboardTypeHTML: @"<p>page</p>", NSPasteboardTypeString: @"text"}) isEqual:@"text"]);
        NSBitmapImageRep *dot = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:2 pixelsHigh:2 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:8 bitsPerPixel:32];
        NSData *png = [dot representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        expect("a picture from a page stays a picture", [only(@{NSPasteboardTypeURL: @"https://example.com/a.png", NSPasteboardTypePNG: png}) isEqual:@""] && [took(bloodcast_clipboard_picture) containsString:@"\t2\t2\t"]);
        // A photo from a phone has only its own kind, lies on its side, and comes with a file that is soon gone.
        NSBitmapImageRep *wide = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:160 pixelsHigh:80 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:640 bitsPerPixel:32];
        for (NSString *kind in @[@"public.heic", @"public.jpeg"]) {
            NSMutableData *photo = [NSMutableData data];
            CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)photo, (__bridge CFStringRef)kind, 1, NULL);
            CGImageDestinationAddImage(to, wide.CGImage, (__bridge CFDictionaryRef)@{(__bridge id)kCGImagePropertyOrientation: @6});
            CGImageDestinationFinalize(to);
            CFRelease(to);
            expect("a photo stands upright", [only(@{kind: photo}) isEqual:@""] && [took(bloodcast_clipboard_picture) containsString:@"\t80\t160\t"] && [NSBitmapImageRep imageRepWithData:g_kept].pixelsHigh == 160);
            expect("and is not the file beside it", [only(@{kind: photo, NSPasteboardTypeFileURL: @"file:///tmp/photo"}) isEqual:@""] && [took(bloodcast_clipboard_files) isEqual:@""] && [took(bloodcast_clipboard_picture) containsString:@"\t80\t160\t"]);
        }
        expect("what has a PNG of its own stays that", [only(@{@"public.jpeg": [dot representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}], NSPasteboardTypePNG: png}) isEqual:@""] && [took(bloodcast_clipboard_picture) containsString:@"\t2\t2\t"] && [g_kept isEqual:png]);
        g_kept = nil;

        // There is one NSPasteboard for all threads. Used by two at once it crashes, sooner or later.
        for (int i = 0; i < 1500; i++) {
            copy([NSString stringWithFormat:@"%d", i]);
            [g_board setData:html forType:NSPasteboardTypeHTML];
            bloodcast_clipboard_ready(bloodcast_clipboard_stamp(), 1000);
            for (int k = 0; k < 6; k++) [g_board availableTypeFromArray:@[NSPasteboardTypeRTF]], [g_board stringForType:NSPasteboardTypeString];
        }
        expect("reading beside the main thread disturbs nothing", ready(0) == 1 && [took(bloodcast_clipboard_text) isEqual:@"1499"]);

        int w = 2400, h = 1500;
        NSBitmapImageRep *made = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w * 4 bitsPerPixel:32];
        // Noise takes long to pack.
        arc4random_buf(made.bitmapData, (size_t)w * h * 4);
        for (int i = 3; i < w * h * 4; i += 4) made.bitmapData[i] = 255;
        [g_board clearContents];
        [g_board setData:made.TIFFRepresentation forType:NSPasteboardTypeTIFF];
        expect("a picture that nobody wants is not read", ready(0) == 1 && [took(bloodcast_clipboard_picture) isEqual:@""] && !g_kept);
        expect("a picture becomes a PNG beside the main thread", ready_late(1 << 30) == 1 && g_held < g_took / 2 && [took(bloodcast_clipboard_picture) containsString:@"\t2400\t1500\t"] && g_kept.length);

        // The child has the name of the clipboard as its argument, and nothing on it is private.
        NSInteger before = g_board.changeCount;
        extern char **environ;
        posix_spawn(&g_child, args[0], NULL, NULL, (char *[]){args[0], (char *)g_board.name.UTF8String, NULL}, environ);
        for (int i = 0; i < 400 && ![g_board availableTypeFromArray:@[NSPasteboardTypeString]]; i++) usleep(10000);
        expect("another app copies", g_board.changeCount != before);
        expect("one that hangs keeps nobody waiting", ready(0) == 2 && g_held < g_took / 4 && [took(bloodcast_clipboard_text) isEqual:@"-1"]);
        copy(@"three");
        expect("nor does it hold up the next copy", ready(0) == 1 && g_held < patience() && [took(bloodcast_clipboard_text) isEqual:@"three"]);
    }
    puts("clipboard ok");
    end(0);
}
