// The small pictures in Settings: a search on a sunset, which shows what the settings below it do. stage.blood says what is in
// one. It is drawn like the search itself, with the outline of `bloodcast_rim`. What it opens as plays when that is chosen, when
// it comes on screen and when the pointer comes to it, and rows come and go as they are switched. In between nothing runs.
#import "shared.h"
#import <QuartzCore/QuartzCore.h>

#pragma mark Side by side

@implementation BloodcastPick {
    NSArray<NSString *> *values;
    NSIndexSet *ticked;
}
// Any of them can be on. `all` has a key, a sign, a name and whether it is on for each.
+ (instancetype)ticks:(NSArray<NSString *> *)all target:(id)target action:(SEL)action {
    BloodcastPick *p = [self new];
    NSMutableArray *values = [NSMutableArray array];
    p.segmentCount = (NSInteger)all.count / 4;
    p.trackingMode = NSSegmentSwitchTrackingSelectAny;
    p.target = target;
    p.action = action;
    for (NSUInteger i = 0; i + 3 < all.count; i += 4) {
        const NSInteger at = (NSInteger)i / 4;
        NSImage *sign = [bloodcast_icon_named(all[i + 1]) copy];
        sign.size = NSMakeSize(16, 16);
        sign.template = YES;
        sign.accessibilityDescription = all[i + 2];
        [values addObject:all[i]];
        [p setImage:sign forSegment:at];
        [p setToolTip:all[i + 2] forSegment:at];
        [p setWidth:34 forSegment:at];
    }
    p->values = values;
    [p tick:all];
    return p;
}
- (void)tick:(NSArray<NSString *> *)all {
    NSMutableIndexSet *on = [NSMutableIndexSet indexSet];
    for (NSUInteger i = 0; i + 3 < all.count; i += 4) if ([all[i + 3] isEqualToString:@"1"]) [on addIndex:i / 4];
    ticked = on;
    for (NSInteger i = 0; i < self.segmentCount; i++) if ([self isSelectedForSegment:i] != [on containsIndex:(NSUInteger)i]) [self setSelected:[on containsIndex:(NSUInteger)i] forSegment:i];
}
- (NSString *)clicked {
    for (NSInteger i = 0; i < self.segmentCount; i++) {
        const BOOL was = [ticked containsIndex:(NSUInteger)i];
        if ([self isSelectedForSegment:i] == was) continue;
        if (!was || ticked.count > 1) return values[(NSUInteger)i];
        // The last one stays on.
        [self setSelected:YES forSegment:i];
    }
    return @"";
}
+ (instancetype)with:(NSArray<NSString *> *)pairs target:(id)target action:(SEL)action {
    BloodcastPick *p = [self new];
    NSMutableArray *values = [NSMutableArray array];
    p.segmentCount = (NSInteger)pairs.count / 2;
    p.trackingMode = NSSegmentSwitchTrackingSelectOne;
    p.segmentDistribution = NSSegmentDistributionFillProportionally;
    p.target = target;
    p.action = action;
    for (NSUInteger i = 0; i + 1 < pairs.count; i += 2) {
        [values addObject:pairs[i]];
        [p setLabel:pairs[i + 1] forSegment:(NSInteger)i / 2];
        // A number needs no more room than a word of three letters.
        if (pairs[i + 1].length < 3) [p setWidth:32 forSegment:(NSInteger)i / 2];
    }
    p->values = values;
    return p;
}
- (NSString *)value { return self.selectedSegment < 0 ? @"" : values[(NSUInteger)self.selectedSegment]; }
- (void)setValue:(NSString *)value {
    const NSUInteger at = [values indexOfObject:value];
    if (at != NSNotFound && self.selectedSegment != (NSInteger)at) self.selectedSegment = (NSInteger)at;
}
@end

#pragma mark The sunset

