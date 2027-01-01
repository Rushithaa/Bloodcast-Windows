// The glass of the search: its shade, its controls and the edge where its rows fade.
//
// Layers, bottom to top: Blood's panel glass, a dark scrim, Blood's Metal view (search field and
// rows), one NSGlassEffectView per control, then Blood's overlay Metal view (control labels). The
// glass therefore bends the rows that scroll beneath it. It never takes clicks.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>

#define MAX_CONTROLS 4
#define MAX_BUBBLES 6

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
API_AVAILABLE(macos(26.0))
@interface BloodcastGlass : NSGlassEffectView
@end
@implementation BloodcastGlass
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
@end
#endif

static __weak NSView *g_root;
static NSView *g_scrim;
static CALayer *g_fade;
static CAGradientLayer *g_shade;
// How much of the shade is that of the panel. What hangs from a bar goes on as the bar ends.
static CGFloat g_shaded;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
static BloodcastGlass *g_controls[MAX_CONTROLS] API_AVAILABLE(macos(26.0));
#endif

// Whether it is light.
static BOOL g_light;

NSView *bloodcast_metal_in(NSView *root) {
    for (NSView *v in root.subviews) {
        if ([v.className isEqualToString:@"UiMetalView"]) return v;
    }
    return nil;
}

// The palette is the app's one panel; the settings window is an ordinary titled one.
NSWindow *bloodcast_palette_window(void) {
    if (g_root.window) return g_root.window;
    for (NSWindow *w in NSApp.windows) {
        if ([w isKindOfClass:NSPanel.class] && bloodcast_metal_in(w.contentView)) return w;
    }
    return nil;
}

// How far a point is inside a rounded box, negative outside. The upper corners have a radius of their own.
static float inside(float x, float y, float x0, float y0, float x1, float y1, float above, float below) {
    float r = y < (y0 + y1) / 2 ? above : below;
    float dx = fabsf(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, dy = fabsf(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r;
    return r - hypotf(fmaxf(dx, 0), fmaxf(dy, 0)) - fminf(fmaxf(dx, dy), 0);
}

// Lets the rows fade along one rounded edge that follows the window's own, instead of being cut off. They are whole
// inside the margin and gone at the edge. `fade_h` is how far from the bottom they are whole. `edge` holds where the list
// starts, how far below that they are whole, how far from the bottom they are gone, how wide the list is, and the margin.
// Above the list and beside it everything is whole. Only the corners are drawn. macOS stretches what is between them.
#define CORNER 56
#define FADE_SCALE 2
#define PANEL_RADIUS 26.0f
// The panel, with the rows and what is beside them, and what hangs from a bar.
static CALayer *g_panel, *g_rows, *g_rest, *g_top, *g_hung;
static CGFloat g_head, g_wide;
static void sync_fade(NSView *metal, float fade_h, const float *edge) {
    static float drawn[5];
    static CGRect drawn_in;
    CGRect all = metal.layer.bounds;
    if (!(all.size.height > 0.0)) return;
    // Half points are finer than the eye sees, and spare drawing it for every step of a slow scroll.
    float head = edge[0], top = roundf(edge[1] * 2) / 2, gone = edge[2], wide = edge[3], margin = edge[4];
    float now[5] = { head, top, gone, bloodcast_from_right() ? -wide : wide, roundf(fade_h * 2) / 2 };
    if (g_fade && metal.layer.mask == g_fade && CGRectEqualToRect(drawn_in, all) && !memcmp(now, drawn, sizeof now)) return;
    memcpy(drawn, now, sizeof now);
    drawn_in = all;
    g_head = head;
    g_wide = wide;
    if (!g_fade) {
        g_fade = [CALayer layer];
        g_panel = [CALayer layer];
        g_panel.masksToBounds = YES;
        g_hung = [CALayer layer];
        g_rows = [CALayer layer];
        g_rest = [CALayer layer];
        g_top = [CALayer layer];
        g_rest.backgroundColor = g_top.backgroundColor = g_hung.backgroundColor = NSColor.blackColor.CGColor;
        [g_panel addSublayer:g_rows];
        [g_panel addSublayer:g_rest];
        [g_panel addSublayer:g_top];
        [g_fade addSublayer:g_panel];
        [g_fade addSublayer:g_hung];
    }
    int w = (2 * CORNER + 2) * FADE_SCALE, h = ((int)head + 2 * CORNER + 2) * FADE_SCALE;
    float pw = w / FADE_SCALE, ph = h / FADE_SCALE, bottom = now[4], more = fmaxf(0, bottom - gone - margin), at_top = top > 0 ? fminf(1, top / 28) : 0;
    NSMutableData *px = [NSMutableData dataWithLength:(size_t)w * h * 4];
    uint8_t *out = px.mutableBytes;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        float x = (i + 0.5f) / FADE_SCALE, y = (j + 0.5f) / FADE_SCALE, a = 1;
        if (y > head) {
            float in = inside(x, y, 0, head, pw, ph - gone, PANEL_RADIUS * at_top, PANEL_RADIUS);
            float out_by = -inside(x, y, margin, head + top, pw - margin, ph - bottom, (PANEL_RADIUS - margin + top) * at_top, PANEL_RADIUS - margin + more);
            a = in <= 0 ? 0 : out_by <= 0 ? 1 : in / (in + out_by);
            a = a * a * (3 - 2 * a);
        }
        out[((size_t)j * w + i) * 4 + 3] = (uint8_t)(a * 255 + 0.5f);
    }
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)px);
    CGImageRef image = CGImageCreate(w, h, 8, 32, (size_t)w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast, from, NULL, false, kCGRenderingIntentDefault);
    g_rows.contents = (__bridge id)image;
    CGImageRelease(image);
    CGDataProviderRelease(from);
    CGColorSpaceRelease(space);
    g_rows.contentsScale = FADE_SCALE;
    g_rows.contentsCenter = CGRectMake(CORNER / pw, (head + CORNER) / ph, 2 / pw, 2 / ph);
    if (metal.layer.mask != g_fade) metal.layer.mask = g_fade;
}

