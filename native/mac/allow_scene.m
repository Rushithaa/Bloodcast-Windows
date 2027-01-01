// The pictures in the guide to a permission: a pointer that does what is to be done next, on a small copy of the page.
#import "allow.h"

#define ROUND 4.4

// Fades and moves that begin again after `ROUND` seconds, all at once.
static void turn(CALayer *l, NSString *path, NSArray *times, NSArray *values) {
    if (bloodcast_less_motion()) { [l setValue:values[values.count / 2] forKeyPath:path]; return; }
    CAKeyframeAnimation *a = [CAKeyframeAnimation animationWithKeyPath:path];
    NSMutableArray *ease = [NSMutableArray array];
    for (NSUInteger i = 1; i < times.count; i++) [ease addObject:[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut]];
    a.keyTimes = times, a.values = values, a.timingFunctions = ease;
    a.duration = ROUND, a.repeatCount = HUGE_VALF, a.removedOnCompletion = NO;
    [l addAnimation:a forKey:path];
}

// Comes in once, as if on a spring.
static void spring_in(CALayer *l, NSString *path, double from, double after) {
    if (bloodcast_less_motion()) return;
    CASpringAnimation *a = [CASpringAnimation animationWithKeyPath:path];
    a.fromValue = @(from), a.stiffness = 260, a.damping = 17;
    a.duration = a.settlingDuration, a.beginTime = CACurrentMediaTime() + after, a.fillMode = kCAFillModeBackwards;
    [l addAnimation:a forKey:path];
}

CGFloat bloodcast_fits(NSString *words, CGFloat pt, int role, CGFloat wide) {
    const CGFloat is = ceil([words sizeWithAttributes:@{NSFontAttributeName: bloodcast_font(pt, role)}].width);
    return is > wide ? MAX(pt * 0.8, floor(pt * wide / is * 10) / 10) : pt;
}

@implementation BloodcastScene {
    CALayer *_page;
    int _step, _oks;
    bool _by_hand, _switches, _shown;
}
- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    self.wantsLayer = YES;
    self.layer.cornerRadius = 14, self.layer.cornerCurve = kCACornerCurveContinuous, self.layer.masksToBounds = YES;
    // The words above it say the same.
    self.accessibilityElement = NO;
    return self;
}
- (void)viewDidChangeEffectiveAppearance { [super viewDidChangeEffectiveAppearance]; if (_shown) [self draw]; }
- (void)show:(int)step by_hand:(bool)by_hand switches:(bool)switches {
    if (_shown && step == _step && by_hand == _by_hand && switches == _switches) return;
    _step = step, _by_hand = by_hand, _switches = switches, _shown = true;
    [self draw];
}

- (void)open:(int)oks {
    if (oks == _oks) return;
    _oks = oks;
    if (_shown && _step == STEP_OKS) [self draw];
}

#pragma mark Parts

// Counted from the top, and from the right in a language that is written from there.
- (CGRect)at:(CGRect)r { return CGRectMake(bloodcast_from_right() ? self.bounds.size.width - CGRectGetMaxX(r) : r.origin.x, self.bounds.size.height - CGRectGetMaxY(r), r.size.width, r.size.height); }
- (NSColor *)ink:(CGFloat)a { if (bloodcast_more_contrast()) a = fmin(1, a * 1.6); return [NSColor colorWithWhite:is_dark(self.effectiveAppearance) ? 1 : 0 alpha:a]; }
- (NSColor *)sheet { return is_dark(self.effectiveAppearance) ? [NSColor colorWithSRGBRed:0.2 green:0.19 blue:0.2 alpha:1] : NSColor.whiteColor; }

