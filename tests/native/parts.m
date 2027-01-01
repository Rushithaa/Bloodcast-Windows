// Checks the small native files: the pages of System Settings, meanings, facts about the Mac, the switches of the setup, whether
// Command is held, and pictures of our windows. The dictionary, the battery and the windows are made up.
#import "../../native/mac/shared.h"
#import <IOKit/ps/IOPSKeys.h>
#import <CoreServices/CoreServices.h>
#import <QuartzCore/QuartzCore.h>
#include <objc/runtime.h>
#include "stand_ins.inc"

uint64_t bloodcast_places(const uint8_t *pages, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_meaning(const uint8_t *word, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_machine(uint64_t which, uint8_t *out, size_t cap);
uint64_t bloodcast_switch_event(uint8_t *out, size_t cap);
uint64_t bloodcast_holds_command(void);
uint64_t bloodcast_photograph(uint64_t settings, const uint8_t *path, size_t len);

static bool g_right;
bool bloodcast_from_right(void) { return g_right; }
uint64_t bloodcast_less_motion(void) { return 1; }
void bloodcast_liquid_push(NSWindow *w, float by) { (void)w, (void)by; }

@interface MadeUpWindow : NSWindow
@property(nonatomic) NSInteger number;
@property(nonatomic) NSArray *over;
@property(nonatomic) BOOL shows, key;
@end
@implementation MadeUpWindow
- (NSInteger)windowNumber { return self.number; }
- (NSArray *)childWindows { return self.over; }
- (BOOL)isVisible { return self.shows; }
- (BOOL)isKeyWindow { return self.key; }
@end
NSWindow *bloodcast_settings_window(void) { return nil; }

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
static uint8_t g_out[40000];
#define BYTES(text) (const uint8_t *)(text), strlen(text)

// Asks again until it is there, as Blood does.
static NSString *told(uint64_t (*ask)(const uint8_t *, size_t, uint8_t *, size_t), const char *what, size_t cap) {
    NSDate *late = [NSDate dateWithTimeIntervalSinceNow:5];
    uint64_t n;
    while ((n = ask(BYTES(what), g_out, cap)) == UINT64_MAX && late.timeIntervalSinceNow > 0) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
    return n > cap ? [NSString stringWithFormat:@"%llu bytes", n] : bloodcast_text_of(g_out, n);
}

static id languages(id self, SEL name) { (void)self, (void)name; return @[@"de-CH", @"en"]; }
static void check_places(void) {
    NSString *home = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"parts-%d", getpid()]];
    void (^put)(NSString *, NSDictionary *) = ^(NSString *at, NSDictionary *all) {
        NSString *path = [home stringByAppendingPathComponent:at];
        [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
        [[NSPropertyListSerialization dataWithPropertyList:all format:NSPropertyListXMLFormat_v1_0 options:0 error:nil] writeToFile:path atomically:YES];
    };
    put(@"A.appex/Contents/Resources/en.lproj/A.searchTerms", @{@"Clock": @{@"localizableStrings": @[@{@"title": @"Clock"}]}});
    put(@"A.appex/Contents/Resources/de.lproj/A.searchTerms", @{@"Clock": @{@"localizableStrings": @[@{@"title": @"Uhr\tund\nZeit", @"index": @"Stunde, Minute"}, @{@"index": @"no name"}, @"no dictionary", @{@"title": @5}]}});
    put(@"A.appex/Contents/Resources/de.lproj/other.strings", @{@"Other": @{@"localizableStrings": @[@{@"title": @"Other"}]}});
    put(@"B.appex/Contents/Resources/de.lproj/B.searchTerms", @{@"Odd": @"text", @"Odder": @{@"localizableStrings": @"text"}});
    const char *pages = [NSString stringWithFormat:@"%@/B.appex\n/no/such.appex\n%@/A.appex", home, home].UTF8String;
    expect("too little room for the settings tells how much there is", [told(bloodcast_places, pages, 10) isEqualToString:@"36 bytes"]);
    expect("each setting is on a line, in the user's language", [told(bloodcast_places, pages, sizeof g_out) isEqualToString:@"2\tClock\tUhr und Zeit\tStunde, Minute\n"]);
    [NSFileManager.defaultManager removeItemAtPath:home error:nil];
}

static _Atomic int g_looked_up;
CFStringRef DCSCopyTextDefinition(DCSDictionaryRef dictionary, CFStringRef text, CFRange range) {
    (void)dictionary, (void)range;
    g_looked_up++;
    usleep(20000);
    NSString *word = (__bridge NSString *)text;
    if ([word isEqualToString:@"long"]) return CFBridgingRetain([@"abc" stringByAppendingString:[@"" stringByPaddingToLength:12000 withString:@"👍" startingAtIndex:0]]);
    return [word isEqualToString:@"xyzzy"] ? NULL : CFBridgingRetain([@"about " stringByAppendingString:word]);
}
static void check_meanings(void) {
    expect("a meaning comes later", bloodcast_meaning(BYTES("one"), g_out, sizeof g_out) == UINT64_MAX);
    expect("the next word waits for it, and gets its own", [told(bloodcast_meaning, "two", sizeof g_out) isEqualToString:@"about two"] && g_looked_up == 2);
    expect("the same word is not looked up again", [told(bloodcast_meaning, "two", sizeof g_out) isEqualToString:@"about two"] && g_looked_up == 2);
    expect("a word that no dictionary has is told as such", bloodcast_meaning(BYTES(""), g_out, sizeof g_out) == 0 && !told(bloodcast_meaning, "xyzzy", sizeof g_out).length);
    NSString *cut = told(bloodcast_meaning, "long", 32768);
    expect("a long one ends after a whole letter", cut.length == 7999 && [cut hasSuffix:@"👍"]);
}

static NSDictionary *g_battery;
CFTypeRef IOPSCopyPowerSourcesInfo(void) { return CFBridgingRetain(@"info"); }
CFArrayRef IOPSCopyPowerSourcesList(CFTypeRef info) { (void)info; return CFBridgingRetain(g_battery ? @[@{@kIOPSTypeKey: @kIOPSUPSType}, g_battery] : @[]); }
CFDictionaryRef IOPSGetPowerSourceDescription(CFTypeRef info, CFTypeRef one) { (void)info; return one; }
static NSString *fact(uint64_t which) { return bloodcast_text_of(g_out, bloodcast_machine(which, g_out, sizeof g_out)); }
static bool looks(uint64_t which, NSString *like) { return [fact(which) rangeOfString:like options:NSRegularExpressionSearch].length > 0; }
static void check_machine(void) {
    expect("a Mac without a battery tells none", !fact(1).length);
    NSDictionary *is = @{@kIOPSTypeKey: @kIOPSInternalBatteryType, @kIOPSCurrentCapacityKey: @40, @kIOPSMaxCapacityKey: @80, @kIOPSPowerSourceStateKey: @kIOPSACPowerValue, @kIOPSIsChargingKey: @YES, @kIOPSTimeToFullChargeKey: @30, @kIOPSTimeToEmptyKey: @90};
    NSMutableDictionary *now = [is mutableCopy];
    g_battery = now;
    bool all = [fact(1) isEqualToString:@"50\tcharging\t30"];
    now[@kIOPSIsChargingKey] = @NO;
    all &= [fact(1) isEqualToString:@"50\tmains\t90"];
    now[@kIOPSIsChargedKey] = @YES;
    all &= [fact(1) isEqualToString:@"50\tfull\t90"];
    now[@kIOPSPowerSourceStateKey] = @kIOPSBatteryPowerValue, now[@kIOPSTimeToEmptyKey] = nil;
    all &= [fact(1) isEqualToString:@"50\tbattery\t-1"];
    now[@kIOPSMaxCapacityKey] = @0;
    expect("the battery says how full it is, what it does and for how long", all && !fact(1).length);
    expect("the address is one, or there is none", !fact(0).length || looks(0, @"^[0-9a-f.:]+\\t(Wi-Fi|Ethernet|VPN|)$"));
    NSArray<NSString *> *room = [fact(2) componentsSeparatedByString:@"\t"], *memory = [fact(3) componentsSeparatedByString:@"\t"];
    expect("no more is free than there is", room.count == 2 && room[0].longLongValue > 0 && room[0].longLongValue < room[1].longLongValue);
    expect("nor is more memory used", memory.count == 2 && memory[0].longLongValue > 1 << 28 && memory[0].longLongValue < memory[1].longLongValue && memory[1].longLongValue == (long long)NSProcessInfo.processInfo.physicalMemory);
    expect("it started, and has a system, a chip and a name", fact(4).longLongValue > 0 && looks(5, @"^macOS \\d+\\.\\d+(\\.\\d+)? \\(\\w+\\)\\t.+$") && looks(6, @"^.+\\t.*$"));
}

static NSSwitch *switch_of(NSString *key) {
    for (NSSwitch *s in bloodcast_switches_view().subviews) if ([s.identifier isEqualToString:key]) return s;
    return nil;
}
static uint64_t lay(const char *lines, const float *rects, size_t count) {
    const uint64_t moved = bloodcast_switches(BYTES(lines), rects, count);
    if (moved) [CATransaction commit];
    return moved;
}
static NSString *flipped(void) { return bloodcast_text_of(g_out, bloodcast_switch_event(g_out, sizeof g_out)); }
static void check_switches(void) {
    const float rects[] = {20, 100, 300, 40, 1, 20, 150, 300, 40, 0.5};
    expect("without switches nothing is laid", !lay("", NULL, 0) && !bloodcast_switches_view());
    expect("two are laid, each at the end of its room", lay("a\t1\nb\t0", rects, 10) == 1 && switch_of(@"a").state && !switch_of(@"b").state && fabs(NSMaxX(switch_of(@"a").frame) - 320) < 0.01 && fabs(NSMidY(switch_of(@"b").frame) - 170) < 0.01);
    expect("what did not change does not move", !lay("a\t1\nb\t0", rects, 10));
    const NSRect a = switch_of(@"a").frame;
    NSView *view = bloodcast_switches_view(), *root = view.superview;
    NSPoint (^at)(CGFloat, CGFloat) = ^(CGFloat x, CGFloat y) { return [view convertPoint:NSMakePoint(x, y) toView:root]; };
    expect("a click on one is for it, and beside it for what is below", [[view hitTest:at(NSMidX(a), NSMidY(a))] isDescendantOf:switch_of(@"a")] && ![view hitTest:at(100, 120)]);
    for (NSString *key in @[@"b", @"a"]) { NSSwitch *s = switch_of(key); s.state = !s.state; [s sendAction:s.action to:s.target]; }
    lay("a\t1\nb\t0", rects, 10);
    expect("one that was clicked stays so until that is told", !switch_of(@"a").state && switch_of(@"b").state);
    expect("the clicks are told in their order, once", [flipped() isEqualToString:@"b\t1"] && [flipped() isEqualToString:@"a\t0"] && !flipped().length);
    lay("a\t1", rects, 5);
    expect("then it is as Bloodcast says, and one that is not named goes", switch_of(@"a").state && !switch_of(@"b"));
    g_right = true;
    lay("a\t1", rects, 5);
    expect("from right to left it is at the other end", fabs(NSMinX(switch_of(@"a").frame) - (root.bounds.size.width - 320)) < 0.01);
    lay("", NULL, 0);
    expect("all of them go", !bloodcast_switches_view() && !root.subviews.count);
}

static NSEventModifierFlags g_held;
static NSEventModifierFlags held(id self, SEL name) { (void)self, (void)name; return g_held; }
static void check_held(MadeUpWindow *w) {
    class_replaceMethod(object_getClass(NSEvent.class), @selector(modifierFlags), (IMP)held, "Q@:");
    g_held = NSEventModifierFlagCommand | NSEventModifierFlagCapsLock;
    expect("Command counts only in the search", !bloodcast_holds_command());
    w.key = YES;
    expect("and there with Caps Lock too", bloodcast_holds_command());
    g_held |= NSEventModifierFlagShift;
    expect("but not with another key", !bloodcast_holds_command());
}

// macOS makes the picture of these windows, the topmost first.
static NSMutableArray<NSNumber *> *g_taken;
static bool g_refuses;
__attribute__((used, visibility("default"))) CGImageRef made_up_picture(CGRect r, CFArrayRef all, uint32_t how) __asm__("_CGWindowListCreateImageFromArray");
CGImageRef made_up_picture(CGRect r, CFArrayRef all, uint32_t how) {
    (void)r, (void)how;
    for (CFIndex i = 0; i < CFArrayGetCount(all); i++) [g_taken addObject:@((NSInteger)CFArrayGetValueAtIndex(all, i))];
    if (g_refuses) return NULL;
    return CGImageRetain([NSImage imageWithSystemSymbolName:@"circle" accessibilityDescription:nil] ? [[NSImage imageWithSystemSymbolName:@"circle" accessibilityDescription:nil] CGImageForProposedRect:NULL context:nil hints:nil] : NULL);
}
static void check_pictures(MadeUpWindow *w) {
    MadeUpWindow *low = [MadeUpWindow new], *high = [MadeUpWindow new];
    low.releasedWhenClosed = high.releasedWhenClosed = NO;
    w.number = 1, low.number = 2, high.number = 3, w.over = @[low, high];
    g_taken = [NSMutableArray array];
    NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"parts-%d.png", getpid()]];
    const char *to = path.fileSystemRepresentation;
    expect("a window that is not there has no picture", !bloodcast_photograph(0, BYTES(to)) && !bloodcast_photograph(1, BYTES(to)) && !g_taken.count);
    w.shows = YES;
    g_refuses = true;
    expect("nor one that macOS refuses", !bloodcast_photograph(0, BYTES(to)) && ![NSFileManager.defaultManager fileExistsAtPath:path]);
    g_refuses = false;
    [g_taken removeAllObjects];
    expect("one that is there has, with what lies on it", bloodcast_photograph(0, BYTES(to)) && [g_taken isEqualToArray:@[@3, @2, @1]] && [[NSImage alloc] initWithContentsOfFile:path]);
    expect("nor is there one in a folder that is gone", !bloodcast_photograph(0, BYTES("/no/such/folder/a.png")));
    [NSFileManager.defaultManager removeItemAtPath:path error:nil];
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        hide_windows();
        class_replaceMethod(object_getClass(NSLocale.class), @selector(preferredLanguages), (IMP)languages, "@@:");
        MadeUpWindow *w = [[MadeUpWindow alloc] initWithContentRect:NSMakeRect(0, 0, 600, 400) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
        w.releasedWhenClosed = NO;
        g_palette = w;
        check_places();
        check_meanings();
        check_machine();
        check_switches();
        check_held(w);
        check_pictures(w);
    }
    return failed != 0;
}