NSView *bloodcast_words_view(void) { return bloodcast_metal_in(bloodcast_palette_window().contentView); }

CGFloat bloodcast_same_fade(CALayer *mask) {
    if (!g_fade) { mask.backgroundColor = NSColor.blackColor.CGColor; mask.frame = bloodcast_words_view().layer.bounds; return 0; }
    if (!mask.sublayers.count) for (int i = 0; i < 2; i++) [mask addSublayer:[CALayer layer]];
    mask.backgroundColor = nil;
    mask.frame = CGRectOffset(g_panel.frame, g_fade.frame.origin.x, g_fade.frame.origin.y);
    mask.masksToBounds = YES;
    CALayer *from[2] = { g_rows, g_rest };
    for (int i = 0; i < 2; i++) {
        CALayer *l = mask.sublayers[i];
        l.frame = from[i].frame;
        l.contents = from[i].contents;
        l.contentsScale = from[i].contentsScale;
        l.contentsCenter = from[i].contentsCenter;
        l.backgroundColor = from[i].backgroundColor;
    }
    return g_head;
}

void bloodcast_sync_shade(void) {
    static float drawn;
    static CGFloat tall;
    const float now = bloodcast_solid() + (g_light ? 4 : 0);
    const CGRect all = g_scrim.layer.bounds;
    if (!g_scrim || !(g_scrim.bounds.size.height > 0.0)) return;
    if (!g_shade) g_shade = [CAGradientLayer layer];
    if (g_shade.superlayer != g_scrim.layer) [g_scrim.layer addSublayer:g_shade];
    else if (CGRectEqualToRect(g_shade.frame, all) && drawn == now && tall == g_shaded) return;
    drawn = now;
    tall = g_shaded;
    const CGFloat own = tall > 0 ? fmin(tall, all.size.height) : all.size.height;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    bloodcast_shade(g_shade, CGRectMake(0, 0, all.size.width, own), g_light);
    g_shade.frame = all;
    g_shade.endPoint = CGPointMake(0.5, 1 - own / all.size.height);
    [CATransaction commit];
}

void bloodcast_glass_light(bool light) {
    g_light = light;
    bloodcast_sync_shade();
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        for (int i = 0; i < MAX_CONTROLS; i++) g_controls[i].appearance = [NSAppearance appearanceNamed:g_light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
    }
#endif
}

