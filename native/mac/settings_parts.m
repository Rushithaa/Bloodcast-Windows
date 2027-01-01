// What the settings window is made of: surfaces, keys, fields, menus and the rows of the Shortcuts page.
#import "settings.h"

@implementation BloodcastHalo
- (BOOL)wantsUpdateLayer { return YES; }
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
- (BOOL)isAccessibilityElement { return NO; }
- (void)updateLayer {
    BOOL dark = is_dark(self.effectiveAppearance), more = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast;
    NSColor *(^tone)(CGFloat) = ^(CGFloat a) { return [NSColor colorWithWhite:dark ? 1 : 0 alpha:a]; };
    self.layer.backgroundColor = self.soft && dark ? tone(0.05).CGColor : nil;
    self.layer.borderColor = tone(more ? 1 : self.soft ? 0.22 : 0.45).CGColor;
    self.layer.borderWidth = more ? 2 : self.soft ? 1 : 2;
    self.layer.cornerRadius = MIN(self.radius, self.bounds.size.height / 2);
}
@end

// The space bar is the only key whose name is a word.
NSString *cap_word(NSString *cap) { return [cap isEqualToString:@"Space"] ? W(@"Space") : cap; }

// `caps` with their names, as they are read.
NSString *said_caps(NSString *caps) {
    NSMutableArray<NSString *> *all = [NSMutableArray array];
    for (NSString *cap in [caps componentsSeparatedByString:@" "]) [all addObject:cap_word(cap)];
    return [all componentsJoinedByString:@" "];
}

@implementation BloodcastKeys
- (instancetype)initWithTarget:(NSString *)target {
    if (!(self = [super initWithFrame:NSZeroRect])) return nil;
    self.target_ = target;
    self.bezelStyle = NSBezelStylePush;
    self.focusRingType = NSFocusRingTypeNone;
    self.target = self;
    self.action = @selector(press:);
    self.translatesAutoresizingMaskIntoConstraints = NO;
    return self;
}
- (void)press:(id)sender {
    (void)sender;
    if (self.recording) tell(@"stop", @""); else tell([@"record:" stringByAppendingString:self.target_], @"");
}
- (void)show:(NSString *)caps recording:(BOOL)on name:(NSString *)name {
    self.caps = caps;
    BOOL was = self.recording;
    self.recording = on;
    BOOL empty = !on && !caps.length;
    self.bezelColor = on ? NSColor.controlAccentColor : nil;
    NSColor *ink = on ? bloodcast_on_accent() : empty ? NSColor.secondaryLabelColor : NSColor.controlTextColor;
    self.attributedTitle = [[NSAttributedString alloc] initWithString:on ? W(@"Type a Shortcut") : empty ? W(@"Record") : said_caps(caps)
        attributes:@{NSForegroundColorAttributeName: ink, NSFontAttributeName: bloodcast_font(NSFont.systemFontSize, empty || on ? TYPE_TEXT : TYPE_KEY)}];
    self.accessibilityLabel = [W(@"Shortcut for {1}") stringByReplacingOccurrencesOfString:@"{1}" withString:name ?: @""];
    self.accessibilityValue = on ? W(@"Recording, type a shortcut") : empty ? W(@"None") : said_caps(caps);
    if (on && !was) [self.window makeFirstResponder:self];
    // The shortcut of Bloodcast itself has a message once it is changed.
    if (on != was && self.window && (on || self.target_.length)) announce(self.window, self.accessibilityValue);
}
- (BOOL)acceptsFirstResponder { return self.recording || super.acceptsFirstResponder; }
- (BOOL)resignFirstResponder {
    if (self.recording) tell(@"stop", @"");
    return [super resignFirstResponder];
}
- (void)take:(NSEvent *)e {
    NSEventModifierFlags f = e.modifierFlags;
    // Tab goes on to the alias.
    if (e.keyCode == 48 && self.tab && !(f & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl))) { self.tab(); return; }
    int mods = (f & NSEventModifierFlagCommand ? 1 : 0) | (f & NSEventModifierFlagShift ? 2 : 0) | (f & NSEventModifierFlagOption ? 4 : 0) | (f & NSEventModifierFlagControl ? 8 : 0);
    // "Dvorak - QWERTY Command" has other letters while Command is held.
    NSString *base = [e charactersByApplyingModifiers:f & NSEventModifierFlagCommand].lowercaseString;
    if (!base.length) base = e.charactersIgnoringModifiers.lowercaseString;
    unichar ch = base.length ? [base characterAtIndex:0] : 0;
    // A Cyrillic or Greek layout types Latin letters with Command, and a French one digits with Shift.
    if (ch > 32 && ch != 127 && !(ch >= 0xF700 && ch <= 0xF8FF) && !is_plain(ch)) {
        NSEventModifierFlags with[] = {NSEventModifierFlagCommand, NSEventModifierFlagShift};
        for (int i = 0; i < 2; i++) {
            NSString *other = [e charactersByApplyingModifiers:with[i]].lowercaseString;
            if (other.length == 1 && is_plain([other characterAtIndex:0])) { ch = [other characterAtIndex:0]; break; }
        }
    }
    if (ch == 27) tell(@"stop", @"");
    else if (ch == 127 && mods == 0 && self.target_.length) tell(@"clear_keys", @"");
    else tell(@"chord", [NSString stringWithFormat:@"%d %d", mods, ch]);
}
- (void)keyDown:(NSEvent *)e {
    if (!self.recording) { [super keyDown:e]; return; }
    if (!e.isARepeat) [self take:e];
}
- (BOOL)performKeyEquivalent:(NSEvent *)e {
    if (!self.recording || e.type != NSEventTypeKeyDown) return [super performKeyEquivalent:e];
    if (!e.isARepeat) [self take:e];
    return YES;
}
@end