// The one behind the search in the films of What's New.
static CGImageRef sunset(size_t w, size_t h) CF_RETURNS_RETAINED {
    static const struct { unsigned c; double x, y, rx, ry, a, turn; } glow[] = {
        {0x4a1238, .2, .15, .8, .6, 1, 0}, {0xa81c3c, .62, .62, .75, .42, .95, -.15}, {0xea4a45, .8, .62, .5, .26, .95, -.18},
        {0xff9562, .95, .55, .32, .17, .95, -.2}, {0xffd2a6, 1.05, .5, .2, .1, .85, -.2}, {0x5a2a78, -.05, .75, .3, .5, .75, 0} };
    NSMutableData *d = [NSMutableData dataWithLength:w * h * 4];
    uint8_t *px = d.mutableBytes;
    uint32_t seed = 1;
    for (size_t y = 0; y < h; y++) for (size_t x = 0; x < w; x++) {
        double u = (double)x / w, v = (double)y / h, c[3] = {0x1b, 0x0a, 0x1c};
        for (size_t i = 0; i < sizeof glow / sizeof *glow; i++) {
            const double X = u - glow[i].x, Y = v - glow[i].y, co = cos(glow[i].turn), si = sin(glow[i].turn);
            const double p = (X * co + Y * si) / glow[i].rx, q = (-X * si + Y * co) / glow[i].ry, m = exp(-(p * p + q * q)) * glow[i].a;
            for (int k = 0; k < 3; k++) c[k] += (((glow[i].c >> (16 - 8 * k)) & 255) - c[k]) * m;
        }
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        // Or a slow gradient shows steps.
        const double grain = (seed % 1000) / 1000.0 * 3 - 1.5;
        for (int k = 0; k < 3; k++) px[(y * w + x) * 4 + (size_t)k] = (uint8_t)fmax(0, fmin(255, c[k] + grain + 0.5));
        px[(y * w + x) * 4 + 3] = 255;
    }
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)d);
    CGImageRef image = CGImageCreate(w, h, 8, 32, w * 4, rgb, (CGBitmapInfo)kCGImageAlphaNoneSkipLast, from, NULL, true, kCGRenderingIntentDefault);
    CGDataProviderRelease(from);
    CGColorSpaceRelease(rgb);
    return image;
}

#pragma mark The picture

// As in the search, in its points: see layout.blood, drop.blood and bubbles.blood.
#define WIDE 760.0
#define HEAD 56.0
// The whole search with all of its views, down to its lower edge. It is less high than the real one, which has room for more.
#define TALL 292.0
#define STEP 64.0
#define MELT 0.36
#define DROP_ROW 34.0
#define DROP_EDGE 11.0
#define PANEL 26.0
#define INSET 24.0
#define WORDS 54.0
#define ROW 38.0
#define VIEWS 6
#define ROWS 10
#define EDGE 18.0

// How long it stands still first, in seconds, so that you see what you chose before it shows what that does.
#define HOLD 1.8

// What moves, each on its own spring.
enum { BUBBLES, OPEN, DROP, CROSS, POINTER, HAND_X, HAND_Y, MOVING };
typedef struct { double is, speed, to, takes, bounce; } Spring;

static bool step(Spring *s, double dt) {
    if (fabs(s->is - s->to) < 0.0005 && fabs(s->speed) < 0.005) { s->is = s->to; s->speed = 0; return false; }
    const double w = 2 * M_PI / s->takes, z = 1 - s->bounce;
    for (int i = 0; i < 4; i++) {
        s->speed += (-w * w * (s->is - s->to) - 2 * z * w * s->speed) * dt / 4;
        s->is += s->speed * dt / 4;
    }
    return true;
}
static double part(double x) { return fmin(1, fmax(0, x)); }

// When a row is there, as stage.blood counts it.
enum { NEVER, ALWAYS, BARE, TYPED };

