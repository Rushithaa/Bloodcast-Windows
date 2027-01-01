// Checks what another app gets when something is dragged out of the search. Uses a pasteboard of its own and shows nothing.
#import "../../native/mac/shared.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static int g_failed, g_woken;
void bloodcast_wake_loop(void) { g_woken++; }
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding]; }
NSEvent *bloodcast_last_press(void) { return nil; }
NSData *bloodcast_picture(uint64_t name) { (void)name; return nil; }
NSWindow *bloodcast_palette_window(void) { return nil; }
NSView *bloodcast_metal_in(NSView *root) { return root; }
void bloodcast_file_icon(NSString *path, CGFloat pt, CGFloat scale, void (^done)(NSImage *)) { (void)path, (void)pt, (void)scale; done(nil); }
bool bloodcast_from_right(void) { return false; }
uint64_t bloodcast_more_contrast(void) { return 0; }
const char *bloodcast_language(uint32_t *turn) { if (turn) *turn = 0; return "en"; }
NSArray<id<NSPasteboardWriting>> *bloodcast_drag_writers(uint64_t kind, NSString *what, NSString *name, NSData *picture);
uint64_t bloodcast_drag_out(uint64_t kind, uint64_t picture, const uint8_t *what, size_t what_len, const uint8_t *name, size_t name_len, const float *box, size_t count);
uint64_t bloodcast_drag_end(void);
NSDragOperation bloodcast_drag_may(bool app);
static void check(BOOL ok, NSString *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String); g_failed += !ok; }

static NSPasteboard *put(NSArray *writers) {
    NSPasteboard *pb = [NSPasteboard pasteboardWithUniqueName];
    [pb clearContents];
    [pb writeObjects:writers];
    return pb;
}

int main(void) {
    @autoreleasepool {
        NSArray *paths = @[@"/tmp/a b.txt", @"/tmp/Grüße 🩸.pdf", @"/tmp/folder"];
        NSPasteboard *pb = put(bloodcast_drag_writers(1, [paths componentsJoinedByString:@"\n"], @"", nil));
        NSArray<NSURL *> *back = [pb readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
        // A path may spell its ü in two parts.
        check([[[back valueForKey:@"path"] componentsJoinedByString:@"\n"].precomposedStringWithCanonicalMapping isEqual:[paths componentsJoinedByString:@"\n"].precomposedStringWithCanonicalMapping], @"files arrive as files, in their order and with their names");
        [pb releaseGlobally];

        pb = put(bloodcast_drag_writers(4, @"https://example.com/a?b=c", @"", nil));
        check([[NSURL URLFromPasteboard:pb].absoluteString isEqual:@"https://example.com/a?b=c"] && [[pb stringForType:NSPasteboardTypeString] isEqual:@"https://example.com/a?b=c"], @"a link arrives as a link and as text");
        [pb releaseGlobally];

        pb = put(bloodcast_drag_writers(3, @"  two\nlines 🩸 ", @"", nil));
        check([[pb stringForType:NSPasteboardTypeString] isEqual:@"  two\nlines 🩸 "] && ![pb.types containsObject:NSPasteboardTypeURL], @"a text arrives as it is");
        [pb releaseGlobally];

        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:4 pixelsHigh:3 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        NSFilePromiseProvider *promise = (NSFilePromiseProvider *)bloodcast_drag_writers(5, @"", @"Image 4/3: a", png).firstObject;
        pb = put(@[promise]);
        check([[pb dataForType:NSPasteboardTypePNG] isEqual:png], @"a picture arrives as a picture");
        check([pb canReadObjectForClasses:@[NSFilePromiseReceiver.class] options:nil], @"and as a file for those who want one");
        [pb releaseGlobally];
        id<NSFilePromiseProviderDelegate> source = promise.delegate;
        NSString *called = [source filePromiseProvider:promise fileNameForType:UTTypePNG.identifier];
        check([called isEqual:@"Image 4-3- a.png"], @"whose name has nothing that a disk refuses");
        NSURL *to = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString]];
        __block NSError *wrong = nil;
        [source filePromiseProvider:promise writePromiseToURL:to completionHandler:^(NSError *e) { wrong = e; }];
        check(!wrong && [[NSData dataWithContentsOfURL:to] isEqual:png] && !bloodcast_drag_busy(), @"and that has all of the picture");
        [NSFileManager.defaultManager removeItemAtURL:to error:nil];

        id<NSDraggingSource> drag = (id)source;
        // The Trash takes what may be deleted, and also what is `Generic`.
        NSDragOperation never = NSDragOperationMove | NSDragOperationDelete | NSDragOperationGeneric, file = bloodcast_drag_may(false), app = bloodcast_drag_may(true);
        check((file & NSDragOperationCopy) && (file & NSDragOperationLink) && !(file & never) && app == NSDragOperationLink, @"nothing is ever moved or deleted, and an app not copied");
        [drag draggingSession:(NSDraggingSession *)[NSObject new] endedAtPoint:NSZeroPoint operation:NSDragOperationNone];
        check(bloodcast_drag_end() == 2 && bloodcast_drag_end() == 0 && g_woken == 1, @"a drag that nobody took is told once");
        [drag draggingSession:(NSDraggingSession *)[NSObject new] endedAtPoint:NSZeroPoint operation:NSDragOperationCopy];
        check(bloodcast_drag_end() == 1, @"and so is one that somebody did");
        [drag draggingSession:(NSDraggingSession *)[NSObject new] endedAtPoint:NSZeroPoint operation:NSDragOperationDelete];
        check(bloodcast_drag_end() == 2, @"the Trash has not taken anything");
        float box[6] = {0};
        check(bloodcast_drag_out(3, 0, (const uint8_t *)"a", 1, (const uint8_t *)"a", 1, box, 6) == 0 && !bloodcast_drag_busy(), @"without a press nothing is dragged");
        return g_failed;
    }
}