// A surface on the glass: a card of rows, the pane of the sidebar, the lit row of a menu, a key, and the chosen page, whose corners share their centers with its tile's.
@implementation BloodcastCard
+ (instancetype)with:(Face)face {
    BloodcastCard *c = [self new];
    c.wantsLayer = YES;
    c.face = face;
    c.translatesAutoresizingMaskIntoConstraints = NO;
    return c;
}
- (void)setHeld:(BOOL)held { if (_held != held) { _held = held; self.needsDisplay = YES; } }
- (void)setLit:(BOOL)lit { if (_lit != lit) { _lit = lit; self.needsDisplay = YES; } }
- (void)setFrameSize:(NSSize)size { [super setFrameSize:size]; self.needsDisplay = YES; }
- (BOOL)wantsUpdateLayer { return YES; }
- (NSView *)hitTest:(NSPoint)p { return self.face == FaceCard || self.face == FacePane ? [super hitTest:p] : nil; }
- (void)updateLayer {
    BOOL dark = is_dark(self.effectiveAppearance), more = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast;
    CGFloat fill = 0;
    switch (self.face) {
        case FaceCard: fill = dark ? 0.065 : 0.55; break;
        case FacePane: fill = dark ? 0.045 : 0.35; break;
        case FacePill: case FaceRow: fill = (dark ? 0.11 : 0.08) * (self.held ? 2.4 : self.lit ? 1.7 : 1); break;
        case FaceKey: fill = dark ? 0.13 : 0.75; break;
    }
    // White on the dark glass. On the light one cards and keys are lighter than it too, and only marks are dark.
    BOOL row = self.face == FaceRow, mark = self.face == FacePill || row, white = dark || !mark, round = self.face == FacePill || self.face == FaceKey;
    self.layer.backgroundColor = [NSColor colorWithWhite:white ? 1 : 0 alpha:self.solid ? 1 : fill].CGColor;
    self.layer.cornerRadius = row ? kIcon + (kRowH - kTile) / 2 : !round ? 18 : MIN(self.bounds.size.width, self.bounds.size.height) / 2;
    self.layer.cornerCurve = !round ? kCACornerCurveContinuous : kCACornerCurveCircular;
    self.layer.borderWidth = more ? 1 : mark || self.solid ? 0 : 0.5;
    self.layer.borderColor = more ? NSColor.labelColor.CGColor : [NSColor colorWithWhite:dark ? 1 : 0 alpha:dark ? 0.09 : 0.06].CGColor;
}
@end

@implementation BloodcastShade
- (void)viewDidChangeEffectiveAppearance { [super viewDidChangeEffectiveAppearance]; self.needsLayout = YES; }
- (void)layout {
    [super layout];
    if (!self.paint) [self.layer addSublayer:self.paint = [CAGradientLayer layer]];
    bloodcast_shade(self.paint, self.bounds, !is_dark(self.effectiveAppearance));
    // macOS makes its glass after this, and gives it its own numbers.
    __weak NSWindow *w = self.window;
    dispatch_async(dispatch_get_main_queue(), ^{ bloodcast_liquid(w); });
}
@end

// Holds what scrolls, and lets it fade out before the header and the bottom edge.
@implementation BloodcastFade
- (void)layout {
    [super layout];
    CGFloat h = self.bounds.size.height;
    if (h < 1) return;
    CAGradientLayer *m = (CAGradientLayer *)self.layer.mask ?: [CAGradientLayer layer];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    id on = (id)NSColor.blackColor.CGColor, off = (id)NSColor.clearColor.CGColor;
    m.colors = @[off, on, on, off];
    m.startPoint = CGPointMake(0.5, 0);
    m.endPoint = CGPointMake(0.5, 1);
    m.locations = @[@(2 / h), @(26 / h), @(1 - (kTop + 2) / h), @(1 - (kTop - 16) / h)];
    m.frame = self.bounds;
    self.layer.mask = m;
    [CATransaction commit];
}
@end

@implementation BloodcastSpring
+ (instancetype)on:(NSView *)v draw:(void (^)(void))draw done:(void (^)(void))done {
    BloodcastSpring *s = [self new];
    s.view = v;
    s.draw = draw;
    s.done = done;
    return s;
}
- (void)go:(CGFloat)goal {
    self.goal = goal;
    if (still()) { self.grown = goal; [self stop]; self.draw(); self.done(); return; }
    if (self.beat) return;
    self.last = 0;
    self.beat = [self.view displayLinkWithTarget:self selector:@selector(step:)];
    [self.beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)step:(CADisplayLink *)l {
    if (still()) { self.grown = self.goal; [self stop]; self.draw(); self.done(); return; }
    CGFloat dt = MIN(0.05, self.last ? l.timestamp - self.last : l.targetTimestamp - l.timestamp);
    self.last = l.timestamp;
    CGFloat stiff = self.goal > 0 ? 420 : 620, damp = self.goal > 0 ? 32 : 46;
    for (int i = 0; i < 8; i++) {
        self.speed += (stiff * (self.goal - self.grown) - damp * self.speed) * dt / 8;
        self.grown += self.speed * dt / 8;
    }
    BOOL there = fabs(self.goal - self.grown) < 0.004 && fabs(self.speed) < 0.05;
    if (there) { self.grown = self.goal; [self stop]; }
    self.draw();
    if (there) self.done();
}
- (void)stop {
    self.speed = 0;
    [self.beat invalidate];
    self.beat = nil;
}
@end

static const CGFloat kKey = 60, kKeyGap = 12, kStage = 640;
@implementation BloodcastLargeKeys
- (instancetype)initWithTarget:(NSString *)target {
    if (!(self = [super initWithTarget:target])) return nil;
    self.bordered = NO;
    self.title = @"";
    self.clipsToBounds = NO;
    self.faces = [NSMutableArray array];
    self.stage = [NSView new];
    self.glass = [NSView new];
    NSView *under = self.glass;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) if (!plain_glass()) {
        // Glass in here flows together where it is closer than this. The keys at rest are not.
        NSGlassEffectContainerView *c = [NSGlassEffectContainerView new];
        c.spacing = 9;
        c.contentView = self.glass;
        under = c;
    }
#endif
    under.frame = self.stage.bounds;
    under.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [self.stage addSubview:under];
    NSView *over = [[NSView alloc] initWithFrame:self.stage.bounds];
    over.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    over.layer = self.ink = [CAShapeLayer layer];
    over.wantsLayer = YES;
    [self.stage addSubview:over];
    self.stage.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:self.stage];
    self.wide = [self.widthAnchor constraintEqualToConstant:kKey];
    [NSLayoutConstraint activateConstraints:@[
        self.wide, [self.heightAnchor constraintEqualToConstant:kKey],
        [self.stage.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [self.stage.topAnchor constraintEqualToAnchor:self.topAnchor],
        [self.stage.widthAnchor constraintEqualToConstant:kStage], [self.stage.heightAnchor constraintEqualToConstant:kKey],
    ]];
    __weak BloodcastLargeKeys *k = self;
    self.spring = [BloodcastSpring on:self draw:^{ [k draw_at:k.spring.grown]; } done:^{ [k settle]; }];
    return self;
}
- (NSSize)intrinsicContentSize { return NSMakeSize(NSViewNoIntrinsicMetric, NSViewNoIntrinsicMetric); }
- (NSView *)hitTest:(NSPoint)p { return NSPointInRect([self convertPoint:p fromView:self.superview], self.bounds) ? self : nil; }
// The button itself is under its glass, so what is held shows on a layer over that.
- (void)drawRect:(NSRect)r {
    (void)r;
    CGMutablePathRef path = self.highlighted ? CGPathCreateMutable() : NULL;
    if (path) for (NSView *face in self.faces) CGPathAddRoundedRect(path, NULL, face.frame, kKey / 2, kKey / 2);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.ink.fillColor = [NSColor colorWithWhite:is_dark(self.effectiveAppearance) ? 1 : 0 alpha:0.10].CGColor;
    self.ink.path = path;
    [CATransaction commit];
    CGPathRelease(path);
}
- (NSView *)face {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) if (!plain_glass()) {
        NSGlassEffectView *g = [NSGlassEffectView new];
        g.style = NSGlassEffectViewStyleRegular;
        g.cornerRadius = kKey / 2;
        return g;
    }