- (CALayer *)box:(CGRect)r color:(NSColor *)c round:(CGFloat)round on:(CALayer *)on {
    CALayer *l = [CALayer layer];
    l.frame = [self at:r], l.backgroundColor = c.CGColor, l.cornerRadius = round, l.cornerCurve = kCACornerCurveContinuous;
    [on addSublayer:l];
    return l;
}
- (CATextLayer *)words:(NSString *)words in:(CGRect)r pt:(CGFloat)pt role:(int)role color:(NSColor *)c on:(CALayer *)on {
    CATextLayer *t = [CATextLayer layer];
    pt = bloodcast_fits(words, pt, role, r.size.width);
    t.frame = [self at:r], t.font = (__bridge CFTypeRef)bloodcast_font(pt, role), t.fontSize = pt, t.string = words ?: @"";
    t.foregroundColor = c.CGColor, t.contentsScale = self.window.backingScaleFactor ?: 2, t.truncationMode = kCATruncationEnd;
    t.alignmentMode = bloodcast_from_right() ? kCAAlignmentRight : kCAAlignmentLeft;
    [on addSublayer:t];
    return t;
}
- (CALayer *)picture:(NSImage *)i in:(CGRect)r on:(CALayer *)on {
    CALayer *l = [CALayer layer];
    l.frame = [self at:r], l.contentsGravity = kCAGravityResizeAspect;
    l.contents = [i layerContentsForContentsScale:self.window.backingScaleFactor ?: 2];
    [on addSublayer:l];
    return l;
}
- (CALayer *)sign:(NSString *)name pt:(CGFloat)pt color:(NSColor *)c in:(CGRect)r on:(CALayer *)on {
    NSImageSymbolConfiguration *how = [[NSImageSymbolConfiguration configurationWithPointSize:pt weight:NSFontWeightSemibold] configurationByApplyingConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[c]]];
    CALayer *l = [self picture:[[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil] imageWithSymbolConfiguration:how] in:r on:on];
    l.contentsGravity = kCAGravityCenter, l.contentsScale = self.window.backingScaleFactor ?: 2;
    return l;
}
- (NSImage *)icon { return [NSWorkspace.sharedWorkspace iconForFile:NSBundle.mainBundle.bundlePath]; }

// Some other app in the list.
- (void)other:(CGFloat)y on:(CALayer *)on wide:(CGFloat)w {
    [self box:CGRectMake(12, y, 16, 16) color:[self ink:0.12] round:4.5 on:on];
    [self box:CGRectMake(36, y + 5, w, 6) color:[self ink:0.12] round:3 on:on];
}

// The pointer, with its tip on each of `stops`, which it presses where `press` says so.
- (void)pointer:(NSArray<NSValue *> *)stops times:(NSArray *)times press:(NSArray<NSNumber *> *)press on:(CALayer *)on {
    NSCursor *arrow = NSCursor.arrowCursor;
    const NSSize size = arrow.image.size;
    const NSPoint tip = arrow.hotSpot;
    CALayer *l = [self picture:arrow.image in:CGRectMake(0, 0, size.width, size.height) on:on];
    // It turns and shrinks about its tip.
    l.anchorPoint = CGPointMake(tip.x / size.width, 1 - tip.y / size.height);
    NSMutableArray *where = [NSMutableArray array], *large = [NSMutableArray array], *seen = [NSMutableArray array];
    for (NSUInteger i = 0; i < stops.count; i++) {
        const CGRect to = [self at:(CGRect){stops[i].pointValue, CGSizeZero}];
        [where addObject:[NSValue valueWithPoint:to.origin]];
        [large addObject:@(press[i].boolValue ? 0.8 : 1.0)];
        [seen addObject:@(i == 0 || i + 1 == stops.count ? 0.0 : 1.0)];
    }
    l.position = [where[where.count / 2] pointValue];
    turn(l, @"position", times, where);
    turn(l, @"transform.scale", times, large);
    turn(l, @"opacity", times, seen);
}

#pragma mark The steps