// Makes the window of the search this tall, with its upper edge where it was. What Blood draws keeps its size and hangs from
// the top, so nothing of it is laid out anew and what is further down is cut off. A click below a bar reaches what is there.
void bloodcast_palette_tall(float tall) {
    NSWindow *w = bloodcast_palette_window();
    const CGFloat scale = w.backingScaleFactor > 0 ? w.backingScaleFactor : 1, h = round(tall * scale) / scale;
    NSRect f = w.frame;
    if (!w || !(h > 0) || fabs(f.size.height - h) < 0.01) return;
    for (NSView *v in w.contentView.subviews) if ([v.layer isKindOfClass:CAMetalLayer.class]) v.autoresizingMask = NSViewMinYMargin;
    f.origin.y += f.size.height - h;
    f.size.height = h;
    [w setFrame:f display:NO];
}

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
// A bar and the list that comes out of it are two glasses in one container, which macOS melts into one: one rim, one bend,
// and a round turn between them. Alone in there, the panel looks as it does without one.
static BloodcastGlass *g_drop API_AVAILABLE(macos(26.0));
// The bubbles beside a bar are in there too.
static BloodcastGlass *g_bubbles[MAX_BUBBLES] API_AVAILABLE(macos(26.0));
// How round it turns for each point of `spacing`, as measured.
#define TURN 0.44

// Glass that looks like the panel. macOS draws the window again for whatever it is told, even if that is nothing new.
API_AVAILABLE(macos(26.0))
static void lay_glass(NSGlassEffectView *g, NSView *panel, NSRect frame, CGFloat corner) {
    const NSGlassEffectViewStyle style = ((NSGlassEffectView *)panel).style;
    if (g.style != style) g.style = style;
    if (g.appearance != panel.appearance) g.appearance = panel.appearance;
    if (g.cornerRadius != corner) g.cornerRadius = corner;
    if (!NSEqualRects(g.frame, frame)) g.frame = frame;
}

API_AVAILABLE(macos(26.0))
static void melt(NSView *root, NSView *panel, float high, float tall, const float *drop, const float *wide, int bubbles) {
    NSView *in = panel.superview;
    if (in == root) {
        // Only for those who have a bar.
        if (tall >= high) return;
        // It has the size of the whole window at any time and hangs from the top, like what Blood draws. It lays out its
        // content with constraints, which would keep the window from being made low.
        const NSRect whole = NSMakeRect(0, root.bounds.size.height - high, root.bounds.size.width, high);
        NSGlassEffectContainerView *all = [[NSGlassEffectContainerView alloc] initWithFrame:whole];
        all.autoresizingMask = NSViewMinYMargin;
        in = [[NSView alloc] initWithFrame:all.bounds];
        all.contentView = in;
        [root addSubview:all positioned:NSWindowBelow relativeTo:panel];
        [in addSubview:panel];
        g_drop = [BloodcastGlass new];
        // Those of a window before belong to that.
        for (int i = 0; i < MAX_BUBBLES; i++) g_bubbles[i] = nil;
        [in addSubview:g_drop positioned:NSWindowBelow relativeTo:panel];
    }
    const bool right = bloodcast_from_right();
    const CGFloat all_w = root.bounds.size.width;
    const NSRect bar = NSMakeRect(right ? all_w - wide[0] : 0, high - tall, wide[0], tall);
    if (!NSEqualRects(panel.frame, bar)) panel.frame = bar;
    // At rest it lies within the round end of the bar. Taking it away and back would make macOS build the glass anew.
    const float d = (float)fmin(bar.size.height, g_head), w = drop[0] > 0 ? drop[0] : d, h = drop[0] > 0 ? drop[1] : d;
    const NSRect frame = NSMakeRect(right ? all_w - w : 0, NSMaxY(bar) - h, w, h);
    lay_glass(g_drop, panel, frame, drop[0] > 0 ? drop[2] : d / 2);
    for (int i = 0; i < MAX_BUBBLES; i++) {
        BloodcastGlass *b = g_bubbles[i];
        if (!b && i >= bubbles) break;
        if (!b) {
            b = g_bubbles[i] = [BloodcastGlass new];
            [in addSubview:b positioned:NSWindowBelow relativeTo:panel];
        }
        // As with the list: at rest it lies within the end of the bar.
        const CGFloat bw = i < bubbles ? wide[3 + 2 * i] : d, bx = i < bubbles ? wide[2 + 2 * i] : wide[0] - d;
        lay_glass(b, panel, NSMakeRect(right ? all_w - bx - bw : bx, NSMaxY(bar) - d, bw, d), d / 2);
    }
    NSGlassEffectContainerView *all = (NSGlassEffectContainerView *)in.superview;
    const CGFloat spacing = drop[3] > 0 ? drop[3] / TURN : wide[1];
    if ([all isKindOfClass:NSGlassEffectContainerView.class] && all.spacing != spacing) all.spacing = spacing;
}
#endif

