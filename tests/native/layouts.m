// Checks native/mac/input_source.inc with keyboard layouts that are made up, so that the ones of this Mac stay as they are.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

static NSArray<NSString *> *g_there;
static NSString *g_now, *g_latin = @"us", *g_layout;
static NSMutableDictionary *g_kept;
static BOOL g_key = YES;
static int g_switches, g_failed;

@interface Kept : NSObject
@end
@implementation Kept
+ (instancetype)standardUserDefaults { static Kept *one; return one ?: (one = [Kept new]); }
- (NSArray *)stringArrayForKey:(NSString *)key { return g_kept[key]; }
- (void)setObject:(id)value forKey:(NSString *)key { g_kept[key] = value; }
- (void)removeObjectForKey:(NSString *)key { [g_kept removeObjectForKey:key]; }
@end

@interface Front : NSObject
@property(readonly) BOOL isKeyWindow, active;
@end
@implementation Front
- (BOOL)isKeyWindow { return g_key; }
- (BOOL)active { return g_key; }
@end
static Front *g_front;

static CFTypeRef named(NSString *name) { return CFBridgingRetain([name mutableCopy]); }
static OSStatus pick(CFTypeRef source) { g_switches++; g_now = [(__bridge NSString *)source copy]; return noErr; }

// A layout of macOS has its real keys.
static void *property(CFTypeRef source, CFStringRef key) {
    if (key != kTISPropertyUnicodeKeyLayoutData) return (__bridge void *)(__bridge NSString *)source;
    NSDictionary *which = @{(__bridge id)kTISPropertyInputSourceID: (__bridge id)source};
    static NSArray *all;
    all = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)which, true));
    return all.count ? TISGetInputSourceProperty((__bridge TISInputSourceRef)all[0], key) : NULL;
}

#define NSUserDefaults Kept
#undef NSApp
#define NSApp g_front
#define bloodcast_palette_window() g_front
#define TISCreateInputSourceList(filter, all) CFBridgingRetain([g_there copy])
#define TISGetInputSourceProperty(source, key) property(source, key)
#define TISCopyCurrentKeyboardInputSource() named(g_now)
#define TISCopyCurrentASCIICapableKeyboardInputSource() named(g_latin)
#define TISCopyCurrentASCIICapableKeyboardLayoutInputSource() named(g_latin)
#define TISCopyCurrentKeyboardLayoutInputSource() named(g_layout)
#define TISSelectInputSource(source) pick(source)
static void bloodcast_wake_loop(void) {}
static NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding]; }
static uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) { (void)out, (void)cap; return text.length; }
#include "../../native/mac/input_source.inc"

static void begin(NSString *now) {
    g_there = @[@"us", @"ua", @"pinyin"];
    g_now = now;
    g_kept = [NSMutableDictionary new];
    g_switches = 0;
    g_key = YES;
    previous_source = nil;
    requested_source = selected_source = nil;
}
static void open_with(const char *layout) {
    bloodcast_prepare_input((const uint8_t *)layout, strlen(layout));
    bloodcast_focus_input();
}
// A new start has nothing but what was kept.
static void crash_since(double ago) {
    previous_source = nil;
    requested_source = selected_source = nil;
    NSArray *left = g_kept[LEFT_SOURCE];
    if (left) g_kept[LEFT_SOURCE] = @[left[0], left[1], [NSString stringWithFormat:@"%.0f", [left[2] doubleValue] - ago]];
}
static void check(BOOL ok, const char *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    g_failed += !ok;
}

