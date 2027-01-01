// Dragging a result out of the search, into another app, a folder or the Dock. What is dragged is copied or linked, never
// moved: nothing else is offered, so the Trash refuses it too.
#import "shared.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <errno.h>
#include <stdatomic.h>
#include <sys/stat.h>

// As in loads.blood.
enum { LOAD_FILES = 1, LOAD_APP, LOAD_TEXT, LOAD_LINK, LOAD_PICTURE };

static const CGFloat kIcon = 28, kPad = 8, kWords = 240, kPicture = 128;
// More icons than these are never seen in a pile.
static const NSUInteger kPile = 10;

// Something is dragged now, and how the last drag ended: 1 somebody took it, 2 nobody did, 0 once that was asked for.
static bool g_out;
static uint64_t g_end;
static bool g_app, g_picture;
// Copied pictures that are being written where they were dropped, and until when the other app may still ask for one.
static atomic_int g_writing;
static _Atomic double g_owed;
// Which of all drags on this Mac was ours, to take back what it left for every app to read.
static NSInteger g_ours;

// What was found out about the files since the press. Only for the last press.
static uint64_t g_turn;
static bool g_missing;
static NSImage *g_small;

@interface BloodcastDrag : NSObject <NSDraggingSource, NSFilePromiseProviderDelegate>
@end

// A copied picture is on no disk. It becomes a file where it is dropped, and apps that want no file get the picture itself.
@interface BloodcastPromise : NSFilePromiseProvider
@property(nonatomic) NSString *name;
@end

@implementation BloodcastPromise
- (NSArray<NSPasteboardType> *)writableTypesForPasteboard:(NSPasteboard *)pb {
    return [[super writableTypesForPasteboard:pb] arrayByAddingObject:NSPasteboardTypePNG];
}
- (NSPasteboardWritingOptions)writingOptionsForType:(NSPasteboardType)type pasteboard:(NSPasteboard *)pb {
    // At once: promised beside a file it arrives empty. 8 MB take a millisecond.
    return [type isEqualToString:NSPasteboardTypePNG] ? 0 : [super writingOptionsForType:type pasteboard:pb];
}
- (id)pasteboardPropertyListForType:(NSPasteboardType)type {
    return [type isEqualToString:NSPasteboardTypePNG] ? self.userInfo : [super pasteboardPropertyListForType:type];
}
@end

// What may be done with it. An app stays where it is: the desktop makes a link to it, and not a copy of many gigabytes. With
// `Generic` the Trash would take one, and do nothing.
NSDragOperation bloodcast_drag_may(bool app) { return app ? NSDragOperationLink : NSDragOperationCopy | NSDragOperationLink; }

static bool writes(void) { return atomic_load(&g_writing) > 0 || CFAbsoluteTimeGetCurrent() < atomic_load(&g_owed); }

static void take_back(NSInteger which) {
    if (!which || which != g_ours) return;
    if (writes()) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ take_back(which); }); return; }
    NSPasteboard *pb = [NSPasteboard pasteboardWithName:NSPasteboardNameDrag];
    if (pb.changeCount == which) [pb clearContents];
    g_ours = 0;
}

@implementation BloodcastDrag
- (NSDragOperation)draggingSession:(NSDraggingSession *)s sourceOperationMaskForDraggingContext:(NSDraggingContext)c {
    return bloodcast_drag_may(g_app);
}
- (void)draggingSession:(NSDraggingSession *)s endedAtPoint:(NSPoint)p operation:(NSDragOperation)did {
    bool took = did & ~NSDragOperationDelete;
    g_out = false;
    g_end = took ? 1 : 2;
    if (took && g_picture) atomic_store(&g_owed, CFAbsoluteTimeGetCurrent() + 3);
    // Letters and Esc belonged to the drag.
    [NSApp discardEventsMatchingMask:NSEventMaskKeyDown beforeEvent:nil];
    NSInteger which = g_ours;
    // Whoever took it may read it a little longer. A copy that the history forgets is not to stay there.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, took ? 60 * NSEC_PER_SEC : 0), dispatch_get_main_queue(), ^{ take_back(which); });
    bloodcast_wake_loop();
}
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)p fileNameForType:(NSString *)type {
    NSString *name = [[((BloodcastPromise *)p).name stringByReplacingOccurrencesOfString:@"/" withString:@"-"] stringByReplacingOccurrencesOfString:@":" withString:@"-"];
    return [name stringByAppendingPathExtension:@"png"];
}
- (NSOperationQueue *)operationQueueForFilePromiseProvider:(NSFilePromiseProvider *)p {
    static NSOperationQueue *q;
    if (!q) { q = [NSOperationQueue new]; q.maxConcurrentOperationCount = 1; }
    return q;
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)p writePromiseToURL:(NSURL *)to completionHandler:(void (^)(NSError *))done {
    atomic_fetch_add(&g_writing, 1);
    NSError *wrong;
    BOOL ok = [(NSData *)p.userInfo writeToURL:to options:NSDataWritingAtomic error:&wrong];
    done(ok ? nil : wrong);
    atomic_store(&g_owed, 0);
    atomic_fetch_sub(&g_writing, 1);
}
@end