#endif
    BloodcastCard *c = [BloodcastCard with:FaceKey];
    c.translatesAutoresizingMaskIntoConstraints = YES;
    c.solid = !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast;
    return c;
}
// Plain keys are solid, and thin only all together, so that none shows through another while they run together.
- (void)thin {
    BloodcastCard *c = (BloodcastCard *)self.faces.firstObject;
    if ([c isKindOfClass:BloodcastCard.class] && c.solid) self.glass.alphaValue = is_dark(self.effectiveAppearance) ? 0.13 : 0.75;
}
- (void)viewDidChangeEffectiveAppearance { [super viewDidChangeEffectiveAppearance]; [self thin]; }
- (void)draw_at:(CGFloat)g {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    NSUInteger n = self.from.count, m = self.to.count;
    for (NSUInteger i = 0; i < self.faces.count; i++) {
        NSRect a = self.from[MIN(i, n - 1)].rectValue, b = self.to[MIN(i, m - 1)].rectValue;
        self.faces[i].frame = NSMakeRect(a.origin.x + (b.origin.x - a.origin.x) * g, 0, a.size.width + (b.size.width - a.size.width) * g, kKey);
    }
    for (NSUInteger i = 0; i < self.old.count; i++) self.old[i].alphaValue = self.old_alpha[i].doubleValue * (1 - ramp(g, 0, 0.4));
    for (NSView *w in self.words) w.alphaValue = ramp(g, 0.45, 0.95);
    [CATransaction commit];
}
// What lies inside another by now can go without a change on screen.
- (void)settle {
    while (self.faces.count > self.to.count) { [self.faces.lastObject removeFromSuperview]; [self.faces removeLastObject]; }
    for (NSView *v in self.old) [v removeFromSuperview];
    self.old = nil;
}
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; if (!self.window && self.spring.beat) { [self.spring stop]; [self draw_at:1]; [self settle]; } }
- (void)show:(NSString *)caps recording:(BOOL)on name:(NSString *)name {
    [super show:caps recording:on name:name];
    self.attributedTitle = [[NSAttributedString alloc] initWithString:@""];
    self.bezelColor = nil;
    NSString *want = on ? @"" : caps;
    NSString *said = said_caps(want);
    if (self.drawn && [said isEqualToString:self.drawn]) return;
    BOOL first = !self.drawn;
    self.drawn = said;
    // It goes on from where it is, also in the middle of the last change.
    NSMutableArray *old = [NSMutableArray array], *seen = [NSMutableArray array], *at = [NSMutableArray array];
    for (NSView *v in [self.old ?: @[] arrayByAddingObjectsFromArray:self.words ?: @[]]) { [old addObject:v]; [seen addObject:@(v.alphaValue)]; }
    for (NSView *v in self.faces) [at addObject:[NSValue valueWithRect:v.frame]];
    self.old = old;
    self.old_alpha = seen;
    NSMutableArray *words = [NSMutableArray array], *to = [NSMutableArray array];
    CGFloat all = -kKeyGap;
    for (NSString *cap in want.length ? [want componentsSeparatedByString:@" "] : @[on ? W(@"Type a Shortcut") : W(@"Record")]) {
        BOOL one = cap.length < 2;
        NSTextField *t = label(cap_word(cap), one ? 26 : 17, TYPE_KEY, NSColor.labelColor);
        t.translatesAutoresizingMaskIntoConstraints = YES;
        [t sizeToFit];
        CGFloat w = one ? kKey : ceil(t.frame.size.width) + 72;
        [to addObject:[NSValue valueWithRect:NSMakeRect(all + kKeyGap, 0, w, kKey)]];
        all += kKeyGap + w;
        [words addObject:t];
        [self.stage addSubview:t];
    }
    for (NSUInteger i = 0; i < to.count; i++) {
        NSRect r = NSOffsetRect([to[i] rectValue], round((kStage - all) / 2), 0);
        to[i] = [NSValue valueWithRect:r];
        NSSize s = [words[i] frame].size;
        [words[i] setFrameOrigin:NSMakePoint(round(NSMidX(r) - s.width / 2), round((kKey - s.height) / 2))];
    }
    self.words = words;
    self.to = to;
    self.from = first ? to : at;
    while (self.faces.count < MAX(self.to.count, self.from.count)) { NSView *f = [self face]; [self.glass addSubview:f]; [self.faces addObject:f]; }
    self.wide.constant = all;
    [self.spring stop];
    self.spring.grown = 0;
    if (first) { [self thin]; [self draw_at:1]; [self settle]; return; }
    [self thin];
    [self draw_at:0];
    [self.spring go:1];
}
@end

