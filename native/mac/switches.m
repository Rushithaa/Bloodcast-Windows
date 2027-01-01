// The switches of the setup: those of macOS, as in Settings, over the room that Bloodcast leaves for them in the search
// window. They only show and take clicks. The room under each takes the keyboard and is what VoiceOver reads.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>

@interface BloodcastSwitch : NSSwitch
@end
@implementation BloodcastSwitch
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (BOOL)isAccessibilityElement { return NO; }
@end

@interface BloodcastSwitches : NSView
@end

static BloodcastSwitches *g_switches;
static NSMutableDictionary<NSString *, BloodcastSwitch *> *g_each;
// What the user did, a key and `1` or `0` with a tab between them.
static NSMutableArray<NSString *> *g_flipped;

@implementation BloodcastSwitches
- (BOOL)isFlipped { return YES; }
// What is beside them is for what is below.
- (NSView *)hitTest:(NSPoint)p {
    NSView *v = [super hitTest:p];
    return v == self ? nil : v;
}
- (void)flip:(NSSwitch *)s {
    if (!g_flipped) g_flipped = [NSMutableArray array];
    [g_flipped addObject:[NSString stringWithFormat:@"%@\t%d", s.identifier, s.state == NSControlStateValueOn]];
    bloodcast_wake_loop();
}
@end

NSView *bloodcast_switches_view(void) { return g_switches; }

void bloodcast_switches_look(bool light) { g_switches.appearance = [NSAppearance appearanceNamed:light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua]; }

// Lays the switches over the words. `lines` has the key of one in each, and after a tab whether it is on, and `rects` the x,
// y, width, height and opacity, in points from the window's top left. Those that are not named any more go. Returns 1 when
// one of them moved, which is not shown before `bloodcast_films_go`.
uint64_t bloodcast_switches(const uint8_t *lines, size_t len, const float *rects, size_t count) {
    if (!count && !g_switches) return 0;
    uint64_t moved = 0;
    @autoreleasepool {
        NSView *root = bloodcast_palette_window().contentView;
        if (!count || !root) {
            [g_switches removeFromSuperview];
            g_switches = nil;
            g_each = nil;
            g_flipped = nil;
            return 0;
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (g_switches.superview != root) {
            [g_switches removeFromSuperview];
            g_switches = [[BloodcastSwitches alloc] initWithFrame:root.bounds];
            g_switches.wantsLayer = YES;
            g_switches.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            g_each = [NSMutableDictionary dictionary];
            bloodcast_switches_look(![[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua]);
            [root addSubview:g_switches positioned:NSWindowAbove relativeTo:nil];
        }
        NSArray<NSString *> *all = [bloodcast_text_of(lines, len) componentsSeparatedByString:@"\n"];
        NSMutableSet<NSString *> *named = [NSMutableSet set];
        for (NSUInteger i = 0; i < all.count && i * 5 + 4 < count; i++) {
            NSArray<NSString *> *part = [all[i] componentsSeparatedByString:@"\t"];
            if (part.count != 2) continue;
            NSString *key = part[0];
            const NSControlStateValue on = [part[1] isEqualToString:@"1"] ? NSControlStateValueOn : NSControlStateValueOff;
            const float *r = rects + i * 5;
            [named addObject:key];
            BloodcastSwitch *s = g_each[key];
            if (!s) {
                g_each[key] = s = [BloodcastSwitch new];
                s.controlSize = NSControlSizeSmall;
                s.focusRingType = NSFocusRingTypeNone;
                s.identifier = key;
                s.target = g_switches;
                s.action = @selector(flip:);
                s.state = on;
                [g_switches addSubview:s];
            } else if (s.state != on) {
                // What the user did may still be on its way to Bloodcast.
                BOOL waits = NO;
                for (NSString *f in g_flipped) waits |= [f hasPrefix:[key stringByAppendingString:@"\t"]];
                if (!waits) { if (bloodcast_less_motion()) s.state = on; else s.animator.state = on; }
            }
            // At the end of its room, which is where a line ends.
            const NSSize size = s.fittingSize;
            const CGFloat x = bloodcast_from_right() ? root.bounds.size.width - r[0] - r[2] : r[0] + r[2] - size.width;
            const NSRect at = NSMakeRect(x, r[1] + (r[3] - size.height) / 2, size.width, size.height);
            if (!NSEqualRects(s.frame, at) || s.alphaValue != r[4]) {
                s.frame = at;
                s.alphaValue = r[4];
                moved = 1;
            }
        }
        for (NSString *key in g_each.allKeys) if (![named containsObject:key]) { [g_each[key] removeFromSuperview]; [g_each removeObjectForKey:key]; }
        // Left open when one moved, or it would be on its way before the words are drawn.
        if (!moved) [CATransaction commit];
    }
    return moved;
}

// Writes what the user did with one of them, and forgets it. Returns the byte count, or 0 for nothing.
uint64_t bloodcast_switch_event(uint8_t *out, size_t cap) {
    if (!g_flipped.count) return 0;
    uint64_t n = bloodcast_put_text(g_flipped[0], out, cap);
    [g_flipped removeObjectAtIndex:0];
    return n;
}