bool bloodcast_drag_busy(void) { return g_out || writes(); }

// Before Bloodcast quits: waits until a copied picture that was dropped is a file, for nobody else has it. Not for ever.
void bloodcast_drag_finish(void) {
    double until = CFAbsoluteTimeGetCurrent() + 10;
    while (writes() && CFAbsoluteTimeGetCurrent() < until) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
}

static NSArray<NSString *> *lines_of(const uint8_t *text, size_t len) { return [bloodcast_text_of(text, len) componentsSeparatedByString:@"\n"]; }

static NSImage *small_picture(CGImageSourceRef from) {
    if (!from) return nil;
    NSDictionary *how = @{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (id)kCGImageSourceCreateThumbnailWithTransform: @YES, (id)kCGImageSourceThumbnailMaxPixelSize: @(2 * kPicture)};
    CGImageRef i = CGImageSourceCreateThumbnailAtIndex(from, 0, (__bridge CFDictionaryRef)how);
    CFRelease(from);
    if (!i) return nil;
    NSImage *image = [[NSImage alloc] initWithCGImage:i size:NSZeroSize];
    CGImageRelease(i);
    return image;
}

// Files were pressed and may be dragged. Looks in the background whether they are there still, and with `pictured` makes a
// small picture of the one: a disk may be slow, and a drag waits for nothing. Without files it is about the copied `picture`.
void bloodcast_drag_near(const uint8_t *paths, size_t len, uint64_t picture, uint64_t pictured) {
    uint64_t turn = ++g_turn;
    g_missing = false;
    g_small = nil;
    if (!len) {
        NSData *png = bloodcast_picture(picture);
        if (png) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            NSImage *small = small_picture(CGImageSourceCreateWithData((__bridge CFDataRef)png, NULL));
            dispatch_async(dispatch_get_main_queue(), ^{ if (turn == g_turn) g_small = small; });
        });
        return;
    }
    NSArray<NSString *> *all = lines_of(paths, len);
    CGFloat scale = bloodcast_palette_window().backingScaleFactor ?: 2;
    for (NSUInteger i = 0; i < MIN(all.count, kPile); i++) bloodcast_file_icon(all[i], kIcon, scale, ^(NSImage *made) { (void)made; });
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            bool missing = false;
            struct stat is;
            // Without permission, or when the disk does not answer, nobody knows. Then the drag goes on.
            for (NSString *path in all) if (lstat(path.fileSystemRepresentation, &is) && (errno == ENOENT || errno == ENOTDIR)) { missing = true; break; }
            dispatch_async(dispatch_get_main_queue(), ^{ if (turn == g_turn) g_missing = missing; });
            if (!pictured || missing) return;
            NSImage *small = small_picture(CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:all[0] isDirectory:NO], NULL));
            dispatch_async(dispatch_get_main_queue(), ^{ if (turn == g_turn) g_small = small; });
        }
    });
}

// The icon if it was made since the press, or else that of its kind, which needs no disk.
static NSImage *icon_of(NSString *path, CGFloat scale) {
    __block NSImage *is = nil;
    __block bool late = false;
    bloodcast_file_icon(path, kIcon, scale, ^(NSImage *made) { if (!late) is = made; });
    late = true;
    if (is) return is;
    UTType *kind = path.pathExtension.length ? [UTType typeWithFilenameExtension:path.pathExtension] : UTTypeFolder;
    return [NSWorkspace.sharedWorkspace iconForContentType:kind ?: UTTypeData];
}

static NSImage *drawn(NSSize size, void (^draw)(NSRect)) {
    NSAppearance *look = NSApp.effectiveAppearance;
    return [NSImage imageWithSize:size flipped:YES drawingHandler:^BOOL(NSRect r) {
        [look performAsCurrentDrawingAppearance:^{ draw(r); }];
        return YES;
    }];
}