int main(void) {
    @autoreleasepool {
        g_front = [Front new];
        begin(@"ua"); open_with("latin");
        check([g_now isEqual:@"us"] && g_kept.count == 1, "an opening switches to Latin");
        bloodcast_restore_input();
        check([g_now isEqual:@"ua"] && !g_kept.count, "closing gives the layout back, and leaves nothing behind");
        begin(@"ua"); open_with("pinyin"); bloodcast_restore_input();
        check([g_now isEqual:@"ua"] && g_switches == 2, "a layout that was chosen by name comes and goes too");
        begin(@"ua"); open_with("gone"); bloodcast_restore_input();
        check([g_now isEqual:@"ua"] && !g_switches && !g_kept.count, "a layout that is not there any more switches nothing");
        begin(@"us"); open_with("latin"); bloodcast_restore_input();
        check(!g_switches && !g_kept.count, "nothing is switched when it is the one in use");
        begin(@"ua"); open_with("latin"); g_now = @"pinyin"; bloodcast_restore_input();
        check([g_now isEqual:@"pinyin"] && !g_kept.count, "a layout that the user changed to stays");
        begin(@"ua"); g_key = NO; open_with("latin");
        check(!g_switches, "nothing is switched before the search has the keyboard");
        g_key = YES; bloodcast_focus_input();
        check([g_now isEqual:@"us"], "it is once it has");
        begin(@"us"); bloodcast_prepare_input((const uint8_t *)"latin", 5); g_now = @"ua"; bloodcast_focus_input();
        check([g_now isEqual:@"us"] && !g_kept.count, "back to the layout from before leaves nothing to restore after a crash");
        bloodcast_restore_input();
        check([g_now isEqual:@"us"] && !g_kept.count, "nor after closing");
        begin(@"ua"); open_with("latin"); crash_since(60); bloodcast_recover_input();
        check([g_now isEqual:@"ua"] && !g_kept.count, "a start after a crash gives the layout back");
        begin(@"ua"); open_with("latin"); crash_since(7200); bloodcast_recover_input();
        check([g_now isEqual:@"us"] && !g_kept.count, "one much later leaves the layout alone");
        begin(@"ua"); open_with("latin"); crash_since(-7200); bloodcast_recover_input();
        check([g_now isEqual:@"us"] && !g_kept.count, "and so does one with the clock set back");
        begin(@"ua"); open_with("latin"); crash_since(60); g_now = @"pinyin"; bloodcast_recover_input();
        check([g_now isEqual:@"pinyin"] && !g_kept.count, "a layout that was changed since the crash stays");
        begin(@"us"); g_kept[LEFT_SOURCE] = @[@"us", @"ua"]; bloodcast_recover_input();
        check([g_now isEqual:@"us"] && !g_kept.count, "what an older version kept has no time, and is dropped");
        bloodcast_restore_input();
        check(!g_switches, "a closing without an opening does nothing");
        begin(@"us");
        check(!bloodcast_keys_moved() && !bloodcast_keys_moved(), "the letters lie where they lay at the start");
        source_changed(NULL, NULL, NULL, NULL, NULL);
        check(!bloodcast_keys_moved(), "another source with the same letters moves no shortcut");
        g_latin = @"german";
        source_changed(NULL, NULL, NULL, NULL, NULL);
        check(bloodcast_keys_moved() && !bloodcast_keys_moved(), "another layout does, once");
        begin(@"ua"); open_with("us"); g_latin = @"us";
        source_changed(NULL, NULL, NULL, NULL, NULL);
        check(!bloodcast_keys_moved(), "the one that is only there for the search does not");
        g_latin = @"german"; bloodcast_restore_input();
        check(!bloodcast_keys_moved(), "nor does its end");

        g_latin = @"com.apple.keylayout.Dvorak"; g_layout = @"com.apple.keylayout.Russian";
        check(bloodcast_pressed_with_cmd('v', 99) == kVK_ANSI_V && bloodcast_pressed_with_cmd('c', 99) == kVK_ANSI_C, "Cmd+V is where the Russian layout has it, also beside Dvorak");
        check(bloodcast_key_code('v', 1, 99) == kVK_ANSI_Period, "a shortcut stays where Dvorak has it");
        g_layout = g_latin;
        check(bloodcast_pressed_with_cmd('v', 99) == kVK_ANSI_Period, "Cmd+V is where Dvorak has it");
        g_layout = @"com.apple.keylayout.DVORAK-QWERTYCMD";
        check(bloodcast_pressed_with_cmd('v', 99) == kVK_ANSI_V, "or where it is while Cmd is held");
        g_layout = @"gone";
        check(bloodcast_pressed_with_cmd('v', 99) == kVK_ANSI_Period, "a source without keys of its own has those of the Latin one");
        for (NSArray *one in @[@[@"DVORAK-QWERTYCMD", @(kVK_ANSI_V), @"v"], @[@"DVORAK-QWERTYCMD", @(kVK_ANSI_K), @"k"], @[@"Dvorak", @(kVK_ANSI_V), @"k"], @[@"Russian", @(kVK_ANSI_K), @"k"],
                               @[@"Hebrew", @(kVK_ANSI_Comma), @","], @[@"Hebrew", @(kVK_ANSI_Quote), @"'"], @[@"Devanagari", @(kVK_ANSI_Z), @"z"], @[@"German", @(kVK_ANSI_Y), @"z"], @[@"French", @(kVK_ANSI_Q), @"a"]]) {
            g_layout = [@"com.apple.keylayout." stringByAppendingString:one[0]];
            uint64_t typed = bloodcast_typed_with_cmd([one[1] unsignedIntValue]);
            check(typed == [one[2] characterAtIndex:0], [NSString stringWithFormat:@"Cmd+%@ in %@ is what macOS takes it for", one[2], one[0]].UTF8String);
        }
        g_layout = @"gone";
        check(!bloodcast_typed_with_cmd(kVK_ANSI_V), "a source without keys of its own says nothing");
        g_latin = @"gone";
        check(bloodcast_pressed_with_cmd('v', 99) == 99, "and without any the usual key is pressed");
    }
    return g_failed != 0;
}