// The paper of a list or a sheet, which begins above the picture and ends at `y`.
- (void)paper:(CGFloat)y on:(CALayer *)on {
    CALayer *l = [self box:CGRectMake(14, -14, self.bounds.size.width - 28, y + 14) color:self.sheet round:10 on:on];
    l.shadowOpacity = 0.08, l.shadowRadius = 5, l.shadowOffset = CGSizeZero;
}
// The end of a list at `y`, with one row in `rows`. Returns what is behind its +.
- (CALayer *)bar:(CGFloat)y lit:(CGFloat)lit rows:(CALayer *)rows on:(CALayer *)on {
    [self paper:y on:on];
    rows.frame = on.bounds;
    [on addSublayer:rows];
    CALayer *shift = [CALayer layer];
    shift.frame = CGRectOffset(on.bounds, bloodcast_from_right() ? -14 : 14, 0);
    [rows addSublayer:shift];
    [self other:y - 44 on:shift wide:92];
    [self box:CGRectMake(14, y - 23, self.bounds.size.width - 28, 0.5) color:[self ink:0.12] round:0 on:on];
    CALayer *spot = [self box:CGRectMake(21, y - 20.5, 20, 18) color:[NSColor.controlAccentColor colorWithAlphaComponent:lit] round:6 on:on];
    [self sign:@"plus" pt:11 color:[self ink:0.85] in:CGRectMake(21, y - 20.5, 20, 18) on:on];
    [self sign:@"minus" pt:11 color:[self ink:0.25] in:CGRectMake(45, y - 20.5, 20, 18) on:on];
    return spot;
}

// The end of the list with its +, and the menu that this opens.
- (void)draw_plus:(bool)open on:(CALayer *)on {
    NSColor *accent = NSColor.controlAccentColor;
    CALayer *spot = [self bar:48 lit:open ? 0.22 : 0.3 rows:[CALayer layer] on:on];

    CALayer *menu = [CALayer layer];
    menu.frame = on.bounds;
    [on addSublayer:menu];
    CALayer *paper = [self box:CGRectMake(24, 49, 212, 48) color:self.sheet round:9 on:menu];
    paper.shadowOpacity = 0.28, paper.shadowRadius = 9, paper.shadowOffset = CGSizeMake(0, -3);
    paper.borderWidth = 0.5, paper.borderColor = [self ink:0.12].CGColor;
    [self words:bloodcast_apple_word(@"ACCESSIBILITY_ADD_MENU_RECENTLY_REQUESTED") in:CGRectMake(34, 53, 192, 13) pt:10 role:TYPE_TITLE color:[self ink:0.5] on:menu];
    CALayer *lit = [self box:CGRectMake(29, 69, 202, 23) color:accent round:6 on:menu];
    [self picture:self.icon in:CGRectMake(35, 72, 17, 17) on:menu];
    CATextLayer *plain = [self words:@"Bloodcast" in:CGRectMake(58, 72.5, 160, 16) pt:12.5 role:TYPE_TITLE color:[self ink:0.88] on:menu];
    CATextLayer *bright = [self words:@"Bloodcast" in:CGRectMake(58, 72.5, 160, 16) pt:12.5 role:TYPE_TITLE color:bloodcast_on_accent() on:menu];

    NSArray *times = @[@0, @0.14, @0.34, @0.38, @0.42, @0.6, @0.7, @0.74, @0.78, @0.9, @1];
    if (open) {
        turn(lit, @"opacity", times, @[@0, @0, @0, @0.6, @1, @1, @1, @0.7, @1, @0, @0]);
        turn(bright, @"opacity", times, @[@0, @0, @0, @0.6, @1, @1, @1, @1, @1, @0, @0]);
        turn(plain, @"opacity", times, @[@1, @1, @1, @0.4, @0, @0, @0, @0, @0, @1, @1]);
        [self pointer:@[@(NSMakePoint(262, 40)), @(NSMakePoint(262, 40)), @(NSMakePoint(170, 82)), @(NSMakePoint(150, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82)), @(NSMakePoint(146, 82))] times:times press:@[@0, @0, @0, @0, @0, @0, @0, @1, @0, @0, @0] on:on];
        return;
    }
    turn(spot, @"opacity", times, @[@0.4, @0.4, @0.9, @1, @1, @0.8, @0.8, @0.8, @0.8, @0.4, @0.4]);
    turn(menu, @"opacity", times, @[@0, @0, @0, @0, @1, @1, @1, @1, @1, @0, @0]);
    turn(lit, @"opacity", times, @[@0, @0, @0, @0, @0, @0.4, @1, @0.7, @1, @1, @0]);
    turn(bright, @"opacity", times, @[@0, @0, @0, @0, @0, @0.4, @1, @1, @1, @1, @0]);
    turn(plain, @"opacity", times, @[@1, @1, @1, @1, @1, @0.6, @0, @0, @0, @0, @1]);
    [self pointer:@[@(NSMakePoint(150, 84)), @(NSMakePoint(150, 84)), @(NSMakePoint(32, 38)), @(NSMakePoint(31, 37)), @(NSMakePoint(31, 37)), @(NSMakePoint(126, 80)), @(NSMakePoint(128, 82)), @(NSMakePoint(128, 82)), @(NSMakePoint(128, 82)), @(NSMakePoint(128, 82)), @(NSMakePoint(128, 82))] times:times press:@[@0, @0, @0, @1, @0, @0, @0, @1, @0, @0, @0] on:on];
}

