// Reading what was copied. An app may only promise what it copies, and hand it over when somebody reads it. When it hangs, whoever
// reads waits until it goes on, without end. And a large picture takes a second to become a PNG. So this never happens on the main
// thread, which can still ask the clipboard everything else meanwhile. There is only one NSPasteboard for all threads, and it
// crashes when two of them use it at once. So what is read here is read with a PasteboardRef of its own.
#import "shared.h"
#include <CommonCrypto/CommonDigest.h>
#include <stdatomic.h>

// After this long, in seconds, somebody who waits for a copy is told that it does not come.
static const CFTimeInterval kLongest = 1;
// A larger picture would take gigabytes of memory on its way to a PNG.
static const NSUInteger kLargest = 400000000;
// Nor is a longer page read for its words.
static const NSUInteger kLongestPage = 4000000;

// What is on the clipboard under one stamp. It belongs to the thread that reads it until it is `done`.
@interface BloodcastCopied : NSObject {
@public
    int64_t stamp;
    NSInteger count;
    uint64_t most;
    CFAbsoluteTime since;
    NSString *files, *text, *about;
    NSData *picture;
    uint64_t name;
    // How the text looks, or nil. Known when it is `styled`.
    NSData *style;
    _Atomic bool done, styled;
}
@end
@implementation BloodcastCopied
@end

// The last one that was asked for. Only the main thread has it.
static BloodcastCopied *g_copied;

// Whether files are copied. Finder has their names as a text too. An app may add a file to a picture, but then there is no
// text, and the file is soon gone.
static bool has(PasteboardRef pb, NSString *type) {
    ItemCount n = 0;
    PasteboardGetItemCount(pb, &n);
    for (CFIndex i = 1; i <= (CFIndex)n; i++) {
        PasteboardItemID item;
        PasteboardFlavorFlags flags;
        if (!PasteboardGetItemIdentifier(pb, i, &item) && !PasteboardGetItemFlavorFlags(pb, item, (__bridge CFStringRef)type, &flags)) return true;
    }
    return false;
}
// What each item on it has of this type.
static NSArray<NSData *> *all_of(PasteboardRef pb, NSString *type) {
    NSMutableArray *all = [NSMutableArray array];
    ItemCount n = 0;
    PasteboardGetItemCount(pb, &n);
    for (CFIndex i = 1; i <= (CFIndex)n; i++) {
        PasteboardItemID item;
        CFDataRef d = NULL;
        if (!PasteboardGetItemIdentifier(pb, i, &item) && !PasteboardCopyItemFlavorData(pb, item, (__bridge CFStringRef)type, &d) && d) [all addObject:CFBridgingRelease(d)];
    }
    return all;
}
// A photo copied on a phone is only a JPEG or a HEIC. What macOS makes of it for those who want a PNG lies on its side.
static NSString *photo_kind(PasteboardRef pb) {
    PasteboardItemID item;
    PasteboardFlavorFlags flags;
    if (PasteboardGetItemIdentifier(pb, 1, &item)) return nil;
    for (NSString *kind in @[NSPasteboardTypePNG, NSPasteboardTypeTIFF, @"public.heic", @"public.jpeg"]) {
        if (PasteboardGetItemFlavorFlags(pb, item, (__bridge CFStringRef)kind, &flags) || flags & kPasteboardFlavorSystemTranslated) continue;
        return [@[NSPasteboardTypePNG, NSPasteboardTypeTIFF] containsObject:kind] ? nil : kind;
    }
    return nil;
}
static bool has_files(PasteboardRef pb) {
    return has(pb, NSPasteboardTypeFileURL) && (has(pb, NSPasteboardTypeString) || !(has(pb, NSPasteboardTypePNG) || has(pb, NSPasteboardTypeTIFF)));
}

// Several items with a text each are one text with their lines, as AppKit has it.
static NSString *text_on(PasteboardRef pb) {
    NSMutableArray<NSString *> *texts = [NSMutableArray array];
    for (NSData *d in all_of(pb, NSPasteboardTypeString)) { NSString *t = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding]; if (t) [texts addObject:t]; }
    // Some old apps have only this one.
    if (!texts.count) for (NSData *d in all_of(pb, @"public.utf16-plain-text")) { NSString *t = [[NSString alloc] initWithBytes:d.bytes length:d.length encoding:NSUTF16LittleEndianStringEncoding]; if (t) [texts addObject:t]; }
    return texts.count ? [texts componentsJoinedByString:@"\n"] : nil;
}