@implementation BloodcastPlus
@end

#pragma mark Glass

// Glass of the shape that is asked for, or its look before macOS 26 and for who wants no glass.
NSView *glass_of(CGFloat radius) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) if (!plain_glass()) {
        NSGlassEffectView *g = [NSGlassEffectView new];
        g.style = NSGlassEffectViewStyleRegular;
        g.cornerRadius = radius;
        return g;
    }
#endif
    NSVisualEffectView *v = [NSVisualEffectView new];
    v.material = NSVisualEffectMaterialMenu;
    v.state = NSVisualEffectStateActive;
    v.wantsLayer = YES;
    v.layer.cornerRadius = radius;
    v.layer.cornerCurve = kCACornerCurveContinuous;
    v.layer.masksToBounds = YES;
    v.layer.borderWidth = 0.5;
    v.layer.borderColor = [NSColor colorWithWhite:0.5 alpha:0.4].CGColor;
    return v;
}

@implementation BloodcastWell
+ (instancetype)with:(NSTextField *)f high:(CGFloat)high {
    BloodcastWell *w = [self new];
    w.translatesAutoresizingMaskIntoConstraints = NO;
    w.field = f;
    f.alignment = near_side();
    f.font = bloodcast_font(13, TYPE_TEXT);
    f.bezeled = f.bordered = NO;
    f.drawsBackground = NO;
    f.backgroundColor = NSColor.clearColor;
    f.focusRingType = NSFocusRingTypeNone;
    f.translatesAutoresizingMaskIntoConstraints = NO;
    NSView *g = glass_of(high / 2);
    g.translatesAutoresizingMaskIntoConstraints = NO;
    [w addSubview:g];
    [w addSubview:f];
    [NSLayoutConstraint activateConstraints:@[
        [w.heightAnchor constraintEqualToConstant:high],
        [g.leadingAnchor constraintEqualToAnchor:w.leadingAnchor], [g.trailingAnchor constraintEqualToAnchor:w.trailingAnchor], [g.topAnchor constraintEqualToAnchor:w.topAnchor], [g.bottomAnchor constraintEqualToAnchor:w.bottomAnchor],
        [f.centerYAnchor constraintEqualToAnchor:w.centerYAnchor],
    ]];
    return w;
}
// A field to search in: a glass on the left, and what empties it on the right.
+ (instancetype)search:(NSTextField *)f {
    BloodcastWell *w = [self with:f high:30];
    f.accessibilitySubrole = NSAccessibilitySearchFieldSubrole;
    f.usesSingleLineMode = YES;
    f.cell.scrollable = YES;
    [f setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSImageView *mark = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"magnifyingglass" accessibilityDescription:nil]];
    mark.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightMedium];
    mark.contentTintColor = NSColor.secondaryLabelColor;
    mark.accessibilityElement = mark.cell.accessibilityElement = NO;
    w.wipe = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark.circle.fill" accessibilityDescription:nil] target:w action:@selector(empty:)];
    w.wipe.bordered = NO;
    w.wipe.focusRingType = NSFocusRingTypeNone;
    w.wipe.contentTintColor = NSColor.secondaryLabelColor;
    w.wipe.accessibilityLabel = W(@"Clear");
    w.wipe.hidden = YES;
    for (NSView *v in @[mark, w.wipe]) { v.translatesAutoresizingMaskIntoConstraints = NO; [w addSubview:v]; [v.centerYAnchor constraintEqualToAnchor:w.centerYAnchor].active = YES; }
    [NSLayoutConstraint activateConstraints:@[
        [mark.centerXAnchor constraintEqualToAnchor:w.leadingAnchor constant:16], [f.leadingAnchor constraintEqualToAnchor:w.leadingAnchor constant:26],
        [f.trailingAnchor constraintEqualToAnchor:w.trailingAnchor constant:-28], [w.wipe.centerXAnchor constraintEqualToAnchor:w.trailingAnchor constant:-16],
    ]];
    return w;
}
- (void)empty:(id)sender {
    (void)sender;
    self.field.stringValue = @"";
    [self typed];
    [self.field.delegate controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:self.field]];
    [self.window makeFirstResponder:self.field];
}
- (void)typed { self.wipe.hidden = !self.field.stringValue.length; }
- (void)mouseDown:(NSEvent *)e { (void)e; if (self.field.editable) [self.window makeFirstResponder:self.field]; }
@end

void bend_glass(NSView *glass, CGFloat bend) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) if ([glass isKindOfClass:NSGlassEffectView.class]) ((NSGlassEffectView *)glass).cornerRadius = bend;
#endif
    if ([glass isKindOfClass:NSVisualEffectView.class]) glass.layer.cornerRadius = bend;
}

#pragma mark Menus

// Where words start in a line of the menu and in a closed button, and how round that is.
static const CGFloat kWords = 32, kFirst = 12, kFace = 6;

@implementation BloodcastSheet
- (BOOL)isFlipped { return YES; }
@end

@implementation BloodcastLine
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityMenuItemRole; }
- (BOOL)accessibilityPerformPress { self.take(); return YES; }
@end

// Where a menu with `whole` in it opens from a button `at`, inside `room`. The top right corner stays, and all else opens away
// from it: up when there is no room below, and to the right when there is none on the left. From right to left it is the top
// left one.
NSRect menu_place(NSRect at, NSSize whole, NSRect room, bool from_right) {
    room = NSInsetRect(room, 8, 8);
    CGFloat wide = MIN(MIN(whole.width, kMenuWidest), room.size.width), high = MIN(MIN(whole.height, kTallest), room.size.height);
    BOOL up = NSMaxY(at) + 4 - high < NSMinY(room), right = from_right ? NSMinX(at) - 4 + wide <= NSMaxX(room) : NSMaxX(at) + 4 - wide < NSMinX(room);
    CGFloat x = right ? NSMinX(at) - 4 : NSMaxX(at) + 4 - wide, y = up ? NSMinY(at) - 4 : NSMaxY(at) + 4 - high;
    return NSMakeRect(MAX(NSMinX(room), MIN(x, NSMaxX(room) - wide)), MAX(NSMinY(room), MIN(y, NSMaxY(room) - high)), wide, high);
}