// A sign on its tile, a name and what it is.
@interface BloodcastSampleRow : NSObject
@property(nonatomic) CALayer *all, *tile, *sign;
@property(nonatomic) CATextLayer *name, *note;
@property(nonatomic) NSArray<NSString *> *said;
@property(nonatomic) NSInteger when;
@end
@implementation BloodcastSampleRow
@end

@implementation BloodcastSample {
    NSString *scene, *style, *types, *hint_full, *hint_short, *mark_name;
    NSUInteger bubbles, typed, filled;
    NSArray<NSString *> *seen_views;
    Spring move[MOVING], there[ROWS];
    CADisplayLink *beat;
    CFTimeInterval last, gone;
    // What is still to be played, each with its time, and when that began. 0 when nothing is.
    NSArray<NSArray *> *play;
    CFTimeInterval began;
    NSUInteger next;
    CALayer *back, *inner, *light, *sign, *cross, *caret, *pointer, *views[VIEWS], *signs[VIEWS];
    CATextLayer *hint, *word, *names[VIEWS];
    BloodcastSampleRow *rows[ROWS];
    CAShapeLayer *plate, *cut;
    bool dark;
}

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    self.wantsLayer = YES;
    self.translatesAutoresizingMaskIntoConstraints = NO;
    self.accessibilityElement = YES;
    self.accessibilityRole = NSAccessibilityImageRole;
    self.layer.masksToBounds = YES;
    back = [CALayer layer];
    CGImageRef sky = sunset(320, 110);
    back.contents = (__bridge id)sky;
    CGImageRelease(sky);
    plate = [CAShapeLayer layer];
    plate.shadowOpacity = 0.45f;
    plate.shadowRadius = 9;
    plate.shadowOffset = CGSizeMake(0, -4);
    inner = [CALayer layer];
    cut = [CAShapeLayer layer];
    inner.mask = cut;
    light = [CALayer layer];
    for (CALayer *l in @[back, plate, inner]) [self.layer addSublayer:l];
    [inner addSublayer:light];
    for (int i = 0; i < ROWS; i++) {
        BloodcastSampleRow *r = rows[i] = [BloodcastSampleRow new];
        r.all = [CALayer layer], r.tile = [CALayer layer], r.sign = [CALayer layer], r.name = [CATextLayer layer], r.note = [CATextLayer layer];
        r.tile.masksToBounds = YES;
        for (CALayer *l in @[r.tile, r.sign, r.name, r.note]) [r.all addSublayer:l];
        [inner addSublayer:r.all];
        there[i] = (Spring){ 0, 0, 0, 0.38, 0 };
    }
    for (int i = 0; i < VIEWS; i++) {
        [inner addSublayer:views[i] = [CALayer layer]];
        [inner addSublayer:signs[i] = [CALayer layer]];
        [inner addSublayer:names[i] = [CATextLayer layer]];
    }
    [inner addSublayer:sign = [CALayer layer]];
    [inner addSublayer:cross = [CALayer layer]];
    [inner addSublayer:hint = [CATextLayer layer]];
    [inner addSublayer:word = [CATextLayer layer]];
    [inner addSublayer:caret = [CALayer layer]];
    pointer = [CALayer layer];
    [self.layer addSublayer:pointer];
    const Spring start[MOVING] = {
        [BUBBLES] = { 0, 0, 0, 0.45, 0 }, [OPEN] = { 0, 0, 0, 0.62, 0 }, [DROP] = { 0, 0, 0, 0.46, 0.16 }, [CROSS] = { 0, 0, 0, 0.2, 0 },
        [POINTER] = { 0, 0, 0, 0.25, 0 }, [HAND_X] = { 320, 0, 320, 0.6, 0 }, [HAND_Y] = { 190, 0, 190, 0.6, 0 },
    };
    memcpy(move, start, sizeof move);
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil]];
    return self;
}
- (bool)plays { return ![style isEqualToString:@"rows"]; }
// As high as with every row, so that nothing below moves when one goes.
- (NSSize)intrinsicContentSize { return NSMakeSize(NSViewNoIntrinsicMetric, 2 * EDGE + ceil(0.6 * (self.plays ? TALL : HEAD + filled * ROW + 8))); }
- (BOOL)mouseDownCanMoveWindow { return NO; }