// Adds what is between two circles of the radius `r` when glass melts them together, `turn` being how round it turns.
static void add_neck(CGMutablePathRef p, CGFloat from, CGFloat to, CGFloat y, CGFloat r, CGFloat turn) {
    const CGFloat half = (to - from) / 2, mid = from + half, high = sqrt(fmax(0, (r + turn) * (r + turn) - half * half));
    if (!(half > 0) || high <= turn) return;
    CGPathMoveToPoint(p, NULL, mid + half * turn / (r + turn), y + high * r / (r + turn));
    CGPathAddArc(p, NULL, mid, y + high, turn, atan2(-high, half), atan2(-high, -half), true);
    CGPathAddArc(p, NULL, mid, y - high, turn, atan2(high, -half), atan2(high, half), true);
    CGPathCloseSubpath(p);
}

CGPathRef bloodcast_rim(NSRect bar, float radius, const float *drop, const float *wide, int bubbles, CGFloat all_w) {
    CGMutablePathRef p = CGPathCreateMutable();
    const bool right = bloodcast_from_right();
    for (int i = 0; i < bubbles; i++) {
        const CGFloat d = bar.size.height, bw = wide[3 + 2 * i], bx = wide[2 + 2 * i];
        CGPathAddRoundedRect(p, NULL, CGRectMake(right ? all_w - bx - bw : bx, NSMinY(bar), bw, d), d / 2, d / 2);
        // As round as macOS makes it, as measured: rounder the closer they are.
        const CGFloat before = i ? wide[2 * i] + wide[1 + 2 * i] : wide[0], turn = wide[1] * fmin(0.7, 0.52 + 0.014 * (before - bx)), a = before - d / 2, b = bx + d / 2;
        add_neck(p, right ? all_w - b : a, right ? all_w - a : b, NSMidY(bar), d / 2, turn);
    }
    const CGFloat w = drop[0], h = drop[1], r = drop[2], turn = drop[3], low = NSMinY(bar), top = NSMaxY(bar), x = right ? NSMaxX(bar) - w : w, to = right ? -1 : 1;
    CGPathAddRoundedRect(p, NULL, bar, radius, radius);
    if (w > 0) CGPathAddRoundedRect(p, NULL, CGRectMake(right ? x : 0, top - h, w, h), fmin(r, w / 2), fmin(r, h / 2));
    if (turn > 0) {
        // Wound like the boxes on either side, or it would be cut out of them.
        CGMutablePathRef corner = CGPathCreateMutable();
        CGPathMoveToPoint(corner, NULL, x, low);
        CGPathAddLineToPoint(corner, NULL, x, low - turn);
        CGPathAddArc(corner, NULL, x + to * turn, low - turn, turn, right ? 0 : M_PI, M_PI_2, !right);
        CGPathCloseSubpath(corner);
        CGPathRef both = CGPathCreateCopyByUnioningPath(p, corner, false);
        CGPathRelease(p);
        CGPathRelease(corner);
        return both;
    }
    return p;
}