BloodcastMenu *g_menu;

// Where on the screen an event of the mouse was. The pointer may be elsewhere by now, or never have been there: other apps can click too.
static NSPoint place_of(NSEvent *e) { return e.window ? [e.window convertPointToScreen:e.locationInWindow] : e.locationInWindow; }

@implementation BloodcastMenu
- (void)open:(BloodcastPopup *)b {
    self.owner = b;
    self.sel = b.indexOfSelectedItem;
    self.lines = [NSMutableArray array];
    NSWindow *w = b.window;
    NSRect at = [w convertRectToScreen:[b convertRect:b.bounds toView:nil]];
    CGFloat wide = at.size.width + 8;
    for (NSMenuItem *i in b.itemArray) wide = MAX(wide, ceil([i.title sizeWithAttributes:@{NSFontAttributeName: bloodcast_font(13, TYPE_TEXT)}].width) + 2 * kPad + 48);
    self.tall = b.numberOfItems * kLine + 2 * kPad;
    self.to = menu_place(b.bare ? NSOffsetRect(at, 0, -at.size.height - 8) : at, NSMakeSize(wide, self.tall), (w.screen ?: NSScreen.mainScreen).visibleFrame, bloodcast_from_right() != b.bare);
    wide = self.to.size.width;
    // The choice there is starts in the middle.
    [self pull_to:kPad + (MAX(0, self.sel) + 0.5) * kLine - self.to.size.height / 2];
    self.from = at;
    NSRect all = NSInsetRect(NSUnionRect(self.from, self.to), -kAir, -kAir);
    self.panel = [[NSPanel alloc] initWithContentRect:all styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    self.panel.releasedWhenClosed = NO;
    self.panel.opaque = NO;
    self.panel.backgroundColor = NSColor.clearColor;
    self.panel.hasShadow = NO;
    self.panel.becomesKeyOnlyIfNeeded = YES;
    self.panel.appearance = w.effectiveAppearance;
    self.to = NSOffsetRect(self.to, -all.origin.x, -all.origin.y);
    NSView *root = self.panel.contentView;
    root.wantsLayer = YES;
    self.glass = glass_of(kFace);
    [root addSubview:self.glass];
    // What the button is made of, which turns into glass.
    self.face = [NSView new];
    self.face.wantsLayer = YES;
    self.face.layer.cornerCurve = kCACornerCurveContinuous;
    self.face.layer.backgroundColor = (is_dark(w.effectiveAppearance) ? [NSColor colorWithWhite:1 alpha:0.1] : [NSColor colorWithWhite:0 alpha:0.08]).CGColor;
    [root addSubview:self.face];
    self.clip = [NSView new];
    self.clip.wantsLayer = YES;
    self.clip.layer.masksToBounds = YES;
    self.clip.layer.cornerCurve = kCACornerCurveContinuous;
    [root addSubview:self.clip];
    self.sheet = [BloodcastSheet new];
    self.sheet.wantsLayer = YES;
    self.sheet.accessibilityRole = NSAccessibilityMenuRole;
    self.sheet.accessibilityLabel = b.accessibilityLabel;
    self.sheet.accessibilityElement = YES;
    self.sheet.accessibilityParent = b;
    [self.clip addSubview:self.sheet];
    self.arrows = [NSImageView imageViewWithImage:[[NSImage imageWithSystemSymbolName:@"chevron.up.chevron.down" accessibilityDescription:nil] imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightSemibold]]];
    self.arrows.imageScaling = NSImageScaleNone;
    self.arrows.contentTintColor = NSColor.labelColor;
    self.arrows.accessibilityElement = self.arrows.cell.accessibilityElement = NO;
    self.arrows.hidden = self.face.hidden = b.bare;
    [root addSubview:self.arrows];
    self.lit = [BloodcastCard with:FacePill];
    self.lit.translatesAutoresizingMaskIntoConstraints = YES;
    self.lit.lit = YES;
    [self.sheet addSubview:self.lit];
    for (NSInteger i = 0; i < b.numberOfItems; i++) {
        BloodcastLine *l = [[BloodcastLine alloc] initWithFrame:NSMakeRect(kPad, kPad + i * kLine, wide - 2 * kPad, kLine)];
        l.accessibilityLabel = [b itemTitleAtIndex:i];
        l.accessibilityParent = self.sheet;
        __weak BloodcastMenu *me = self;
        l.take = ^{ [me take:i]; };
        NSTextField *t = label([b itemTitleAtIndex:i], 13, TYPE_TEXT, NSColor.labelColor);
        t.translatesAutoresizingMaskIntoConstraints = YES;
        [t sizeToFit];
        [t setFrameSize:NSMakeSize(MIN(t.frame.size.width, l.frame.size.width - kWords - 6), t.frame.size.height)];
        t.accessibilityElement = t.cell.accessibilityElement = NO;
        [t setFrameOrigin:NSMakePoint(bloodcast_from_right() ? l.frame.size.width - kWords + 2 - t.frame.size.width : kWords - 2, round((kLine - t.frame.size.height) / 2))];
        [l addSubview:t];
        if (i == b.indexOfSelectedItem) {
            l.accessibilitySelected = YES;
            NSImageView *mark = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"checkmark" accessibilityDescription:nil]];
            mark.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:11 weight:NSFontWeightSemibold];
            mark.contentTintColor = NSColor.labelColor;
            mark.frame = NSMakeRect(bloodcast_from_right() ? l.frame.size.width - 25 : 9, 6, 16, 16);
            mark.accessibilityElement = mark.cell.accessibilityElement = NO;
            [l addSubview:mark];
            self.mark = mark;
        }
        [self.sheet addSubview:l];
        [self.lines addObject:l];
    }
    self.thumb = [NSView new];
    self.thumb.wantsLayer = YES;
    self.thumb.layer.cornerRadius = 1.5;
    self.thumb.layer.backgroundColor = (is_dark(w.effectiveAppearance) ? [NSColor colorWithWhite:1 alpha:0.35] : [NSColor colorWithWhite:0 alpha:0.3]).CGColor;
    self.thumb.hidden = self.tall <= self.to.size.height;
    [self.clip addSubview:self.thumb];
    [self light:self.sel jump:YES];
    [w addChildWindow:self.panel ordered:NSWindowAbove];
    self.open = YES;
    NSEvent *by = NSApp.currentEvent;
    self.pressed = self.at = by.type == NSEventTypeLeftMouseDown ? place_of(by) : NSEvent.mouseLocation;
    __weak BloodcastMenu *me = self;
    self.watch = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown | NSEventMaskLeftMouseUp | NSEventMaskLeftMouseDragged | NSEventMaskMouseMoved | NSEventMaskScrollWheel handler:^NSEvent *(NSEvent *e) { return me ? [me see:e] : e; }];
    [self.sheet addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]];
    self.spring = [BloodcastSpring on:root draw:^{ [me draw]; } done:^{ if (!me.open) [me end]; }];
    [self draw];
    [self.spring go:1];
    NSAccessibilityPostNotification(self.sheet, NSAccessibilityCreatedNotification);
}
- (void)mouseMoved:(NSEvent *)e { self.at = place_of(e); [self point]; }
- (void)pull_to:(CGFloat)y { self.above = MAX(0, MIN(round(y), self.tall - self.to.size.height)); }
- (void)scroll_by:(CGFloat)y {
    // Keep the fraction of a point from a trackpad or a fast display. Draw only on whole pixels.
    CGFloat was = self.above, scale = self.panel.backingScaleFactor ?: 1;
    CGFloat next = MAX(0, MIN(was + self.remainder + y, self.tall - self.to.size.height));
    self.above = round(next * scale) / scale;
    self.remainder = next - self.above;
    if (self.above != was) [self draw];
}
// Lets it fade out where there is more, and says how far down it is.
- (void)edge:(CGFloat)shown {
    CGFloat h = self.clip.bounds.size.height, more = self.tall - self.to.size.height;
    if (more <= 0 || h < 1) return;
    CAGradientLayer *m = (CAGradientLayer *)self.clip.layer.mask ?: [CAGradientLayer layer];
    id on = (id)NSColor.blackColor.CGColor;
    // Over the first and the last lines that are out of sight it comes in little by little.
    id top = (id)[NSColor colorWithWhite:0 alpha:1 - shown * MIN(1, self.above / kLine)].CGColor, end = (id)[NSColor colorWithWhite:0 alpha:1 - shown * MIN(1, (more - self.above) / kLine)].CGColor;
    CGFloat part = MIN(0.5, 24 / h);
    m.colors = @[end, on, on, top];
    m.startPoint = CGPointMake(0.5, 0);
    m.endPoint = CGPointMake(0.5, 1);
    m.locations = @[@0, @(part), @(1 - part), @1];
    m.frame = self.clip.bounds;
    self.clip.layer.mask = m;
    CGFloat room = h - 2 * kFace - 12, high = MAX(24, room * self.to.size.height / self.tall);
    self.thumb.frame = NSMakeRect(bloodcast_from_right() ? 2 : self.clip.bounds.size.width - 5, h - kFace - 6 - high - (room - high) * self.above / more, 3, high);
    self.thumb.alphaValue = shown;
}

