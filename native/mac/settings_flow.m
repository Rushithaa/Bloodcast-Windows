// How the search turns into Settings, and Settings back into the search.
#import "settings.h"

// Whether the palette is turning into this window, and whether this window has turned into it.
BOOL g_flowing;
static BOOL g_turned;

@implementation BloodcastSettings (Flow)
// The glass takes on the size of the other window. The sidebar comes in from the left and the page from below while there
// is room for them.
- (void)flow_to:(CGFloat)g {
    NSRect a = self.flow_from, b = self.flow_to;
    NSRect now = NSMakeRect(a.origin.x + (b.origin.x - a.origin.x) * g, a.origin.y + (b.origin.y - a.origin.y) * g, a.size.width + (b.size.width - a.size.width) * g, a.size.height + (b.size.height - a.size.height) * g);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    bloodcast_liquid(self.window);
    // On the way in they show from the first step on, as nothing else does then.
    BOOL in = self.flow.goal > 0;
    self.left.alphaValue = in ? ramp(g, 0, 0.5) : ramp(g, 0.1, 0.7);
    self.right.alphaValue = in ? ramp(g, 0, 0.7) : ramp(g, 0.3, 0.95);
    self.left_at.constant = -36 * (1 - g);
    self.right_at.constant = 18 * (1 - g);
    [self.window standardWindowButton:NSWindowCloseButton].superview.superview.alphaValue = in ? ramp(g, 0, 0.7) : ramp(g, 0.3, 0.95);
    if (self.appears) self.window.alphaValue = ramp(g, 0, 0.45);
    [self.window setFrame:now display:YES];
    [CATransaction commit];
}
- (void)flow:(CGFloat)goal {
    if (!self.flow) {
        __weak BloodcastSettings *s = self;
        self.flow = [BloodcastSpring on:self.window.contentView draw:^{
            [s flow_to:s.flow.grown];
            // Less than a point is left, so the palette can come, and nobody looks at an empty glass.
            if (s.flow.goal == 0 && s.flow.grown < 0.015 && !s.handed) { s.handed = g_turned = YES; bloodcast_wake_loop(); }
        } done:^{
            if (s.flow.goal > 0) { s.window.alphaValue = 1; s.appears = NO; }
        }];
        // One that only goes is there in full.
        self.flow.grown = goal > 0 ? 0 : 1;
    }
    self.handed = NO;
    [self.flow go:goal];
}
- (void)step_out {
    // Esc answers a question before it leaves.
    if (self.controls[@"push:cancel"] && !self.scroll.hidden) { tell(@"cancel", @""); return; }
    [self.window makeFirstResponder:nil];
    tell(@"leave", @"");
}
@end

void palette_words(CGFloat to, CFTimeInterval lasts) {
    for (NSView *v in bloodcast_palette_window().contentView.subviews) {
        if (to >= 1) { [v.layer removeAnimationForKey:@"flow"]; continue; }
        // The shade stays: it is what the other window begins with.
        if (![v.layer isKindOfClass:CAMetalLayer.class] && ![v.className isEqualToString:@"BloodcastGlass"] && ![v.className isEqualToString:@"BloodcastScreen"]) continue;
        CABasicAnimation *a = [CABasicAnimation animationWithKeyPath:@"opacity"];
        a.toValue = @(to);
        a.duration = lasts;
        a.fillMode = kCAFillModeForwards;
        a.removedOnCompletion = NO;
        a.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        [v.layer addAnimation:a forKey:@"flow"];
    }
}

// The palette is about to turn into Settings. Returns 0 when it is not on screen, and has to be hidden in the usual way.
uint64_t bloodcast_flow_start(void) {
    NSWindow *p = bloodcast_palette_window();
    // A window in the Dock comes out of there by itself.
    if (!p.visible || !p.onActiveSpace || g_settings.window.miniaturized) return 0;
    g_flowing = YES;
    p.ignoresMouseEvents = YES;
    return 1;
}

// Puts everything about the palette back as it was. To be called before it shows again.
void bloodcast_flow_reset(void) {
    NSWindow *p = bloodcast_palette_window();
    g_flowing = NO;
    palette_words(1, 0);
    p.alphaValue = 1;
    p.ignoresMouseEvents = NO;
}

// Settings has been told where the palette is going to be, and goes there.
void bloodcast_flow_back(void) {
    BloodcastSettings *s = g_settings;
    if (!s) return;
    g_turned = NO;
    [g_menu fold];
    [s.window makeFirstResponder:nil];
    if (!s.flow.beat) { s.flow_to = s.window.frame; s.flow.grown = 1; }
    s.flow_from = bloodcast_palette_window().frame;
    // Nobody sees it go when another window has the keyboard.
    if (fades() || !s.window.visible || !s.window.keyWindow || !NSApp.active || !s.window.onActiveSpace) {
        // The palette comes at once, and this window fades behind it when it closes.
        s.handed = g_turned = YES;
        return bloodcast_wake_loop();
    }
    [s flow:0];
}

bool bloodcast_flow_done(void) { return g_settings.handed; }

// 1 once, when Settings has the place of the palette and can go.
uint64_t bloodcast_flow_state(void) {
    BOOL was = g_turned;
    g_turned = NO;
    return was;
}