#pragma mark What it shows

- (void)show:(NSArray<NSString *> *)line {
    const NSUInteger mark = [line indexOfObject:@"|"];
    if (line.count < 9 || mark == NSNotFound) return;
    NSString *was = style;
    const NSUInteger had = bubbles;
    const bool new = ![scene isEqualToString:line[1]];
    NSArray *before = seen_views;
    scene = line[1];
    self.accessibilityLabel = line[2];
    style = line[3], types = line[4], hint_full = line[5], hint_short = line[6], mark_name = line[7];
    bubbles = (NSUInteger)line[8].integerValue;
    seen_views = [line subarrayWithRange:NSMakeRange(9, mark - 9)];
    NSUInteger n = 0;
    for (NSUInteger i = mark + 1; i + 3 < line.count && n < ROWS; i += 4, n++) {
        // One that goes keeps its words until it is gone.
        rows[n].when = line[i + 3].integerValue;
        if (new || rows[n].when != NEVER) rows[n].said = [line subarrayWithRange:NSMakeRange(i, 3)];
    }
    if (n != filled) { filled = n; [self invalidateIntrinsicContentSize]; }
    if (new) [self invalidateIntrinsicContentSize];
    // What was playing was about what is no longer chosen.
    const bool other = ![style isEqualToString:was];
    if (new || other || bubbles != had || ![seen_views isEqual:before]) play = nil;
    [self rest:new];
    [self dress];
    // From one to the other it moves, and only the first one is there at once.
    if (self.plays && (new || other)) [self play_after:HOLD];
}

// As it is when nobody touches it. While it plays, only what is chosen changes.
- (void)rest:(BOOL)now {
    if (!play || now) {
        typed = self.plays ? 0 : types.length;
        move[OPEN].to = !self.plays || [style isEqualToString:@"off"];
        move[DROP].to = move[CROSS].to = [style isEqualToString:@"list"] && bloodcast_less_motion() ? 1 : 0;
        move[POINTER].to = 0;
    }
    move[BUBBLES].to = [style isEqualToString:@"bubbles"] ? bubbles : 0;
    [self sort];
    if (now || bloodcast_less_motion()) {
        for (int i = 0; i < MOVING; i++) { move[i].is = move[i].to; move[i].speed = 0; }
        for (int i = 0; i < ROWS; i++) { there[i].is = there[i].to; there[i].speed = 0; }
    }
    [self run];
}

// Which rows are there now. What is typed changes them at once, as it does in the search.
- (void)sort {
    for (NSUInteger i = 0; i < ROWS; i++) {
        const NSInteger w = i < filled ? rows[i].when : NEVER;
        there[i].to = w == ALWAYS || w == (typed ? TYPED : BARE);
        if (self.plays) { there[i].is = there[i].to; there[i].speed = 0; }
    }
}

// Plays what the style does, once.
- (void)play_after:(double)wait {
    if (!self.plays || bloodcast_less_motion() || !self.window) return;
    NSMutableArray *all = [NSMutableArray array];
    __block double at = wait;
    void (^then)(double, NSString *) = ^(double later, NSString *what) { at += later; [all addObject:@[@(at), what]]; };
    if ([style isEqualToString:@"list"]) {
        then(0, @"come"); then(0.75, @"press"); then(2.1, @"press"); then(0.25, @"go"); then(0.55, @"1");
    } else then(0, @"1");
    then(0.16, @"2");
    then(2.2, @"1"); then(0.12, @"0");
    play = all;
    next = 0;
    began = CACurrentMediaTime();
    [self run];
}