// Gives the glass of the panel its height and corners, and what hangs from it. The rows end where it does, and fade along its
// lower edge. `named` is whether what hangs from it has its names, and `come` how much shows of the rows: Core Animation fades
// them as they look, which Blood can't do with what is half clear.
static void sync_shape(NSView *root, NSView *metal, float tall, float radius, const float *drop, bool named, float come, const float *wide, int bubbles) {
    const NSSize all = root.bounds.size;
    const NSRect frame = NSMakeRect(0, root.isFlipped ? 0 : all.height - tall, all.width, tall);
    root.layer.cornerRadius = radius;
    NSView *panel = bloodcast_panel_in(root);
    if ([panel.className isEqualToString:@"NSGlassEffectView"]) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
        if (@available(macOS 26.0, *)) melt(root, panel, metal.bounds.size.height, tall, drop, wide, bubbles);
#endif
        if (panel.superview == root && !NSEqualRects(panel.frame, frame)) panel.frame = frame;
        // The window cuts them to its own corners.
        if ([[panel valueForKey:@"cornerRadius"] doubleValue] != radius) [panel setValue:@(radius) forKey:@"cornerRadius"];
    }
    // The shade has the outline of the glass.
    const CGFloat deep = fmax(tall, drop[0] > 0 ? drop[1] : 0);
    const NSRect shaded = NSMakeRect(0, root.isFlipped ? 0 : all.height - deep, all.width, deep);
    if (!NSEqualRects(g_scrim.frame, shaded)) g_scrim.frame = shaded;
    g_shaded = tall;
    CALayer *l = g_scrim.layer;
    const bool plain = !bubbles && (!(drop[0] > 0) || drop[1] <= tall), whole = tall >= all.height;
    l.cornerRadius = whole || !plain ? 0 : radius;
    l.cornerCurve = kCACornerCurveContinuous;
    l.masksToBounds = !whole;
    if (plain && l.mask) l.mask = nil;
    if (!plain) {
        CAShapeLayer *cut = (CAShapeLayer *)l.mask ?: [CAShapeLayer layer];
        CGPathRef p = bloodcast_rim(NSMakeRect(bloodcast_from_right() ? all.width - wide[0] : 0, deep - tall, wide[0], tall), radius, drop, wide, bubbles, all.width);
        cut.frame = l.bounds;
        if (!cut.path || !CGPathEqualToPath(cut.path, p)) cut.path = p;
        CGPathRelease(p);
        if (l.mask != cut) l.mask = cut;
    }
    if (!g_fade) return;
    // What is drawn of the edge is taller than a bar. It stands on the lower edge, and the search field above it stays whole.
    const CGFloat shown = fmax(tall, g_head + 2 * CORNER + 2), rows = fmin(g_wide, all.width), rest = all.width - rows;
    const bool right = bloodcast_from_right(), down = g_fade.contentsAreFlipped;
    g_fade.frame = CGRectMake(0, down ? 0 : metal.layer.bounds.size.height - deep, all.width, deep);
    g_panel.frame = CGRectMake(0, down ? 0 : deep - tall, all.width, tall);
    g_hung.frame = CGRectMake(right ? all.width - drop[0] : 0, down ? tall : 0, drop[0], deep - tall);
    g_hung.hidden = !named;
    g_top.frame = CGRectMake(0, down ? 0 : tall - g_head, all.width, g_head);
    g_rows.opacity = g_rest.opacity = come;
    const CGFloat y = down ? tall - shown : 0;
    g_rows.frame = CGRectMake(right ? rest : 0, y, rows, shown);
    g_rest.frame = CGRectMake(right ? 0 : rows, y, rest, shown);
}

// The sizes in `edge` as whole pixels. macOS draws glass that melts together in one picture as large as all of it. With a part of
// a pixel in its size the line of light along the edge falls between two of them, and blinks while something moves.
static void whole_pixels(float *to, const float *edge, size_t edges) {
    const CGFloat of = bloodcast_palette_window().backingScaleFactor, scale = of > 0 ? of : 1;
    memcpy(to, edge, edges * sizeof *to);
    // How tall the panel is, and how wide and how tall what hangs from it.
    const int sizes[] = { 5, 7, 8 };
    for (int i = 0; i < 3; i++) to[sizes[i]] = (float)(round(edge[sizes[i]] * scale) / scale);
    // Both ends of a bubble, or its width would go back and forth.
    for (size_t i = 15; i + 1 < edges; i += 2) {
        to[i] = (float)(round(edge[i] * scale) / scale);
        to[i + 1] = (float)(round((edge[i] + edge[i + 1]) * scale) / scale) - to[i];
    }
}