// Ends a line or a cell of a table, without the spaces before it.
static void end_with(NSString *what, NSMutableString *all) {
    while ([all hasSuffix:@" "] || ([all hasSuffix:@"\t"] && ![what isEqualToString:@"\t"])) [all deleteCharactersInRange:NSMakeRange(all.length - 1, 1)];
    [all appendString:what];
}

// Adds what stands between two tags. Spaces and lines count as they are only when `exact`.
static void add_words(NSString *text, NSMutableString *all, bool exact) {
    if (!exact) text = [text stringByReplacingOccurrencesOfString:@"[ \\t\\r\\n]+" withString:@" " options:NSRegularExpressionSearch range:NSMakeRange(0, text.length)];
    if (!exact && (!all.length || [all hasSuffix:@"\n"] || [all hasSuffix:@" "] || [all hasSuffix:@"\t"]) && [text hasPrefix:@" "]) text = [text substringFromIndex:1];
    if (![text containsString:@"&"]) { [all appendString:text]; return; }
    NSDictionary *named = @{@"nbsp": @" ", @"ndash": @"–", @"mdash": @"—", @"hellip": @"…", @"lsquo": @"‘", @"rsquo": @"’", @"ldquo": @"“", @"rdquo": @"”", @"copy": @"©", @"euro": @"€"};
    [all appendString:CFBridgingRelease(CFXMLCreateStringByUnescapingEntities(NULL, (__bridge CFStringRef)text, (__bridge CFDictionaryRef)named))];
}

// The words of a page, with a new line where one begins there. NSXMLDocument crashes when tags lie some thousand deep in each other.
static NSString *words_of(NSString *page) {
    NSMutableString *all = [NSMutableString string];
    NSUInteger n = page.length, at = 0;
    int exact = 0;
    while (at < n) {
        NSUInteger open = MIN([page rangeOfString:@"<" options:NSLiteralSearch range:NSMakeRange(at, n - at)].location, n);
        if (open > at) add_words([page substringWithRange:NSMakeRange(at, open - at)], all, exact > 0);
        NSUInteger end = open + 1, name = end;
        if (end >= n) break;
        if (n - open > 3 && [[page substringWithRange:NSMakeRange(open, 4)] isEqualToString:@"<!--"]) {
            NSRange close = [page rangeOfString:@"-->" options:NSLiteralSearch range:NSMakeRange(open + 4, n - open - 4)];
            at = close.length ? NSMaxRange(close) : n;
            continue;
        }
        unichar first = [page characterAtIndex:end], quote = 0;
        if (!strchr("/!?", first < 128 ? first : 'x') && !(first < 128 && isalpha(first))) { [all appendString:@"<"]; at = end; continue; }
        for (; end < n; end++) {
            unichar c = [page characterAtIndex:end];
            if (quote ? c == quote : c == '"' || c == '\'') quote = quote ? 0 : c;
            else if (!quote && c == '>') break;
        }
        at = MIN(end + 1, n);
        bool closes = first == '/';
        if (closes) name++;
        for (end = name; end < at && [page characterAtIndex:end] < 128 && isalnum([page characterAtIndex:end]); end++) {}
        NSString *tag = [page substringWithRange:NSMakeRange(name, end - name)].lowercaseString;
        if (!closes && [@[@"head", @"style", @"script"] containsObject:tag]) {
            NSRange close = [page rangeOfString:[@"</" stringByAppendingString:tag] options:NSCaseInsensitiveSearch range:NSMakeRange(at, n - at)];
            at = close.length ? close.location : n;
        }
        bool block = [@[@"p", @"div", @"li", @"tr", @"pre", @"blockquote", @"table", @"ul", @"ol", @"h1", @"h2", @"h3", @"h4", @"h5", @"h6"] containsObject:tag];
        if ((block && all.length && ![all hasSuffix:@"\n"]) || [tag isEqualToString:@"br"]) end_with(@"\n", all);
        if ([tag isEqualToString:@"pre"]) exact = MAX(exact + (closes ? -1 : 1), 0);
        if (closes && ([tag isEqualToString:@"td"] || [tag isEqualToString:@"th"])) end_with(@"\t", all);
    }
    return all;
}

// What an app copied that gives no text: the address of a link, or else the words of its HTML.
static NSString *words_on(PasteboardRef pb) {
    NSMutableArray<NSString *> *links = [NSMutableArray array];
    for (NSData *d in all_of(pb, NSPasteboardTypeURL)) { NSString *t = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding]; if (t.length) [links addObject:t]; }
    if (links.count) return [links componentsJoinedByString:@"\n"];
    NSData *html = all_of(pb, NSPasteboardTypeHTML).firstObject;
    NSString *page = html.length && html.length < kLongestPage ? [[NSString alloc] initWithData:html encoding:NSUTF8StringEncoding] : nil;
    return page ? [words_of(page) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] : nil;
}