- (void)act:(NSString *)what {
    if ([what isEqualToString:@"come"]) {
        move[HAND_X].is = 300; move[HAND_Y].is = 170; move[HAND_X].speed = move[HAND_Y].speed = 0;
        move[HAND_X].to = 36; move[HAND_Y].to = 32; move[POINTER].to = 1;
    } else if ([what isEqualToString:@"press"]) {
        move[DROP].to = move[CROSS].to = !move[DROP].to;
    } else if ([what isEqualToString:@"go"]) move[POINTER].to = 0;
    else {
        typed = MIN((NSUInteger)what.integerValue, types.length);
        if (![style isEqualToString:@"off"]) move[OPEN].to = typed > 0;
        [self sort];
    }
}

- (void)mouseEntered:(NSEvent *)e { (void)e; if (!play) [self play_after:0.15]; }
// What moves it holds on to it, so it ends with the window.
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    if (!self.window) { [beat invalidate]; beat = nil; gone = CACurrentMediaTime(); return; }
    [self run];
    // Not when the page was only made anew around it.
    if (style && !play && CACurrentMediaTime() - gone > 0.5) [self play_after:HOLD];
}
- (void)viewDidChangeEffectiveAppearance { [super viewDidChangeEffectiveAppearance]; [self dress]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; [self dress]; }
- (void)layout { [super layout]; [self dress]; }

#pragma mark Moving