// Lays the scrim, the edge where rows fade, and one glass control for each (x, y, w, h, corner radius, opacity) in
// `rects`, in points from the window's top left. `edge` goes on after what `sync_fade` takes with the height of the panel and
// its corners, the width, height, corners and turn of the list that comes out of a bar, whether that has its names, and how much
// shows of the rows. Then come how wide the bar is, how far its bubbles melt into it, and where each begins and how wide it is.
// A control with no size is hidden. `scrim_alpha` is for Linux. Returns 1,
// or 0 when native glass is unavailable.
uint64_t bloodcast_glass_sync(float scrim_alpha, float fade_h, const float *edge, size_t edges, const float *rects, size_t count) {
    (void)scrim_alpha;
    if (![NSThread isMainThread]) return 0;
    float whole[15 + 2 * MAX_BUBBLES];
    if (edges >= 15) {
        edges = MIN(edges, sizeof whole / sizeof *whole);
        whole_pixels(whole, edge, edges);
        edge = whole;
    }
    // It has all its height for as long as the glass moves: macOS shows a new size and what is in it a moment apart.
    const bool shaped = edges >= 15;
    if (shaped) bloodcast_palette_tall(fmaxf(edge[5], edge[8]) > edge[0] + 0.01f ? bloodcast_words_view().bounds.size.height : edge[0]);
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        // What is no longer in a window can live on for a while.
        NSView *root = g_root.window ? g_root : nil;
        NSView *metal = root ? bloodcast_metal_in(root) : nil;
        if (!metal) {
            root = bloodcast_palette_window().contentView;
            metal = root ? bloodcast_metal_in(root) : nil;
            if (!metal) return 0;
            g_root = root;
            [g_scrim removeFromSuperview];
            g_scrim = nil;
            for (int i = 0; i < MAX_CONTROLS; i++) { [g_controls[i] removeFromSuperview]; g_controls[i] = nil; }
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (!g_scrim) {
            g_scrim = [[NSView alloc] initWithFrame:root.bounds];
            g_scrim.wantsLayer = YES;
            g_scrim.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            [root addSubview:g_scrim positioned:NSWindowBelow relativeTo:metal];
        }
        if (shaped) {
            sync_fade(metal, fade_h, edge);
            sync_shape(root, metal, edge[5], edge[6], edge + 7, edge[11] > 0, edge[12], edge + 13, (int)(edges - 15) / 2);
        }
        bloodcast_sync_shade();
        // macOS writes its own bend when it lays out the glass, so that comes first.
        [root layoutSubtreeIfNeeded];
        bloodcast_liquid(root.window);
        size_t n = count / 6;
        NSView *under = metal;
        // Who asked for less transparency or more contrast gets glass without any light in it from macOS, and on the dark panel a button would be a hole.
        NSColor *lift = !g_light && (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency || bloodcast_more_contrast()) ? [NSColor colorWithWhite:1 alpha:0.11] : nil;
        for (size_t i = 0; i < MAX_CONTROLS; i++) {
            const float *r = i < n ? rects + i * 6 : NULL;
            if (!r || !(r[2] > 0.0f) || !(r[3] > 0.0f) || !(r[5] > 0.0f)) { if (g_controls[i] && !g_controls[i].hidden) g_controls[i].hidden = YES; if (g_controls[i]) under = g_controls[i]; continue; }
            CGFloat y = root.isFlipped ? r[1] : root.bounds.size.height - r[1] - r[3];
            NSRect frame = NSMakeRect(bloodcast_from_right() ? root.bounds.size.width - r[0] - r[2] : r[0], y, r[2], r[3]);
            BloodcastGlass *g = g_controls[i];
            if (!g) {
                g = [[BloodcastGlass alloc] initWithFrame:frame];
                g.style = NSGlassEffectViewStyleRegular;
                g.appearance = [NSAppearance appearanceNamed:g_light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
                [root addSubview:g positioned:NSWindowAbove relativeTo:under];
                g_controls[i] = g;
            }
            under = g;
            if (g.tintColor != lift && ![g.tintColor isEqual:lift]) g.tintColor = lift;
            if (g.hidden) g.hidden = NO;
            if (g.alphaValue != (CGFloat)r[5]) g.alphaValue = r[5];
            if (g.cornerRadius != (CGFloat)r[4]) g.cornerRadius = r[4];
            if (!NSEqualRects(g.frame, frame)) g.frame = frame;
        }
        [CATransaction commit];
        return 1;
    }
#endif
    return 0;
}
