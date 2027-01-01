// Checks native/mac/liquid.m on glass in a window that never comes on the screen.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include "../../native/mac/shared.h"

static bool g_still;
static float g_solid = 0.5;
uint64_t bloodcast_less_motion(void) { return g_still; }
float bloodcast_solid(void) { return g_solid; }
static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}
static CALayer *with_filter(CALayer *l) {
    for (NSObject *f in l.filters) if ([[f valueForKey:@"name"] isEqual:@"glassBackground"]) return l;
    for (CALayer *s in l.sublayers) { CALayer *found = with_filter(s); if (found) return found; }
    return nil;
}
static float number(CALayer *l, NSString *key) { return [[l valueForKeyPath:[@"filters.glassBackground." stringByAppendingString:key]] floatValue]; }
static NSWindow *window(void) { return [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 760, 500) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; }

static NSView *glass_in(NSWindow *w) {
    NSView *panel = [[NSClassFromString(@"NSGlassEffectView") alloc] initWithFrame:w.contentView.bounds];
    [panel setValue:@1 forKey:@"style"];
    [w.contentView addSubview:panel];
    [w layoutIfNeeded];
    [w displayIfNeeded];
    [CATransaction flush];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    return panel;
}
static CGFloat solid(CAGradientLayer *l, NSUInteger i) { return CGColorGetAlpha((__bridge CGColorRef)l.colors[i]); }
static CGFloat red(CAGradientLayer *l) { return CGColorGetComponents((__bridge CGColorRef)l.colors[0])[0]; }

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        CAGradientLayer *low = [CAGradientLayer layer], *high = [CAGradientLayer layer];
        bloodcast_shade(low, CGRectMake(0, 0, 760, 400), false);
        bloodcast_shade(high, CGRectMake(0, 0, 780, 800), false);
        bool clear = NSClassFromString(@"NSGlassEffectView") != nil;
        check(!clear || (solid(low, 0) == 1 && fabs(solid(low, 10) - 0.7) < 0.001), @"the shade is whole above, and three tenths of it are gone at the bottom");
        check(fabs([low.locations[0] doubleValue] - 0.5) < 0.001 && fabs([high.locations[0] doubleValue] - 0.75) < 0.001 && [high.colors isEqual:low.colors], @"over the last 200 points of a window of any height");
        bloodcast_shade(high, high.frame, true);
        check(red(low) < 0.1 && red(high) > 0.9, @"it is black in a dark window and white in a light one");
        for (int i = 0; clear && i <= 4; i++) {
            g_solid = i / 4.0f;
            bloodcast_shade(high, high.frame, true);
            const double most[] = { 0.8, 0.9, 1, 1, 1 }, least[] = { 0.6, 0.6525, 0.7, 0.85, 1 };
            check(fabs(solid(high, 0) - most[i]) < 0.001 && fabs(solid(high, 10) - least[i]) < 0.001, [NSString stringWithFormat:@"it is as solid as the user wants glass to be: %d of 4", i]);
        }
        g_solid = 2;
        bloodcast_shade(high, high.frame, true);
        check(fabs(solid(high, 0) - 0.95) < 0.001 && solid(high, 10) == solid(high, 0), @"and even with more contrast");
        g_solid = 0.5;
        NSWindow *plain = window();
        bloodcast_liquid(plain);
        bloodcast_liquid_push(plain, 1);
        bloodcast_liquid(nil);
        bloodcast_liquid_push(nil, 1);
        check(YES, @"without glass nothing happens");
        if (!clear) { puts("skip  this macOS has no such glass"); return g_failed; }
        NSWindow *w = window();
        NSView *panel = glass_in(w);
        CALayer *l = with_filter(panel.layer);
        if (!l) { puts("skip  the glass of this macOS is made in another way, and stays as it is"); return g_failed; }
        float blur = number(l, @"inputBlurRadius"), white = number(l, @"inputFaceColorMatrixWhite");
        bloodcast_liquid(w);
        check(number(l, @"inputInnerRefractionAmount") == -150 && number(l, @"inputInnerRefractionHeight") == 48, @"it bends further, and from further in");
        check(number(l, @"inputBlurRadius") == blur && number(l, @"inputFaceColorMatrixWhite") == white, @"its blur and its colours stay as macOS has them");
        [l setValue:@-60 forKeyPath:@"filters.glassBackground.inputInnerRefractionAmount"];
        bloodcast_liquid(w);
        check(number(l, @"inputInnerRefractionAmount") == -150, @"it bends again after macOS took it back");
        NSWindow *other = window();
        CALayer *s = with_filter(glass_in(other).layer);
        bloodcast_liquid(other);
        check(s && s != l && number(s, @"inputInnerRefractionAmount") == -150 && number(s, @"inputInnerRefractionHeight") == 48, @"a second window bends as far");
        [l setValue:@-60 forKeyPath:@"filters.glassBackground.inputInnerRefractionAmount"];
        [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidResignKeyNotification object:w];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        check(number(l, @"inputInnerRefractionAmount") == -150, @"and the first one still bends again when it goes to the back");
        g_still = true;
        bloodcast_liquid_push(w, 1);
        check(![l animationForKey:@"swing"], @"it stays still with less motion");
        g_still = false;
        bloodcast_liquid_push(w, 0.001f);
        check(![l animationForKey:@"swing"], @"and when it is hardly touched");
        bloodcast_liquid_push(w, 1);
        CASpringAnimation *a = (CASpringAnimation *)[l animationForKey:@"swing"];
        check(a && [a.toValue floatValue] == -150 && fabsf([a.fromValue floatValue] + 150) > 50 && a.duration < 4, @"a push swings it, and it comes to rest where it was");
        check(![s animationForKey:@"swing"], @"the other window stays still");
        bloodcast_liquid_push(other, 1);
        check([s animationForKey:@"swing"] != nil, @"until it is pushed itself");
    }
    return g_failed;
}
