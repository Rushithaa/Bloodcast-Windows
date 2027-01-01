// The glass of a window, the same for the search and for Settings: its shade, and how it bends what is behind it like water
// and swings when it is moved or scrolled.
//
// macOS bends only the outer 20 points, and has no public way to ask for more. The numbers are in the filter of the
// layer that takes in what is behind the glass. When another macOS has none of this, the glass stays as macOS makes it.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include "../liquid.inc"

// Most of the shade stays where it thins out, so that the window stays one piece over a plain one, where the glass has
// nothing to show.
#define SHADE_STEPS 10

void bloodcast_shade(CAGradientLayer *l, CGRect in, bool light) {
    const float solid = bloodcast_solid();
    bool clear = false, more = solid > 1;
    if (@available(macOS 26.0, *)) clear = !more;
    // Even, and as SCRIM_ALPHA and SCRIM_ALPHA_MORE in native.blood, for more contrast and for the glass of an older macOS.
    // Else as clear or solid as the user has the glass of macOS, but never so clear that words get lost over a bright window.
    const CGFloat whole = clear ? fmin(1, 0.8 + 0.4 * solid) : more ? 0.95 : 0.8, left = solid < 0.5f ? 0.75 - 0.1 * solid : 0.4 + 0.6 * solid, h = MAX(in.size.height, 1);
    const float shades[2][3] = LIQUID_SHADES, *ground = shades[light];
    NSMutableArray *colors = [NSMutableArray array], *places = [NSMutableArray array];
    for (int i = 0; i <= SHADE_STEPS; i++) {
        // Starts and ends flat. A straight line would show an edge at both ends.
        float at = (float)i / SHADE_STEPS, gone = clear ? at * at * (3 - 2 * at) * (1 - (float)left) : 0;
        [colors addObject:(id)[NSColor colorWithSRGBRed:ground[0] green:ground[1] blue:ground[2] alpha:whole * (1 - gone)].CGColor];
        [places addObject:@(1.0 - LIQUID_THINS * (1 - at) / h)];
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    // A view's own layer counts from the bottom.
    l.startPoint = CGPointMake(0.5, 1.0);
    l.endPoint = CGPointMake(0.5, 0.0);
    l.colors = colors;
    l.locations = places;
    l.frame = in;
    [CATransaction commit];
}

static NSString *const AMOUNT = @"inputInnerRefractionAmount", *const WIDE = @"inputInnerRefractionHeight";

// What a window of glass remembers.
@interface BloodcastPool : NSObject {
@public
    __weak CALayer *behind;
    NSPoint was;
    CFTimeInterval last;
    float held;
    // How far it bends and from how far in, at the height it has.
    float bend, wide;
}
@end
@implementation BloodcastPool
@end
static BloodcastPool *pool_of(NSWindow *w) { return w ? objc_getAssociatedObject(w, @selector(behind)) : nil; }

static NSString *in_filter(NSString *key) { return [@"filters.glassBackground." stringByAppendingString:key]; }

// The layer below `l` whose glass has both numbers.
static CALayer *layer_behind(CALayer *l) {
    for (NSObject *f in l.filters) {
        if (![f respondsToSelector:NSSelectorFromString(@"inputKeys")] || ![[f valueForKey:@"name"] isEqual:@"glassBackground"]) continue;
        NSArray *keys = [f valueForKey:@"inputKeys"];
        if ([keys containsObject:AMOUNT] && [keys containsObject:WIDE]) return l;
    }
    for (CALayer *s in l.sublayers) {
        CALayer *found = layer_behind(s);
        if (found) return found;
    }
    return nil;
}

NSView *bloodcast_panel_in(NSView *v) {
    if ([v.className isEqualToString:@"NSGlassEffectView"]) return v;
    for (NSView *s in v.subviews) {
        NSView *found = bloodcast_panel_in(s);
        if (found) return found;
    }
    return nil;
}

static void set_bend(CALayer *l, BloodcastPool *p) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [l setValue:@(p->bend) forKeyPath:in_filter(AMOUNT)];
    [l setValue:@(p->wide) forKeyPath:in_filter(WIDE)];
    [CATransaction commit];
}

void bloodcast_liquid_push(NSWindow *w, float by) {
    BloodcastPool *p = pool_of(w);
    CALayer *l = p ? p->behind : nil;
    if (!l || fabsf(by) < 0.01f || bloodcast_less_motion()) return;
    CFTimeInterval now = CACurrentMediaTime();
    p->held = fminf(1, fmaxf(-1, p->held * (float)exp((p->last - now) * LIQUID_FORGETS) + by));
    p->last = now;
    NSNumber *shown = [l.presentationLayer valueForKeyPath:in_filter(AMOUNT)];
    float from = shown ? shown.floatValue : p->bend;
    CASpringAnimation *a = [CASpringAnimation animationWithKeyPath:in_filter(AMOUNT)];
    a.fromValue = @(from + (p->bend * (1 - LIQUID_GIVE * p->held) - from) * LIQUID_TAKES);
    a.toValue = @(p->bend);
    a.stiffness = LIQUID_STIFF;
    a.damping = LIQUID_DAMP;
    a.duration = a.settlingDuration;
    [l addAnimation:a forKey:@"swing"];
}

static void follow_moves(void) {
    static bool follows;
    if (follows) return;
    follows = true;
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel handler:^NSEvent *(NSEvent *e) {
        bloodcast_liquid_push(e.window, (float)e.scrollingDeltaY * LIQUID_BY_SCROLL);
        return e;
    }];
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center addObserverForName:NSWindowDidMoveNotification object:nil queue:nil usingBlock:^(NSNotification *n) {
        NSWindow *w = n.object;
        BloodcastPool *p = pool_of(w);
        if (!p) return;
        NSPoint was = p->was, is = p->was = w.frame.origin;
        // Only while it is dragged. Bloodcast moves it too, to where it opens, and so does who makes it larger.
        if (NSEvent.pressedMouseButtons & 1 && !w.inLiveResize) bloodcast_liquid_push(w, (float)hypot(is.x - was.x, is.y - was.y) * LIQUID_BY_DRAG);
    }];
    for (NSNotificationName name in @[NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification]) {
        [center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *n) {
            if (pool_of(n.object)) dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_liquid(n.object); });
        }];
    }
}

void bloodcast_liquid(NSWindow *w) {
    if (!w) return;
    BloodcastPool *p = pool_of(w);
    if (!p) {
        p = [BloodcastPool new];
        p->was = w.frame.origin;
        objc_setAssociatedObject(w, @selector(behind), p, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        follow_moves();
    }
    // Not the glass of buttons in the title bar.
    NSView *panel = bloodcast_panel_in(w.contentView);
    // The glass has another layer once it is in a container, and the old one can live on.
    CALayer *top = p->behind;
    while (top && top != w.contentView.layer) top = top.superlayer;
    if (!top) p->behind = nil;
    if (!p->behind) {
        // In a container the glass is a layer of that.
        NSView *from = panel;
        while (from && from.superview != w.contentView) from = from.superview;
        p->behind = layer_behind(from.layer);
    }
    // In a low one the bends from above and below would meet in a crease.
    p->wide = fminf(LIQUID_WIDE, 0.4f * (float)panel.bounds.size.height);
    p->bend = -LIQUID_BEND * p->wide / LIQUID_WIDE;
    CALayer *l = p->behind;
    // macOS writes its own numbers again when the window becomes active or its look changes.
    if (l && ([[l valueForKeyPath:in_filter(AMOUNT)] floatValue] != p->bend || [[l valueForKeyPath:in_filter(WIDE)] floatValue] != p->wide)) set_bend(l, p);
}