// Bloodcast in the list, and its switch.
- (void)draw_switch:(CALayer *)on {
    const CGFloat w = self.bounds.size.width;
    [self paper:118 on:on];
    CALayer *shift = [CALayer layer];
    shift.frame = CGRectOffset(on.bounds, bloodcast_from_right() ? -14 : 14, 0);
    [on addSublayer:shift];
    [self other:7 on:shift wide:92];
    [self other:80 on:shift wide:68];
    for (NSNumber *y in @[@30, @73]) [self box:CGRectMake(26, y.doubleValue, w - 52, 0.5) color:[self ink:0.1] round:0 on:on];
    [self picture:self.icon in:CGRectMake(23, 39, 25, 25) on:on];
    [self words:@"Bloodcast" in:CGRectMake(57, 43, 160, 18) pt:13 role:TYPE_TITLE color:[self ink:0.88] on:on];
    const CGFloat x = w - 66;
    [self box:CGRectMake(x, 41, 38, 20) color:[self ink:0.16] round:10 on:on];
    CALayer *green = [self box:CGRectMake(x, 41, 38, 20) color:NSColor.controlAccentColor round:10 on:on];
    CALayer *knob = [self box:CGRectMake(x + 2, 43, 21, 16) color:NSColor.whiteColor round:8 on:on];
    knob.shadowOpacity = 0.2, knob.shadowRadius = 1.5, knob.shadowOffset = CGSizeMake(0, -0.5);
    NSArray *times = @[@0, @0.16, @0.42, @0.46, @0.52, @0.84, @0.94, @1];
    const CGFloat over = bloodcast_from_right() ? -13 : 13;
    turn(green, @"opacity", times, @[@0, @0, @0, @0.1, @1, @1, @0, @0]);
    turn(knob, @"transform.translation.x", times, @[@0, @0, @0, @(over * 0.1), @(over), @(over), @0, @0]);
    [self pointer:@[@(NSMakePoint(w - 150, 88)), @(NSMakePoint(w - 150, 88)), @(NSMakePoint(w - 46, 52)), @(NSMakePoint(w - 46, 52)), @(NSMakePoint(w - 46, 52)), @(NSMakePoint(w - 46, 52)), @(NSMakePoint(w - 46, 52)), @(NSMakePoint(w - 46, 52))] times:times press:@[@0, @0, @0, @1, @0, @0, @0, @0] on:on];
}