// A row that was lifted off the list: the icon if there is one, and what it is called.
static NSImage *card(NSImage *icon, NSString *name, bool path) {
    bool right = bloodcast_from_right(), solid = bloodcast_more_contrast();
    NSMutableParagraphStyle *lines = [NSMutableParagraphStyle new];
    lines.lineBreakMode = icon ? (path ? NSLineBreakByTruncatingMiddle : NSLineBreakByTruncatingTail) : NSLineBreakByWordWrapping;
    lines.alignment = right ? NSTextAlignmentRight : NSTextAlignmentLeft;
    NSDictionary *how = @{NSFontAttributeName: bloodcast_font(13, TYPE_TITLE), NSForegroundColorAttributeName: NSColor.labelColor, NSParagraphStyleAttributeName: lines};
    NSAttributedString *words = [[NSAttributedString alloc] initWithString:name attributes:how];
    NSStringDrawingOptions as = NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine;
    CGFloat line = ceil([words boundingRectWithSize:NSMakeSize(CGFLOAT_MAX, 100) options:0].size.height);
    NSSize text = [words boundingRectWithSize:NSMakeSize(kWords, icon ? line : 3 * line) options:as].size;
    text = NSMakeSize(MIN(ceil(text.width), kWords), MIN(ceil(text.height), icon ? line : 3 * line));
    CGFloat lead = icon ? kPad + kIcon + kPad : 12;
    NSSize size = NSMakeSize(lead + text.width + 12, MAX(kIcon + 10, text.height + 16));
    return drawn(size, ^(NSRect r) {
        NSBezierPath *edge = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, 0.5, 0.5) xRadius:12 yRadius:12];
        [[NSColor.windowBackgroundColor colorWithAlphaComponent:solid ? 1 : 0.94] setFill];
        [edge fill];
        [(solid ? NSColor.labelColor : NSColor.separatorColor) setStroke];
        [edge stroke];
        CGFloat x = right ? size.width - kPad - kIcon : kPad;
        [icon drawInRect:NSMakeRect(x, (size.height - kIcon) / 2, kIcon, kIcon) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
        [words drawWithRect:NSMakeRect(right ? 12 : lead, (size.height - text.height) / 2, text.width, text.height) options:as];
    });
}

static NSImage *rounded(NSImage *picture) {
    NSSize is = picture.size;
    CGFloat by = MIN(1, kPicture / MAX(MAX(is.width, is.height), 1));
    NSSize size = NSMakeSize(MAX(round(is.width * by), 8), MAX(round(is.height * by), 8));
    return drawn(size, ^(NSRect r) {
        NSBezierPath *edge = [NSBezierPath bezierPathWithRoundedRect:r xRadius:6 yRadius:6];
        [NSGraphicsContext saveGraphicsState];
        [edge addClip];
        [picture drawInRect:r fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
        [NSGraphicsContext restoreGraphicsState];
        [NSColor.separatorColor setStroke];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, 0.5, 0.5) xRadius:5.5 yRadius:5.5] stroke];
    });
}

// The source of every drag. macOS keeps only a weak hold on it.
static BloodcastDrag *the_source(void) {
    static BloodcastDrag *source;
    if (!source) source = [BloodcastDrag new];
    return source;
}

// What goes to the other app, for each thing that is dragged. Not static: tests/native/drag.m puts it on a pasteboard of its own.
NSArray<id<NSPasteboardWriting>> *bloodcast_drag_writers(uint64_t kind, NSString *what, NSString *name, NSData *picture) {
    if (kind == LOAD_PICTURE) {
        BloodcastPromise *p = [[BloodcastPromise alloc] initWithFileType:UTTypePNG.identifier delegate:the_source()];
        p.name = name;
        p.userInfo = picture;
        return @[p];
    }
    if (kind <= LOAD_APP) {
        NSMutableArray *all = [NSMutableArray array];
        // Said to be no folder, or macOS would look on the disk.
        for (NSString *path in [what componentsSeparatedByString:@"\n"]) if (path.length) [all addObject:[NSURL fileURLWithPath:path isDirectory:NO]];
        return all;
    }
    NSPasteboardItem *one = [NSPasteboardItem new];
    if (kind == LOAD_LINK) [one setString:what forType:NSPasteboardTypeURL];
    [one setString:what forType:NSPasteboardTypeString];
    return @[one];
}