// How it looks when it has grown so far.
- (void)draw {
    BloodcastPopup *own = self.owner;
    // The page may have moved, and another choice may have another width.
    if (own.window && own.bounds.size.width > 1) self.from = [self.panel convertRectFromScreen:[own.window convertRectToScreen:[own convertRect:own.bounds toView:nil]]];
    CGFloat g = self.spring.grown, in = MAX(0, MIN(1, g)), rest = MAX(0, MIN(1, (in - 0.25) / 0.5)), turned = MIN(1, in / 0.35);
    NSRect a = self.from, b = self.to;
    NSRect f = NSMakeRect(a.origin.x + (b.origin.x - a.origin.x) * g, a.origin.y + (b.origin.y - a.origin.y) * g, MAX(1, a.size.width + (b.size.width - a.size.width) * g), MAX(1, a.size.height + (b.size.height - a.size.height) * g));
    CGFloat bend = MIN(MIN(f.size.width, f.size.height) / 2, kFace + (kBend - kFace) * MIN(1, in * 1.6));
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.glass.frame = self.clip.frame = self.face.frame = f;
    bend_glass(self.glass, bend);
    self.clip.layer.cornerRadius = self.face.layer.cornerRadius = bend;
    self.glass.alphaValue = turned;
    self.face.alphaValue = 1 - turned;
    // The list goes along with the choice in the button, which is one of its lines all the way.
    NSInteger now = MAX(0, own ? own.indexOfSelectedItem : self.sel);
    CGFloat x = a.origin.x + kFirst - kPad - kWords, top = NSMidY(a) + kPad + (now + 0.5) * kLine;
    if (bloodcast_from_right()) x = NSMaxX(a) - kFirst + kPad + kWords - b.size.width;
    x += (b.origin.x - x) * in;
    top += (NSMaxY(b) + self.above - top) * in;
    self.sheet.frame = NSMakeRect(x - f.origin.x, top - self.tall - f.origin.y, b.size.width, self.tall);
    [self edge:rest];
    for (NSInteger i = 0; i < (NSInteger)self.lines.count; i++) self.lines[(NSUInteger)i].alphaValue = i == now && !own.bare ? 1 : rest;
    self.mark.alphaValue = self.lit.alphaValue = rest;
    self.arrows.frame = NSMakeRect(bloodcast_from_right() ? NSMinX(a) + 4 : NSMaxX(a) - 24, NSMidY(a) - 10, 20, 20);
    self.arrows.alphaValue = 1 - turned;
    own.alphaValue = 0;
    [CATransaction commit];
}
- (void)light:(NSInteger)i jump:(BOOL)jump {
    self.sel = i;
    self.lit.hidden = i < 0;
    if (i < 0) return;
    NSRect to = self.lines[(NSUInteger)i].frame;
    if (jump || still()) { [self.lit.layer removeAllAnimations]; self.lit.frame = to; return; }
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = 0.16;
        c.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2 :0.9 :0.25 :1];
        self.lit.animator.frame = to;
    }];
}
- (NSInteger)row_at_pointer {
    return [self row_at:[self.panel convertPointFromScreen:self.at]];
}
- (NSInteger)row_at:(NSPoint)at {
    // The list goes on out of sight.
    if (!NSPointInRect(at, self.to)) return -1;
    NSPoint p = [self.sheet convertPoint:at fromView:nil];
    for (NSUInteger i = 0; i < self.lines.count; i++) if (NSPointInRect(p, self.lines[i].frame)) return (NSInteger)i;
    return -1;
}
- (void)point {
    NSInteger i = [self row_at_pointer];
    BOOL down = self.went && i >= 0;
    if (self.open && i >= 0 && (i != self.sel || (down && !self.lit.held))) [self light:i jump:down];
    self.lit.held = down;
}
- (void)move:(NSInteger)to {
    NSInteger n = (NSInteger)self.lines.count;
    if (!n) return;
    [self light:MAX(0, MIN(n - 1, to)) jump:YES];
    [self reveal];
    NSString *place = [[W(@"{1} of {2}") stringByReplacingOccurrencesOfString:@"{1}" withString:@(self.sel + 1).stringValue] stringByReplacingOccurrencesOfString:@"{2}" withString:@(n).stringValue];
    announce(self.owner.window, [NSString stringWithFormat:@"%@, %@", self.lines[(NSUInteger)self.sel].accessibilityLabel, place]);
}
// Scrolls as little as it takes to have the lit line in full, and a part of the next one.
- (void)reveal {
    self.remainder = 0;
    CGFloat y = kPad + self.sel * kLine, high = self.to.size.height;
    if (y - kLine / 2 < self.above) [self scroll_by:y - kLine / 2 - self.above]; else if (y + kLine * 1.5 > self.above + high) [self scroll_by:y + kLine * 1.5 - self.above - high];
}
// While one press goes past the top or the bottom, the list comes along.
- (void)drag:(NSPoint)p {
    p = [self.panel convertPointFromScreen:p];
    CGFloat over = p.y > NSMaxY(self.to) - 10 ? NSMaxY(self.to) - 10 - p.y : p.y < NSMinY(self.to) + 10 ? NSMinY(self.to) + 10 - p.y : 0;
    if (!self.went || !over || self.tall <= self.to.size.height) { [self.pull invalidate]; self.pull = nil; return; }
    if (self.pull) return;
    self.pull = [self.panel displayLinkWithTarget:self selector:@selector(pull:)];
    [self.pull addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)pull:(CADisplayLink *)beat {
    CGFloat y = [self.panel convertPointFromScreen:self.at].y;
    CGFloat past = y > NSMidY(self.to) ? NSMaxY(self.to) - 10 - y : NSMinY(self.to) + 10 - y;
    CGFloat step = copysign(MIN(12, MAX(2, fabs(past) / 4)), past);
    [self scroll_by:step * 60 * (beat.targetTimestamp - beat.timestamp)];
    [self point];
}
- (void)take:(NSInteger)i {
    BloodcastPopup *b = self.owner;
    BOOL other = b.window && i >= 0 && i < b.numberOfItems && i != b.indexOfSelectedItem;
    if (other) { [b selectItemAtIndex:i]; [self light:i jump:YES]; }
    [self fold];
    if (other) [b sendAction:b.action to:b.target];
}
// What happens in the app while the menu is open. Everything the menu has a use for is its own.
- (NSEvent *)see:(NSEvent *)e {
    if (!self.open) return e;
    if (e.type == NSEventTypeKeyDown) {
        if (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) { [self fold]; return e; }
        unichar c = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
        if (c == 27 || c == '\t' || c == NSBackTabCharacter) [self fold];
        else if (c == '\r' || c == 3 || c == ' ') [self take:self.sel];
        else if (c == NSUpArrowFunctionKey) [self move:self.sel - 1];
        else if (c == NSDownArrowFunctionKey) [self move:self.sel + 1];
        else if (c == NSHomeFunctionKey) [self move:0];
        else if (c == NSEndFunctionKey) [self move:(NSInteger)self.lines.count - 1];
        else if (c == NSPageUpFunctionKey) [self move:self.sel - (NSInteger)(self.to.size.height / kLine) + 1];
        else if (c == NSPageDownFunctionKey) [self move:self.sel + (NSInteger)(self.to.size.height / kLine) - 1];
        else {
            // A letter goes to the next choice that starts with it.
            NSString *k = e.characters;
            for (NSUInteger i = 1; k.length && i <= self.lines.count; i++) {
                NSUInteger at = ((NSUInteger)MAX(self.sel, 0) + i) % self.lines.count;
                if ([self.lines[at].accessibilityLabel rangeOfString:k options:NSCaseInsensitiveSearch | NSAnchoredSearch].length) { [self move:(NSInteger)at]; break; }
            }
        }
        return nil;
    }
    self.at = place_of(e);
    if (e.type == NSEventTypeMouseMoved) { [self point]; return e; }
    if (e.type == NSEventTypeScrollWheel) {
        [self scroll_by:-(e.hasPreciseScrollingDeltas ? e.scrollingDeltaY : e.scrollingDeltaY * kLine)];
        [self point];
        return nil;
    }
    NSPoint p = self.at;
    if (e.type == NSEventTypeLeftMouseDragged) {
        // One press can open the menu and choose.
        if (hypot(p.x - self.pressed.x, p.y - self.pressed.y) > 5) self.went = YES;
        [self drag:p];
        [self point];
        return nil;
    }
    if (e.type == NSEventTypeLeftMouseUp) {
        self.lit.held = NO;
        [self.pull invalidate];
        self.pull = nil;
        if (self.went) { NSInteger i = [self row_at_pointer]; if (i >= 0) [self take:i]; else [self fold]; }
        self.went = NO;
        return nil;
    }
    // A press outside only closes the menu.
    if (e.type == NSEventTypeLeftMouseDown && NSPointInRect([self.panel convertPointFromScreen:p], self.to)) { self.went = YES; [self point]; return nil; }
    [self fold];
    return nil;
}
- (void)fold {
    if (!self.open) return;
    self.open = NO;
    self.lit.held = NO;
    if (self.watch) [NSEvent removeMonitor:self.watch];
    self.watch = nil;
    [self.pull invalidate];
    self.pull = nil;
    [self.spring go:0];
}
- (void)end {
    self.open = NO;
    if (self.watch) [NSEvent removeMonitor:self.watch];
    self.watch = nil;
    [self.pull invalidate];
    self.pull = nil;
    [self.spring stop];
    if (self.owner.bare) [self.owner removeFromSuperview]; else self.owner.alphaValue = 1;
    [self.panel.parentWindow removeChildWindow:self.panel];
    [self.panel orderOut:nil];
    if (g_menu == self) g_menu = nil;
}
@end

@implementation BloodcastPopup
- (void)unfold {
    if (g_menu.owner == self && g_menu.open) return;
    [g_menu end];
    g_menu = [BloodcastMenu new];
    [g_menu open:self];
}
- (void)mouseDown:(NSEvent *)e { (void)e; if (self.enabled) [self unfold]; }
- (void)performClick:(id)sender { (void)sender; [self unfold]; }
- (BOOL)accessibilityPerformPress { [self unfold]; return YES; }
- (BOOL)accessibilityPerformShowMenu { [self unfold]; return YES; }
// The open menu is a window of its own, where nobody who has the screen read would look for it.
// What is read of a button is its cell, which is among its children.
- (NSArray *)accessibilityChildren {
    NSArray *own = [super accessibilityChildren] ?: @[];
    return g_menu.owner == self && g_menu.open ? [own arrayByAddingObject:g_menu.sheet] : own;
}
- (void)keyDown:(NSEvent *)e {
    unichar c = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (c == ' ' || c == NSUpArrowFunctionKey || c == NSDownArrowFunctionKey) [self unfold]; else [super keyDown:e];
}
@end

#pragma mark Aliases

@implementation BloodcastAlias
- (BOOL)becomeFirstResponder {
    BOOL yes = [super becomeFirstResponder];
    if (yes && self.begin) self.begin();
    return yes;
}
@end

@implementation BloodcastBind
- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    self.keys = [[BloodcastKeys alloc] initWithTarget:@""];
    self.alias = [BloodcastAlias textFieldWithString:@""];
    self.alias.placeholderString = W(@"Add an alias");
    self.alias.usesSingleLineMode = YES;
    self.alias.cell.scrollable = YES;
    self.pill = [BloodcastWell with:self.alias high:26];
    self.pill.wantsLayer = YES;
    self.pill.layer.masksToBounds = YES;
    self.pill.layer.cornerRadius = 13;
    __weak BloodcastBind *me = self;
    self.keys.tab = ^{ [me.window makeFirstResponder:me.alias]; };
    [self.alias setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSImageView *i = [NSImageView new];
    i.accessibilityElement = i.cell.accessibilityElement = NO;
    i.translatesAutoresizingMaskIntoConstraints = NO;
    i.imageScaling = NSImageScaleProportionallyDown;
    i.contentTintColor = NSColor.secondaryLabelColor;
    self.imageView = i;
    self.name = label(@"", 13, TYPE_TEXT, NSColor.labelColor);
    self.kind = label(@"", 11, TYPE_NOTE, NSColor.secondaryLabelColor);
    // A name that is cut off is there in full under the pointer.
    self.name.allowsExpansionToolTips = self.kind.allowsExpansionToolTips = YES;
    self.textField = self.name;
    NSStackView *words = [NSStackView stackViewWithViews:@[self.name, self.kind]];
    words.orientation = NSUserInterfaceLayoutOrientationVertical;
    words.alignment = NSLayoutAttributeLeading;
    words.spacing = 0;
    words.translatesAutoresizingMaskIntoConstraints = NO;
    for (NSView *v in @[i, words, self.pill, self.keys]) [self addSubview:v];
    self.wide = [self.pill.widthAnchor constraintEqualToConstant:0];
    NSLayoutConstraint *end = [self.alias.trailingAnchor constraintEqualToAnchor:self.pill.trailingAnchor constant:-5];
    end.priority = NSLayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[
        [i.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:2], [i.widthAnchor constraintEqualToConstant:24], [i.heightAnchor constraintEqualToConstant:24], [i.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        [words.leadingAnchor constraintEqualToAnchor:i.trailingAnchor constant:8], [words.trailingAnchor constraintLessThanOrEqualToAnchor:self.pill.leadingAnchor constant:-8], [words.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        self.wide, end, [self.keys.widthAnchor constraintEqualToConstant:128],
        [self.keys.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-4], [self.keys.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        [self.pill.trailingAnchor constraintEqualToAnchor:self.keys.leadingAnchor constant:-8], [self.pill.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        [self.alias.leadingAnchor constraintEqualToAnchor:self.pill.leadingAnchor constant:9],
    ]];
    return self;
}
// Opens the pill for typing, or closes it around the alias there is, or away.
- (void)slide:(BOOL)out jump:(BOOL)jump {
    NSString *a = self.alias.stringValue;
    CGFloat to = out ? 140 : a.length ? MIN(140, ceil([a sizeWithAttributes:@{NSFontAttributeName: self.alias.font}].width) + 23) : 0;
    self.alias.editable = self.alias.selectable = to > 0;
    self.pill.accessibilityHidden = to <= 0;
    if (self.wide.constant == to && self.pill.hidden == (to <= 0)) return;
    if (jump || still()) { self.wide.constant = to; self.pill.alphaValue = to > 0; self.pill.hidden = to <= 0; return; }
    self.pill.hidden = NO;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = to > 0 ? 0.38 : 0.24;
        c.timingFunction = to > 0 ? [CAMediaTimingFunction functionWithControlPoints:0.25 :1.35 :0.45 :1] : [CAMediaTimingFunction functionWithControlPoints:0.4 :0 :0.2 :1];
        self.wide.animator.constant = to;
        self.pill.animator.alphaValue = to > 0;
    } completionHandler:^{ if (self.wide.constant <= 0) self.pill.hidden = YES; }];
}
@end