// What the two buttons of macOS mean. Which one is right is for the user to say.
- (void)draw_choice:(CALayer *)on {
    const CGFloat w = self.bounds.size.width;
    NSArray *all = @[@[@"square.grid.2x2.fill", bloodcast_apple_word(@"ACCESSIBILITY_ADD_CHOOSE_APPS") ?: @"", [W(@"Only the apps you pick. Set them to “{1}”") stringByReplacingOccurrencesOfString:@"{1}" withString:bloodcast_apple_word(@"ACCESSIBILITY_DESTINATION_ALLOWED") ?: @""]],
                     @[@"macwindow.on.rectangle", bloodcast_apple_word(@"ACCESSIBILITY_ADD_BYPASS") ?: @"", W(@"Every app. Click each red button to the end")]];
    for (NSUInteger i = 0; i < 2; i++) {
        const CGFloat y = 6 + 46.5 * (CGFloat)i;
        CALayer *row = [CALayer layer];
        row.frame = on.bounds;
        [on addSublayer:row];
        [self box:CGRectMake(8, y, w - 16, 43) color:self.sheet round:10 on:row];
        [self sign:all[i][0] pt:15 color:NSColor.controlAccentColor in:CGRectMake(14, y + 8, 30, 27) on:row];
        [self words:all[i][1] in:CGRectMake(52, y + 5.5, w - 74, 17) pt:12.5 role:TYPE_LABEL color:[self ink:0.88] on:row];
        [self words:all[i][2] in:CGRectMake(52, y + 22, w - 74, 15) pt:11 role:TYPE_NOTE color:[self ink:0.6] on:row];
        spring_in(row, @"transform.translation.y", -26, 0.07 * (double)i);
    }
}

// One app comes into the list of those that Bloodcast may control.
- (void)draw_apps:(CALayer *)on {
    const CGFloat w = self.bounds.size.width;
    CALayer *rows = [CALayer layer], *spot = [self bar:74 lit:0.3 rows:rows on:on];
    CATextLayer *always = [self words:[bloodcast_apple_word(@"ACCESSIBILITY_DESTINATION_ALLOWED") ?: @"" stringByAppendingString:@" ⌄"] in:CGRectMake(w - 146, 30, 120, 16) pt:12 role:TYPE_LABEL color:NSColor.controlAccentColor on:rows];
    always.alignmentMode = bloodcast_from_right() ? kCAAlignmentLeft : kCAAlignmentRight;
    NSArray *times = @[@0, @0.12, @0.3, @0.35, @0.4, @0.5, @0.9, @1];
    turn(spot, @"opacity", times, @[@0.4, @0.4, @0.9, @1, @1, @0.6, @0.4, @0.4]);
    turn(rows, @"opacity", times, @[@0, @0, @0, @0, @1, @1, @1, @0]);
    [self pointer:@[@(NSMakePoint(150, 92)), @(NSMakePoint(150, 92)), @(NSMakePoint(32, 64)), @(NSMakePoint(31, 63)), @(NSMakePoint(31, 63)), @(NSMakePoint(w - 60, 42)), @(NSMakePoint(w - 40, 41)), @(NSMakePoint(w - 40, 41))] times:times press:@[@0, @0, @0, @1, @0, @0, @0, @0] on:on];
}

// One of the things to agree to: a lock, some words, and its button. `now` it opens.
- (void)agree:(CGFloat)y open:(bool)open now:(bool)now on:(CALayer *)on {
    const CGFloat w = self.bounds.size.width;
    NSColor *accent = NSColor.controlAccentColor;
    CALayer *lock = [self sign:open ? @"lock.open.fill" : @"lock.fill" pt:9.5 color:open ? accent : [self ink:0.45] in:CGRectMake(24, y, 18, 16) on:on];
    if (now) spring_in(lock, @"transform.scale", 0.3, 0);
    [self box:CGRectMake(50, y + 5.5, 120 + fmod(y * 7, 60), 5) color:[self ink:0.12] round:2.5 on:on];
    [self box:CGRectMake(w - 72, y + 1, 48, 14) color:[self ink:0.08] round:5 on:on];
    CATextLayer *t = [self words:bloodcast_apple_word(open ? @"BYPASS_APPROVAL_UNCONFIRM" : @"BYPASS_APPROVAL_OK") ?: @"OK" in:CGRectMake(w - 70, y + 2, 44, 12) pt:9 role:TYPE_LABEL color:open ? [self ink:0.5] : NSColor.systemRedColor on:on];
    t.alignmentMode = kCAAlignmentCenter;
}