static NSString *files_on(PasteboardRef pb) {
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (NSData *d in all_of(pb, NSPasteboardTypeFileURL)) {
        NSString *path = [NSURL URLWithDataRepresentation:d relativeToURL:nil].filePathURL.path;
        if (path.length && ![path containsString:@"\n"]) [paths addObject:path];
    }
    return [paths componentsJoinedByString:@"\n"];
}

uint64_t bloodcast_picture_name(NSData *d) {
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(d.bytes, (CC_LONG)d.length, hash);
    uint64_t name;
    memcpy(&name, hash, sizeof name);
    // Blood counts with a sign when it reads numbers.
    name &= INT64_MAX;
    return name ?: 1;
}

// A photo as a PNG, upright.
static NSData *upright(NSData *photo) {
    CGImageSourceRef s = photo.length ? CGImageSourceCreateWithData((__bridge CFDataRef)photo, NULL) : NULL;
    if (!s) return nil;
    CGImageRef picture = CGImageSourceCreateThumbnailAtIndex(s, 0, (__bridge CFDictionaryRef)@{(__bridge id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (__bridge id)kCGImageSourceCreateThumbnailWithTransform: @YES});
    NSData *png = picture ? [[[NSBitmapImageRep alloc] initWithCGImage:picture] representationUsingType:NSBitmapImageFileTypePNG properties:@{}] : nil;
    if (picture) CGImageRelease(picture);
    CFRelease(s);
    return png;
}

static void read_picture(BloodcastCopied *c, PasteboardRef pb) {
    NSString *photo = photo_kind(pb);
    NSData *d = photo ? upright(all_of(pb, photo).firstObject) : nil;
    if (!d) d = all_of(pb, NSPasteboardTypePNG).firstObject;
    if (!d) {
        NSData *tiff = all_of(pb, NSPasteboardTypeTIFF).firstObject;
        if (tiff && tiff.length < kLargest) d = [[NSBitmapImageRep imageRepWithData:tiff] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    }
    if (!d.length || d.length > c->most) return;
    CGImageSourceRef s = CGImageSourceCreateWithData((__bridge CFDataRef)d, NULL);
    NSDictionary *p = s ? CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(s, 0, NULL)) : nil;
    if (s) CFRelease(s);
    double w = [p[(__bridge id)kCGImagePropertyPixelWidth] doubleValue], h = [p[(__bridge id)kCGImagePropertyPixelHeight] doubleValue];
    if (w < 1 || h < 1) return;
    c->picture = d;
    c->name = bloodcast_picture_name(d);
    c->about = [NSString stringWithFormat:@"%llu\t%.0f\t%.0f\t%lu", c->name, w, h, (unsigned long)d.length];
}

// How a text looks: eight bytes with the length of its HTML, that, and then its RTF. A long text is only a text.
static NSData *style_of(PasteboardRef pb, NSString *text) {
    if (!text.length || text.length > 100000) return nil;
    NSData *html = all_of(pb, NSPasteboardTypeHTML).firstObject, *rtf = all_of(pb, NSPasteboardTypeRTF).firstObject;
    if (!html.length && !rtf.length) return nil;
    uint64_t size = html.length;
    NSMutableData *all = [NSMutableData dataWithBytes:&size length:sizeof size];
    if (html) [all appendData:html];
    if (rtf) [all appendData:rtf];
    return all;
}

// Reads the clipboard in the background, for a `stamp` just returned by `bloodcast_clipboard_stamp`: files, else a text, else a
// picture of at most `most` bytes. Returns 1 once the three calls below can tell, 0 until then, or 2 when that takes long.
uint64_t bloodcast_clipboard_ready(int64_t stamp, uint64_t most) {
    // A secret is not read at all.
    if (stamp <= 0) return 1;
    BloodcastCopied *c = g_copied;
    if (c && c->stamp == stamp && c->most >= most) return c->done ? 1 : CFAbsoluteTimeGetCurrent() - c->since > kLongest ? 2 : 0;
    c = g_copied = [BloodcastCopied new];
    c->stamp = stamp;
    c->most = most;
    c->since = CFAbsoluteTimeGetCurrent();
    c->count = NSPasteboard.generalPasteboard.changeCount;
    NSString *name = NSPasteboard.generalPasteboard.name;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        PasteboardRef pb = NULL;
        @autoreleasepool {
            if (PasteboardCreate((__bridge CFStringRef)name, &pb) || !pb) pb = NULL;
            else {
                PasteboardSynchronize(pb);
                if (has_files(pb)) c->files = files_on(pb);
                else if (!(c->text = text_on(pb)).length) {
                    // A picture from a page brings its address along.
                    if (!has(pb, NSPasteboardTypePNG) && !has(pb, NSPasteboardTypeTIFF)) c->text = words_on(pb);
                    else if (c->most) read_picture(c, pb);
                }
            }
        }
        c->done = true;
        __weak BloodcastCopied *read = c;
        dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); });
        // An app may take its time for this one, and only the history waits for it.
        @autoreleasepool { c->style = pb && c->text.length ? style_of(pb, c->text) : nil; }
        if (pb) CFRelease(pb);
        c->styled = true;
        dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_wake_loop(); });
        // What nobody came for must not stay in memory.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ if (read && g_copied == read) g_copied = nil; });
    });
    return 0;
}

