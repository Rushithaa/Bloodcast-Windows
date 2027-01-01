// Draws every page of Settings with the guides over it, for scripts/guides.sh. It shows no window. It takes the folder of the
// languages, the code of one, the pages in the words that settings.blood has for them, and a folder for the pictures.
#include "../../native/mac/settings_mac.m"
uint64_t bloodcast_less_motion(void) { return 1; }
uint64_t bloodcast_more_contrast(void) { return 0; }
#import <objc/runtime.h>
static void bloodcast_words_changed(void);
#include "../../native/words.inc"
#include "../../native/mac/direction.inc"
#include "stand_ins.inc"
// Only its box counts here.
CGPathRef bloodcast_rim(NSRect bar, float radius, const float *drop, const float *wide, int bubbles, CGFloat all_w) { (void)drop, (void)wide, (void)bubbles, (void)all_w; return CGPathCreateWithRoundedRect(bar, radius, radius, NULL); }
void bloodcast_guide_view(NSView *v, NSString *path);

static void speak(NSString *folder, NSString *code) {
    NSString *(^read)(NSString *) = ^(NSString *name) { return [NSString stringWithContentsOfFile:[folder stringByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:nil]; };
    NSMutableString *words = [NSMutableString string];
    NSArray *texts = [read(@"texts") componentsSeparatedByString:@"\n"], *said = [read(code) componentsSeparatedByString:@"\n"];
    for (NSUInteger i = 0; i + 1 < said.count && i < texts.count; i++) {
        NSArray *key = [texts[i] componentsSeparatedByString:@"\t"];
        if (key.count == 2 && [said[i + 1] length]) [words appendFormat:@"%@\t%@\n", key[1], said[i + 1]];
    }
    NSData *all = [words dataUsingEncoding:NSUTF8StringEncoding];
    bloodcast_words(all.bytes, all.length, [@[@"ar", @"he", @"fa", @"ur"] containsObject:code], (const uint8_t *)code.UTF8String, strlen(code.UTF8String));
}

static int g_fit;
static void fit_check(NSView *v, NSString *page, NSString *code) {
    if (v.hidden || v.alphaValue <= 0.01) return;
    if ([v isKindOfClass:NSTextField.class]) {
        NSTextField *t = (NSTextField *)v;
        if (!t.isEditable && t.stringValue.length && t.bounds.size.width > 0) {
            if (t.lineBreakMode == NSLineBreakByWordWrapping) {
                CGFloat need = [t.cell cellSizeForBounds:NSMakeRect(0, 0, t.bounds.size.width, 10000)].height;
                if (need > t.bounds.size.height + 1.0) { g_fit++; NSLog(@"[fit] %@ %@ cut tall: \"%@\" %.1f of %.1f", code, page, t.stringValue, need, t.bounds.size.height); }
            } else {
                CGFloat need = ceil([t sizeThatFits:NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX)].width);
                if (need > t.bounds.size.width + 1.0) { g_fit++; NSLog(@"[fit] %@ %@ cut wide: \"%@\" %.1f of %.1f", code, page, t.stringValue, need, t.bounds.size.width); }
            }
        }
    } else if ([v isKindOfClass:NSButton.class]) {
        NSButton *b = (NSButton *)v;
        NSString *title = b.attributedTitle.length ? b.attributedTitle.string : b.title;
        if (title.length && !b.isBordered && b.bounds.size.width > 0) {
            CGFloat need = ceil([b.attributedTitle size].width);
            if (need > b.bounds.size.width + 1.0) { g_fit++; NSLog(@"[fit] %@ %@ button cut: \"%@\" %.1f of %.1f", code, page, title, need, b.bounds.size.width); }
        }
    } else if ([v isKindOfClass:NSPopUpButton.class]) {
        NSPopUpButton *p = (NSPopUpButton *)v;
        NSString *title = p.titleOfSelectedItem ?: @"";
        if (title.length && p.bounds.size.width > 0) {
            NSTextField *cell = [NSTextField labelWithString:title];
            cell.font = p.font;
            CGFloat need = ceil(cell.intrinsicContentSize.width);
            if (need > p.bounds.size.width - 18.0) { g_fit++; NSLog(@"[fit] %@ %@ popup cut: \"%@\" %.1f of %.1f", code, page, title, need, p.bounds.size.width); }
        }
    }
    for (NSView *c in v.subviews) fit_check(c, page, code);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 5) return 2;
        [NSApplication sharedApplication];
        hide_windows();
        NSApp.appearance = [NSAppearance appearanceNamed:[@(argv[2]) isEqual:@"light"] ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
        speak(@(argv[1]), @(argv[2]));
        g_settings = [BloodcastSettings new];
        [g_settings build];
        NSString *from = @(argv[3]);
        for (NSString *name in [[NSFileManager.defaultManager contentsOfDirectoryAtPath:from error:nil] sortedArrayUsingSelector:@selector(compare:)]) {
            NSData *text = [NSData dataWithContentsOfFile:[from stringByAppendingPathComponent:name]];
            bloodcast_form_show(text.bytes, text.length);
            // Pictures of apps and what is laid out later come in with the next turns.
            for (int i = 0; i < 4; i++) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            NSView *all = g_settings.window.contentView;
            [all layoutSubtreeIfNeeded];
            NSBitmapImageRep *i = [all bitmapImageRepForCachingDisplayInRect:all.bounds];
            [all cacheDisplayInRect:all.bounds toBitmapImageRep:i];
            NSString *path = [@(argv[4]) stringByAppendingPathComponent:[NSString stringWithFormat:@"settings-%@.png", name]];
            [[i representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
            fit_check(all, name, @(argv[2]));
            bloodcast_guide_view(all, path);
        }
    }
    return g_fit != 0;
}