// All that macOS wants an OK for. The pointer goes to those that are left.
- (void)draw_oks:(CALayer *)on {
    const CGFloat w = self.bounds.size.width;
    [self paper:118 on:on];
    for (int i = 0; i < ALLOW_OKS; i++) [self agree:4 + 19 * i open:i < _oks now:i == _oks - 1 on:on];
    const int left = ALLOW_OKS - _oks;
    if (left <= 0) return;
    NSMutableArray *stops = [NSMutableArray array], *times = [NSMutableArray array], *press = [NSMutableArray array];
    void (^stop)(double, double, bool) = ^(double t, double y, bool p) { [times addObject:@(t)], [stops addObject:@(NSMakePoint(w - 35, y + 2))], [press addObject:@(p)]; };
    const double each = 0.8 / left;
    stop(0, 12 + 19 * _oks, false);
    for (int i = 0; i < left; i++) {
        const double y = 13 + 19 * (_oks + i), t = 0.1 + each * i;
        stop(t, y, false), stop(t + each * 0.3, y, true), stop(t + each * 0.55, y, false);
    }
    stop(1, 13 + 19 * (ALLOW_OKS - 1), false);
    [self pointer:stops times:times press:press on:on];
}

// The end of that sheet, whose button has come alive.
- (void)draw_last:(CALayer *)on {
    [self paper:90 on:on];
    for (int i = 0; i < 2; i++) [self agree:4 + 19 * i open:true now:false on:on];
    [self box:CGRectMake(14, 47, self.bounds.size.width - 28, 0.5) color:[self ink:0.12] round:0 on:on];
    CALayer *key = [self box:CGRectMake(24, 56, 238, 24) color:[self ink:0.08] round:7 on:on];
    CATextLayer *t = [self words:bloodcast_apple_word(@"ACCESSIBILITY_BYPASS_ALLOW") ?: @"" in:CGRectMake(32, 60.5, 222, 16) pt:11.5 role:TYPE_LABEL color:NSColor.systemRedColor on:on];
    t.alignmentMode = kCAAlignmentCenter;
    NSArray *times = @[@0, @0.14, @0.42, @0.47, @0.53, @0.9, @1];
    turn(key, @"transform.scale", times, @[@1, @1, @1, @0.96, @1, @1, @1]);
    [self pointer:@[@(NSMakePoint(310, 88)), @(NSMakePoint(310, 88)), @(NSMakePoint(200, 72)), @(NSMakePoint(200, 72)), @(NSMakePoint(200, 72)), @(NSMakePoint(200, 72)), @(NSMakePoint(200, 72))] times:times press:@[@0, @0, @0, @1, @0, @0, @0] on:on];
}

- (void)draw_lock:(CALayer *)on {
    const CGFloat x = self.bounds.size.width / 2 - 30, y = self.bounds.size.height / 2 - 30;
    CALayer *ring = [self box:CGRectMake(x, y, 60, 60) color:[NSColor.controlAccentColor colorWithAlphaComponent:0.16] round:30 on:on];
    turn(ring, @"transform.scale", @[@0, @0.25, @0.5, @0.75, @1], @[@1, @1.16, @1, @1.16, @1]);
    spring_in([self sign:@"lock.fill" pt:27 color:NSColor.controlAccentColor in:CGRectMake(x, y, 60, 60) on:on], @"transform.scale", 0.5, 0);
}