- (void)run {
    if (!self.window) return;
    if (!beat) {
        beat = [self displayLinkWithTarget:self selector:@selector(turn:)];
        [beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
    if (beat.paused || !last) last = CACurrentMediaTime();
    beat.paused = NO;
}

- (void)turn:(CADisplayLink *)link {
    const CFTimeInterval now = CACurrentMediaTime();
    const double dt = fmin(0.05, now - last);
    last = now;
    while (play && next < play.count && now - began >= [play[next][0] doubleValue]) [self act:play[next++][1]];
    if (play && next >= play.count) play = nil;
    bool moves = false;
    for (int i = 0; i < MOVING; i++) moves |= step(&move[i], dt);
    for (int i = 0; i < ROWS; i++) moves |= step(&there[i], dt);
    [self draw_all];
    if (!moves && !play) link.paused = YES;
}

#pragma mark Drawing

static CATextLayer *say(CATextLayer *t, NSString *text, CGFloat pt, int role, NSColor *ink, CGFloat scale) {
    t.string = [[NSAttributedString alloc] initWithString:text attributes:@{ NSFontAttributeName: bloodcast_font(pt, role), NSForegroundColorAttributeName: ink }];
    t.contentsScale = scale;
    t.truncationMode = kCATruncationEnd;
    t.alignmentMode = bloodcast_from_right() ? kCAAlignmentRight : kCAAlignmentLeft;
    return t;
}
static void put_sign(CALayer *l, NSString *name, NSColor *ink, CGFloat side, CGFloat scale) {
    NSImage *of = bloodcast_icon_named(name);
    if (!of) { l.contents = nil; return; }
    NSImage *drawn = [NSImage imageWithSize:NSMakeSize(side, side) flipped:NO drawingHandler:^BOOL(NSRect r) {
        [of drawInRect:r];
        [ink set];
        NSRectFillUsingOperation(r, NSCompositingOperationSourceIn);
        return YES;
    }];
    l.contentsScale = scale;
    l.contents = [drawn layerContentsForContentsScale:scale];
}

static NSColor *color_of(NSString *hex) {
    const unsigned long c = strtoul([hex substringFromIndex:1].UTF8String, NULL, 16);
    return [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:1];
}

- (CGFloat)sharp { return self.window.backingScaleFactor > 0 ? self.window.backingScaleFactor : 2; }
- (CGFloat)scale { return fmin(0.6, (self.bounds.size.width - 40) / WIDE); }

// Everything that stays the same while it moves: the colors, the words and the signs.
- (void)dress {
    if (!style || !(self.bounds.size.width > 0)) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    dark = is_dark(self.effectiveAppearance);
    const bool more = bloodcast_more_contrast();
    const CGFloat k = [self scale], px = [self sharp];
    NSColor *(^ink)(CGFloat) = ^(CGFloat a) { return [NSColor colorWithWhite:self->dark ? 1 : 0 alpha:more ? fmin(1, a * 1.6) : a]; };
    back.frame = self.bounds;
    back.contentsGravity = kCAGravityResizeAspectFill;
    const CGFloat solid = more ? 1 : self.plays ? 0.86 : 0.9;
    plate.fillColor = (dark ? [NSColor colorWithSRGBRed:0.045 green:0.035 blue:0.04 alpha:solid] : [NSColor colorWithSRGBRed:0.972 green:0.968 blue:0.972 alpha:solid]).CGColor;
    plate.strokeColor = more ? ink(1).CGColor : [NSColor colorWithWhite:1 alpha:dark ? 0.22 : 0.8].CGColor;
    plate.lineWidth = more ? 1 : 0.5;
    cut.fillColor = NSColor.blackColor.CGColor;
    light.backgroundColor = ink(0.09).CGColor;
    light.cornerRadius = 9 * k;
    say(hint, hint_full, 20 * k, TYPE_TEXT, ink(dark ? 0.36 : 0.4), px);
    say(word, types, 20 * k, TYPE_TEXT, ink(0.92), px).truncationMode = kCATruncationNone;
    word.masksToBounds = YES;
    caret.backgroundColor = NSColor.controlAccentColor.CGColor;
    put_sign(sign, mark_name, ink(0.7), 20 * k, px);
    put_sign(cross, @"cross", ink(0.7), 20 * k, px);
    for (NSUInteger i = 0; i < VIEWS; i++) {
        const bool any = 2 * i + 1 < seen_views.count;
        put_sign(views[i], any ? seen_views[2 * i] : @"", ink(0.7), 20 * k, px);
        put_sign(signs[i], any ? seen_views[2 * i] : @"", ink(0.8), 16 * k, px);
        say(names[i], any ? seen_views[2 * i + 1] : @"", 13 * k, TYPE_TITLE, ink(0.86), px);
    }
    for (NSUInteger i = 0; i < filled; i++) {
        BloodcastSampleRow *r = rows[i];
        NSString *what = r.said[0];
        say(r.name, r.said[1], 14.5 * k, TYPE_TITLE, ink(0.9), px);
        say(r.note, r.said[2], 13 * k, TYPE_TEXT, ink(0.5), px).alignmentMode = bloodcast_from_right() ? kCAAlignmentLeft : kCAAlignmentRight;
        r.tile.cornerRadius = 6.5 * k;
        r.tile.cornerCurve = kCACornerCurveContinuous;
        r.tile.backgroundColor = ink(0.1).CGColor;
        r.tile.contents = nil;
        r.tile.contentsGravity = kCAGravityResizeAspectFill;
        if ([what isEqualToString:@"sunset"]) r.tile.contents = back.contents;
        else if ([what hasPrefix:@"#"]) r.tile.backgroundColor = color_of(what).CGColor;
        else if ([what hasPrefix:@"/"]) {
            r.tile.backgroundColor = nil;
            __weak CALayer *tile = r.tile;
            bloodcast_file_icon(what, 26 * k, px, ^(NSImage *i) { if (!i) return; [CATransaction begin]; [CATransaction setDisableActions:YES]; tile.contentsScale = px; tile.contents = [i layerContentsForContentsScale:px]; [CATransaction commit]; });
        }
        put_sign(r.sign, [what hasPrefix:@"#"] || [what hasPrefix:@"/"] ? @"" : what, ink(0.8), 16 * k, px);
    }
    NSCursor *arrow = NSCursor.arrowCursor;
    pointer.contents = [arrow.image layerContentsForContentsScale:px];
    pointer.bounds = CGRectMake(0, 0, arrow.image.size.width, arrow.image.size.height);
    pointer.anchorPoint = CGPointMake(arrow.hotSpot.x / arrow.image.size.width, 1 - arrow.hotSpot.y / arrow.image.size.height);
    [CATransaction commit];
    [self draw_all];
}

- (void)draw_all {
    if (!style || !(self.bounds.size.width > 0)) return;
    const CGFloat k = [self scale], all_w = WIDE * k, x0 = round((self.bounds.size.width - all_w) / 2), top = self.bounds.size.height - EDGE, px = [self sharp];
    const bool right = bloodcast_from_right(), few = move[BUBBLES].is > 0.001;
    // First they melt, then it unfolds.
    const double open = move[OPEN].is, melted = few ? part(open / MELT) : 1, unfolded = few ? fmax(0, (open - MELT) / (1 - MELT)) : open, n = move[BUBBLES].is;
    // The window has its size. A picture of rows is as high as they are.
    double low_row = 0;
    for (NSUInteger i = 0; i < filled; i++) low_row += there[i].is * ROW;
    const CGFloat tall = (HEAD + (self.plays ? TALL - HEAD : low_row + 8 * part(low_row / ROW)) * unfolded) * k, d = HEAD * k, radius = d / 2 + (PANEL * k - d / 2) * part(unfolded);
    CGFloat widest = 0;
    for (int i = 0; i < VIEWS; i++) widest = fmax(widest, ceil(names[i].preferredFrameSize.width));
    const double drop = move[DROP].is, side = part(drop);
    const CGFloat full = WORDS * k + widest + INSET * k, low = d + (VIEWS * DROP_ROW + DROP_EDGE) * k * fmax(0, drop), across = d + (full - d) * side * (2 - side);
    const float hung[4] = { drop > 0.004 ? (float)across : 0, (float)low, (float)(d / 2), (float)fmin(d / 2, fmax(0, low - tall - d / 2)) };
    // How far the last bubble has come out of what is before it.
    const double out = n - ceil(n) + 1;
    // How wide the bar is and how far they melt, and then where each begins and how wide it is.
    float wide[2 + 2 * VIEWS] = { (float)(melted < 1 ? (WIDE - n * STEP) * k : all_w), (float)(k * fmax(26 * part(melted * 3), 64 * out * (1 - out))) };
    int count = 0;
    if (melted < 1) for (; count < VIEWS && count < n; count++) {
        wide[2 + 2 * count] = (float)((fmin(WIDE - HEAD, WIDE - n * STEP + count * STEP + 8) - STEP * melted) * k);
        wide[3 + 2 * count] = (float)((HEAD + STEP * melted) * k);
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    inner.frame = CGRectMake(x0, 0, all_w, self.bounds.size.height);
    plate.frame = cut.frame = inner.frame;
    cut.frame = inner.bounds;
    CGPathRef rim = bloodcast_rim(CGRectMake(right ? all_w - wide[0] : 0, top - tall, wide[0], tall), radius, hung, wide, count, all_w);
    // One line around all of it, and none where its parts overlap.
    CGPathRef whole = CGPathCreateCopyByNormalizing(rim, false);
    plate.path = plate.shadowPath = cut.path = whole;
    CGPathRelease(whole);
    CGPathRelease(rim);
    // From the left as it is read, or from the right.
    CGRect (^at)(CGFloat, CGFloat, CGFloat, CGFloat) = ^(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { return CGRectMake(round((right ? all_w - x - w : x) * px) / px, round((top - y - h) * px) / px, w, h); };
    const CGFloat s = 20 * k, lead = (INSET + 1) * k, words = WORDS * k, high = ceil(word.preferredFrameSize.height), mid = (d - high) / 2;
    sign.frame = cross.frame = at(lead - 2.5 * k, (d - s) / 2, s, s);
    cross.opacity = (float)part(2 * move[CROSS].is - 1);
    sign.opacity = (float)part(1 - 2 * move[CROSS].is);
    const CGFloat room = wide[0] - words - INSET * k;
    // A bar too short for all of it says less.
    NSString *now = [hint_full sizeWithAttributes:@{ NSFontAttributeName: bloodcast_font(20 * k, TYPE_TEXT) }].width > (WIDE - move[BUBBLES].to * STEP) * k - words - INSET * k ? hint_short : hint_full;
    if (![[hint.string string] isEqualToString:now]) hint.string = [[NSAttributedString alloc] initWithString:now attributes:[hint.string attributesAtIndex:0 effectiveRange:NULL]];
    hint.hidden = typed > 0;
    hint.frame = at(words, mid, fmax(0, room), high);
    word.hidden = typed == 0;
    const CGFloat letters = typed ? ceil([[word.string attributedSubstringFromRange:NSMakeRange(0, typed)] size].width) : 0;
    word.frame = at(words, mid, letters, high);
    caret.frame = at(words + letters, (d - 22 * k) / 2, 1, 22 * k);
    const double shown = part(1 - drop * 3) * part(unfolded * 2);
    CGFloat y = d + 4 * k;
    for (NSUInteger i = 0; i < ROWS; i++) {
        BloodcastSampleRow *r = rows[i];
        const double in = i < filled ? part(there[i].is) : 0;
        r.all.hidden = in <= 0;
        if (in <= 0) continue;
        const CGFloat h = 34 * k, tile = 26 * k, g = 16 * k, note = fmin(ceil(r.note.preferredFrameSize.width) + 1, 0.4 * all_w), nh = ceil(r.name.preferredFrameSize.height), th = ceil(r.note.preferredFrameSize.height);
        r.all.frame = at(0, y, all_w, h);
        r.all.opacity = (float)(shown * part(2 * in - 1));
        CGRect (^put)(CGFloat, CGFloat, CGFloat) = ^(CGFloat x, CGFloat w, CGFloat high) { return CGRectMake(round((right ? all_w - x - w : x) * px) / px, round((h - high) / 2 * px) / px, w, high); };
        r.tile.frame = put(INSET * k - 2 * k, tile, tile);
        r.sign.frame = put(INSET * k + 3 * k, g, g);
        r.name.frame = put(WORDS * k + 2 * k, all_w - (WORDS + INSET + 14) * k - note, nh);
        r.note.frame = put(all_w - INSET * k - note, note, th);
        y += ROW * k * in;
    }
    light.frame = at(17 * k, d + 4 * k, all_w - 34 * k, 34 * k);
    light.opacity = (float)(shown * (self.plays ? 1 : part(low_row / ROW)));
    for (int i = 0; i < VIEWS; i++) {
        const CGFloat y = d + i * DROP_ROW * k, h = ceil(names[i].preferredFrameSize.height), g = 16 * k;
        const double seen = part((low - y - DROP_ROW * k + 14 * k) / (14 * k)) * (move[DROP].to > 0 ? 1 : drop * drop * drop);
        signs[i].frame = at(INSET * k, y + (DROP_ROW * k - g) / 2, g, g);
        names[i].frame = at(words, y + (DROP_ROW * k - h) / 2, widest + 2, h);
        signs[i].opacity = (float)seen;
        names[i].opacity = (float)(seen * part((across - words - names[i].preferredFrameSize.width) / (14 * k)));
        // The sign in a bubble keeps its distance from the end of it.
        views[i].hidden = i >= count;
        if (i < count) {
            const CGFloat bx = wide[2 + 2 * i] + wide[3 + 2 * i] - d / 2 - s / 2;
            views[i].frame = at(bx, (d - s) / 2, s, s);
            views[i].opacity = (float)(part(1 - melted * 3) * (i == count - 1 ? part(2 * out - 1) : 1));
        }
    }
    pointer.position = CGPointMake(right ? x0 + all_w - move[HAND_X].is * k : x0 + move[HAND_X].is * k, top - move[HAND_Y].is * k);
    pointer.opacity = (float)part(move[POINTER].is);
    [CATransaction commit];
}
@end