// What was read for `stamp`, or nil when that is not what is on the clipboard now: it changed or was marked while it was read.
static BloodcastCopied *copied(int64_t stamp) {
    BloodcastCopied *c = g_copied;
    if (c && c->stamp == stamp && c->done && bloodcast_clipboard_stamp() == stamp && !bloodcast_lent_stamp() && NSPasteboard.generalPasteboard.changeCount == c->count) return c;
    // One that is still being read may come yet.
    if (!c || c->done) g_copied = nil;
    return nil;
}

// Hands over one of them, once. When it does not fit it only tells how long it is.
static int64_t handed(NSString *text, uint8_t *out, size_t cap) {
    if (!text.length) return 0;
    size_t size = [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (size > cap) return (int64_t)size;
    g_copied = nil;
    return (int64_t)bloodcast_put_text(text, out, cap);
}

// Writes the path of each copied file on a line. Returns the length, which is all when it does not fit, 0 when there are none, or -1
// when it isn't there for this `stamp`, as with the next two.
int64_t bloodcast_clipboard_files(int64_t stamp, uint8_t *out, size_t cap) {
    @autoreleasepool {
        BloodcastCopied *c = copied(stamp);
        return c ? handed(c->files, out, cap) : -1;
    }
}

// Writes the copied text. Returns its byte count, or 0 when there is none. When it does not fit that is all.
int64_t bloodcast_clipboard_text(int64_t stamp, uint8_t *out, size_t cap) {
    @autoreleasepool {
        BloodcastCopied *c = copied(stamp);
        return c ? handed(c->text, out, cap) : -1;
    }
}

// Keeps how the copied text looks, beside the pictures, when that takes at most `most` bytes. Writes its number and its bytes, or
// returns -2 while it is still being read.
int64_t bloodcast_clipboard_style(int64_t stamp, uint64_t most, uint8_t *out, size_t cap) {
    @autoreleasepool {
        BloodcastCopied *c = copied(stamp);
        if (!c) return -1;
        // It is a plain text for one who waited long enough.
        if (!c->styled) return CFAbsoluteTimeGetCurrent() - c->since > kLongest ? 0 : -2;
        if (!c->style || c->style.length > most) return 0;
        uint64_t name = bloodcast_picture_name(c->style);
        bloodcast_keep_picture(name, c->style);
        return (int64_t)bloodcast_put_text([NSString stringWithFormat:@"%llu\t%lu", name, (unsigned long)c->style.length], out, cap);
    }
}

// Puts a text back on the clipboard with how it looked. Returns 0, with nothing changed, when that is gone.
uint64_t bloodcast_style_copy(uint64_t style, const uint8_t *text, size_t len) {
    @autoreleasepool {
        NSData *all = bloodcast_picture(style);
        NSString *words = bloodcast_text_of(text, len);
        uint64_t size;
        if (all.length < sizeof size || !words) return 0;
        memcpy(&size, all.bytes, sizeof size);
        if (size > all.length - sizeof size) return 0;
        NSData *html = [all subdataWithRange:NSMakeRange(sizeof size, size)], *rtf = [all subdataWithRange:NSMakeRange(sizeof size + size, all.length - sizeof size - size)];
        NSPasteboard *pb = NSPasteboard.generalPasteboard;
        [pb clearContents];
        if (html.length) [pb setData:html forType:NSPasteboardTypeHTML];
        if (rtf.length) [pb setData:rtf forType:NSPasteboardTypeRTF];
        return [pb setString:words forType:NSPasteboardTypeString];
    }
}

// Keeps the copied picture. Writes its number, width, height and bytes.
int64_t bloodcast_clipboard_picture(int64_t stamp, uint8_t *out, size_t cap) {
    @autoreleasepool {
        BloodcastCopied *c = copied(stamp);
        if (!c) return -1;
        if (c->picture) bloodcast_keep_picture(c->name, c->picture);
        return handed(c->about, out, cap);
    }
}