// A tick that is written, and two rings that run off.
- (void)draw_done:(CALayer *)on {
    const CGFloat x = self.bounds.size.width / 2 - 28, y = self.bounds.size.height / 2 - 28;
    NSColor *accent = NSColor.controlAccentColor;
    for (int i = 0; i < 2 && !bloodcast_less_motion(); i++) {
        CALayer *ring = [self box:CGRectMake(x, y, 56, 56) color:NSColor.clearColor round:28 on:on];
        ring.borderWidth = 2, ring.borderColor = accent.CGColor, ring.opacity = 0;
        CABasicAnimation *grow = [CABasicAnimation animationWithKeyPath:@"transform.scale"], *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
        grow.fromValue = @1, grow.toValue = @(3.4 + i), fade.fromValue = @0.55, fade.toValue = @0;
        CAAnimationGroup *both = [CAAnimationGroup animation];
        both.animations = @[grow, fade], both.duration = 1, both.beginTime = CACurrentMediaTime() + 0.12 + 0.16 * i;
        both.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        [ring addAnimation:both forKey:@"off"];
    }
    spring_in([self box:CGRectMake(x, y, 56, 56) color:accent round:28 on:on], @"transform.scale", 0.2, 0);
    CAShapeLayer *tick = [CAShapeLayer layer];
    tick.frame = [self at:CGRectMake(x, y, 56, 56)];
    CGMutablePathRef p = CGPathCreateMutable();
    CGPathMoveToPoint(p, NULL, 16.5, 28), CGPathAddLineToPoint(p, NULL, 24.5, 19.5), CGPathAddLineToPoint(p, NULL, 40, 36.5);
    tick.path = p;
    CGPathRelease(p);
    tick.fillColor = nil, tick.strokeColor = bloodcast_on_accent().CGColor, tick.lineWidth = 5, tick.lineCap = kCALineCapRound, tick.lineJoin = kCALineJoinRound;
    [on addSublayer:tick];
    if (bloodcast_less_motion()) return;
    CABasicAnimation *write = [CABasicAnimation animationWithKeyPath:@"strokeEnd"];
    write.fromValue = @0, write.duration = 0.32, write.beginTime = CACurrentMediaTime() + 0.16, write.fillMode = kCAFillModeBackwards;
    write.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    [tick addAnimation:write forKey:@"write"];
}

- (void)draw {
    CALayer *was = _page, *page = _page = [CALayer layer];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    page.frame = self.bounds;
    [self.layer addSublayer:page];
    [self.effectiveAppearance performAsCurrentDrawingAppearance:^{
        self.layer.backgroundColor = [self ink:is_dark(self.effectiveAppearance) ? 0.06 : 0.045].CGColor;
        switch (self->_step) {
            case STEP_DONE: [self draw_done:page]; break;
            case STEP_PASSWORD: [self draw_lock:page]; break;
            case STEP_SHEET: [self draw_choice:page]; break;
            case STEP_APPS: [self draw_apps:page]; break;
            case STEP_OKS: [self draw_oks:page]; break;
            case STEP_LAST: [self draw_last:page]; break;
            default: if (self->_by_hand) [self draw_plus:self->_step == STEP_MENU on:page]; else if (self->_switches) [self draw_switch:page];
        }
    }];
    [CATransaction commit];
    if (!was) return;
    // The old one goes as the new one comes.
    CABasicAnimation *come = [CABasicAnimation animationWithKeyPath:@"opacity"], *go = [CABasicAnimation animationWithKeyPath:@"opacity"];
    come.fromValue = @0, go.fromValue = @1, come.duration = go.duration = 0.22;
    [page addAnimation:come forKey:@"come"];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [CATransaction setCompletionBlock:^{ [was removeFromSuperlayer]; }];
    was.opacity = 0;
    [was addAnimation:go forKey:@"go"];
    [CATransaction commit];
}
@end
