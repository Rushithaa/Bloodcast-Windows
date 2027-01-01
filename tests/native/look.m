// Checks that Bloodcast follows the look that the user chose. What is on or chosen has their color, and Bloodcast's red for
// those who chose none. `run.sh` puts it in an app with the colors of Bloodcast, and starts it with the color that a user has:
// look [-AppleAccentColor N] RRGGBB OWN.
#import "../../native/mac/shared.h"
#import <QuartzCore/QuartzCore.h>

static int g_failed, g_woken, g_shaded, g_more;
void bloodcast_sync_shade(void) { g_shaded++; }
void bloodcast_wake_loop(void) { g_woken++; }
uint64_t bloodcast_less_motion(void) { return 1; }
uint64_t bloodcast_more_contrast(void) { return g_more; }
uint64_t bloodcast_desktop_colors(void);
static void check(BOOL ok, NSString *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String); g_failed += !ok; }

@interface Front : NSWindow
@property(nonatomic) BOOL behind;
@end
// As if it was the window in front: in one behind, macOS takes the color out.
@implementation Front
- (BOOL)isKeyWindow { return !self.behind; }
- (BOOL)isMainWindow { return !self.behind; }
- (BOOL)hasKeyAppearance { return !self.behind; }
- (BOOL)_hasActiveAppearance { return !self.behind; }
- (BOOL)_hasKeyAppearance { return !self.behind; }
- (BOOL)_hasActiveControls { return !self.behind; }
@end

static BOOL is(CGColorRef c, unsigned rgb) {
    NSColor *n = c ? [[NSColor colorWithCGColor:c] colorUsingColorSpace:NSColorSpace.sRGBColorSpace] : nil;
    return n && fabs(n.redComponent * 255 - (rgb >> 16)) < 2 && fabs(n.greenComponent * 255 - (rgb >> 8 & 255)) < 2 && fabs(n.blueComponent * 255 - (rgb & 255)) < 2;
}
static BOOL has(CALayer *over, unsigned rgb) {
    for (CALayer *l in over.sublayers) if (is(l.backgroundColor, rgb) || has(l, rgb)) return YES;
    return NO;
}
static NSArray *face(BloodcastTile *t) {
    [t layoutSubtreeIfNeeded];
    t.needsDisplay = YES;
    [t displayIfNeeded];
    return ((CAGradientLayer *)t.layer.sublayers.firstObject).colors;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        const unsigned want = (unsigned)strtoul(argv[argc - 2], NULL, 16);
        const BOOL own = argv[argc - 1][0] == '1';
        [NSApplication sharedApplication].activationPolicy = NSApplicationActivationPolicyAccessory;
        // In the dark, whatever this Mac is set to: macOS has another yellow in the light.
        NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        NSString *who = own ? @"without a color of the user" : [NSString stringWithFormat:@"with the user's %06X", want];
        [NSApp.appearance performAsCurrentDrawingAppearance:^{
            check(is(NSColor.controlAccentColor.CGColor, want), [who stringByAppendingString:@", the controls of macOS have the right one"]);
        }];
        check(bloodcast_desktop_colors() == (own ? 0 : want), [who stringByAppendingString:@", what Bloodcast draws gets it too"]);
        Front *w = [[Front alloc] initWithContentRect:NSMakeRect(50, 50, 200, 100) styleMask:0 backing:NSBackingStoreBuffered defer:NO];
        w.alphaValue = 0;
        w.ignoresMouseEvents = YES;
        w.contentView.wantsLayer = YES;
        w.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        NSSwitch *s = [NSSwitch new];
        s.frame = NSMakeRect(20, 20, 60, 30);
        s.state = NSControlStateValueOn;
        BloodcastTile *t = [BloodcastTile with:@"folder.fill" side:22 corner:6];
        [w.contentView addSubview:s];
        [w.contentView addSubview:t];
        [w orderBack:nil];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
        // Before macOS 26 a switch is a picture.
        if (@available(macOS 26.0, *)) check(has(s.layer, want), [who stringByAppendingString:@", a switch has it"]);
        check(!is((__bridge CGColorRef)face(t)[0], want), @"a page that is not shown has a clear tile");
        t.chosen = YES;
        check(is((__bridge CGColorRef)face(t)[0], want), @"the page that is shown has it on its tile");
        NSColor *ink = [((NSImageView *)t.subviews.firstObject).contentTintColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        check((ink.redComponent < 0.5) == (want == 0xFFC600), @"its sign can be read on that");
        w.behind = YES;
        check(!is((__bridge CGColorRef)face(t)[0], want), @"but not in a window behind another one");
        g_woken = 0;
        [NSNotificationCenter.defaultCenter postNotificationName:NSSystemColorsDidChangeNotification object:nil];
        check(g_woken == 1 && bloodcast_desktop_colors() == (own ? 0 : want), @"a change is looked at right away");

        __block int told = 0;
        [NSNotificationCenter.defaultCenter addObserverForName:BloodcastLookChanged object:nil queue:nil usingBlock:^(NSNotification *n) { (void)n; told++; }];
        void (^glass)(id) = ^(id amount) {
            // Only for the app of this check, which is gone afterwards.
            if (amount) [NSUserDefaults.standardUserDefaults setObject:amount forKey:@"NSGlassTintAmount"];
            else [NSUserDefaults.standardUserDefaults removeObjectForKey:@"NSGlassTintAmount"];
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        };
        const bool less = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
        (void)bloodcast_solid();
        g_woken = 0;
        glass(@0.25);
        check(less || bloodcast_solid() == 0.25f, @"glass is as clear as the user has it");
        check(told == 1 && g_shaded == 1 && g_woken == 1, @"and changes while it is shown");
        glass(@7);
        check(bloodcast_solid() == 1, @"it can't be more than solid");
        glass(@[@"odd"]);
        check(less || bloodcast_solid() == 0.5f, @"what makes no sense changes nothing");
        glass(nil);
        g_more = 1;
        check(bloodcast_solid() == 2, @"more contrast comes before all of that");
        g_more = 0;
        const unsigned turn = bloodcast_icon_turn();
        told = g_woken = 0;
        [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:@"NSWorkspaceIconAppearanceConfigurationDidChangeNotification" object:nil];
        check(bloodcast_icon_turn() == turn + 1 && told == 1 && g_woken == 1, @"icons are drawn anew once macOS has another look for them");
    }
    return g_failed > 0;
}