// Drags what was pressed last. `box` has where its icon or its picture is in the search, as x, y, width and height, all 0 when
// it is not there any more, and then where it was pressed. Returns 0 when the button is up already, 1 once the drag began, and
// 2 when what it is of is gone. macOS follows the pointer from the next time that the loop waits for events.
uint64_t bloodcast_drag_out(uint64_t kind, uint64_t picture, const uint8_t *what_, size_t what_len, const uint8_t *name_, size_t name_len, const float *box, size_t count) {
    @autoreleasepool {
        NSEvent *press = bloodcast_last_press();
        NSView *root = press.window.contentView, *metal = bloodcast_metal_in(root);
        if (!metal || count < 6 || g_out || !(NSEvent.pressedMouseButtons & 1)) return 0;
        NSString *what = bloodcast_text_of(what_, what_len), *name = bloodcast_text_of(name_, name_len);
        NSData *png = kind == LOAD_PICTURE ? bloodcast_picture(picture) : nil;
        if (kind == LOAD_PICTURE ? !png : kind <= LOAD_APP && g_missing) return 2;
        NSArray<id<NSPasteboardWriting>> *writers = bloodcast_drag_writers(kind, what, name, png);
        if (!writers.count) return 2;
        CGFloat scale = press.window.backingScaleFactor;
        NSRect at = NSMakeRect(box[0], box[1], box[2], box[3]);
        NSPoint p = NSMakePoint(box[4], box[5]);
        NSImage *small = png || kind <= LOAD_APP ? g_small : nil;
        NSArray<NSString *> *paths = kind <= LOAD_APP ? [what componentsSeparatedByString:@"\n"] : nil;
        NSImage *image = small ? rounded(small) : paths ? card(icon_of(paths[0], scale), name, true) : card(nil, name, false);
        NSSize size = image.size;
        NSRect r;
        if (small && at.size.width > 0) {
            // Smaller than it was, around the pointer.
            CGFloat fx = MIN(MAX((p.x - at.origin.x) / at.size.width, 0), 1), fy = MIN(MAX((p.y - at.origin.y) / MAX(at.size.height, 1), 0), 1);
            r = NSMakeRect(p.x - fx * size.width, p.y - fy * size.height, size.width, size.height);
        } else if (paths && at.size.width > 0 && at.size.width <= kIcon + 4) {
            // Its icon lies over that of the row.
            r = NSMakeRect(NSMidX(at) - kIcon / 2 - kPad, NSMidY(at) - size.height / 2, size.width, size.height);
        } else {
            r = NSMakeRect(p.x - 16, p.y - size.height / 2, size.width, size.height);
        }
        if (!small) {
            // The row may have been pressed far from its icon, and the card stays under the pointer.
            r.origin.x = MAX(MIN(r.origin.x, p.x - 16), p.x - size.width + 16);
            r.origin.y = MAX(MIN(r.origin.y, p.y - 6), p.y - size.height + 6);
        }
        // Blood counts from the side where reading starts.
        if (bloodcast_from_right()) r.origin.x = metal.bounds.size.width - NSMaxX(r);
        r = [metal convertRect:r toView:root];
        NSMutableArray<NSDraggingItem *> *items = [NSMutableArray array];
        for (NSUInteger i = 0; i < writers.count; i++) {
            NSDraggingItem *one = [[NSDraggingItem alloc] initWithPasteboardWriter:writers[i]];
            if (i == 0) [one setDraggingFrame:r contents:image];
            else [one setDraggingFrame:NSMakeRect(NSMinX(r) + kPad, NSMidY(r) - kIcon / 2, kIcon, kIcon) contents:i < kPile && i < paths.count ? icon_of(paths[i], scale) : nil];
            [items addObject:one];
        }
        // Let go meanwhile: a drag without a button held would never end.
        if (!bloodcast_last_press() || !(NSEvent.pressedMouseButtons & 1)) return 0;
        g_end = 0;
        g_app = kind == LOAD_APP;
        g_picture = png != nil;
        g_out = true;
        NSDraggingSession *s = [root beginDraggingSessionWithItems:items event:press source:the_source()];
        if (!s) { g_out = false; return 0; }
        if (items.count > 1) s.draggingFormation = NSDraggingFormationPile;
        g_ours = s.draggingPasteboard.changeCount;
        return 1;
    }
}

// How the drag ended, once: 1 somebody took it, 2 nobody did. 0 while it is under way.
uint64_t bloodcast_drag_end(void) {
    uint64_t end = g_end;
    g_end = 0;
    return end;
}
