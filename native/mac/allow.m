// Leads through a permission of macOS. The page in System Settings opens, and over its window floats a bubble of glass that
// shows what to do there. It follows that window about, and goes on by itself with every step that is done.
//
// Without the permission, macOS lets nobody look into the windows of System Settings. It does tell every app which windows
// there are, how large and whose. A menu, a sheet and the question for the password are windows of their own, so that is enough.
#import "allow.h"
#include <libproc.h>
#include <sys/fcntl.h>
#include <unistd.h>

// See bloodcast_mac.m.
uint64_t bloodcast_paste_rights(void);
bool bloodcast_added_by_hand(void);
void bloodcast_wants_paste(void);
uint64_t bloodcast_login_item(void);
uint64_t bloodcast_clipboard_denied(void);

#define SETTINGS @"com.apple.systempreferences"
#define PRIVACY @"/System/Library/ExtensionKit/Extensions/SecurityPrivacyExtension.appex"

NSString *bloodcast_apple_word(NSString *key) {
    if (@available(macOS 15.4, *)) {
        // Not in the language of Bloodcast, which may be another one: it has to be what stands on the page.
        NSArray *spoken = CFBridgingRelease(CFPreferencesCopyValue(CFSTR("AppleLanguages"), kCFPreferencesAnyApplication, kCFPreferencesCurrentUser, kCFPreferencesAnyHost));
        NSString *word = [[NSBundle bundleWithPath:PRIVACY] localizedStringForKey:key value:@"" table:nil localizations:spoken ?: @[@"en"]];
        if (word.length && ![word isEqualToString:key]) return word;
    }
    return nil;
}

// Whether macOS lets Bloodcast read everything: this file is closed to all others. To try puts Bloodcast on the list too.
static bool reads_all(void) {
    NSString *closed = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/com.apple.TCC/TCC.db"];
    const int f = open(closed.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    if (f >= 0) close(f);
    return f >= 0;
}

static bool is_allowed(int what) {
    switch (what) {
        case ALLOW_PASTE: return bloodcast_paste_rights() != 0;
        case ALLOW_DISK: return reads_all();
        case ALLOW_LOGIN: return bloodcast_login_item() == 1;
        default: return !bloodcast_clipboard_denied();
    }
}

static NSURL *page_of(int what) {
    NSString *privacy = @"com.apple.preference.security?Privacy_", *page = what == ALLOW_LOGIN ? @"com.apple.LoginItems-Settings.extension" : [privacy stringByAppendingString:what == ALLOW_PASTE ? @"Accessibility" : what == ALLOW_DISK ? @"AllFiles" : @"Pasteboard"];
    return [NSURL URLWithString:[@"x-apple.systempreferences:" stringByAppendingString:page]];
}

#pragma mark What is on the screen

// `over` is the largest sheet on that window, and `asks` the one in front.
typedef struct { CGWindowID window, front; AllowBox box, over, asks; bool menu, password; } Seen;

static AllowBox box_of(NSDictionary *w) {
    CGRect r = CGRectZero;
    CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString *)kCGWindowBounds], &r);
    // macOS tells it from the top of the first screen.
    return (AllowBox){r.origin.x, NSMaxY(NSScreen.screens.firstObject.frame) - CGRectGetMaxY(r), r.size.width, r.size.height};
}

static bool runs_from(pid_t pid, const char *part) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return proc_pidpath(pid, path, sizeof path) > 0 && strstr(path, part);
}

// The window of `pid`, and what lies on it. Whether `ours` is above all of that, with no other window between, goes to `placed`.
static Seen look(pid_t pid, CGWindowID ours, bool *placed) {
    Seen s = {0};
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    NSString *owner = (__bridge NSString *)kCGWindowOwnerPID, *layer = (__bridge NSString *)kCGWindowLayer, *number = (__bridge NSString *)kCGWindowNumber;
    // Its largest window is the one with the page.
    for (NSDictionary *w in all) {
        const AllowBox b = box_of(w);
        if ([w[owner] intValue] == pid && [w[layer] intValue] == 0 && b.w >= 500 && b.w * b.h > s.box.w * s.box.h) s.window = [w[number] unsignedIntValue], s.box = b;
    }
    if (!s.window) return s;
    bool before = false;
    for (NSDictionary *w in all) {
        const pid_t who = [w[owner] intValue];
        const int on = [w[layer] intValue];
        const CGWindowID n = [w[number] unsignedIntValue];
        // They come from the front to the back.
        if (n == ours) before = true;
        else if (on == 0) *placed |= before && who == pid, before = false;
        if (on == 0 && who == pid && !s.front) s.front = n;
        if (n == s.window || who == getpid()) continue;
        const AllowBox b = box_of(w);
        const bool privacy = who != pid && runs_from(who, "/SecurityPrivacyExtension.appex/");
        if (b.w > 100 && b.h > 40 && (who == pid || privacy) && allow_overlap(b, s.box)) {
            if (on == 0) {
                if (s.asks.w <= 0) s.asks = b;
                if (b.w * b.h > s.over.w * s.over.h) s.over = b;
            }
            else if (on == NSPopUpMenuWindowLevel) s.menu = true;
        } else if (b.w > 100 && b.h > 100 && !privacy && who != pid && (runs_from(who, "/LocalAuthentication") || runs_from(who, "/SecurityAgent.bundle/") || runs_from(who, "/coreautha"))) s.password = true;
    }
    return s;
}

#pragma mark The bubble

// The icon can be dragged into the list, as an app can from Finder. Since macOS 27.3 the list takes nothing any more.
@interface BloodcastHandle : NSImageView <NSDraggingSource>
@property(nonatomic) BOOL goes;
@end
@implementation BloodcastHandle
- (NSDragOperation)draggingSession:(NSDraggingSession *)s sourceOperationMaskForDraggingContext:(NSDraggingContext)c { (void)s, (void)c; return NSDragOperationCopy | NSDragOperationLink | NSDragOperationGeneric; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (void)resetCursorRects { if (self.goes) [self addCursorRect:self.bounds cursor:NSCursor.openHandCursor]; }
- (void)mouseDown:(NSEvent *)e { if (!self.goes) [super mouseDown:e]; }
- (void)mouseDragged:(NSEvent *)e {
    if (!self.goes) return;
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:NSBundle.mainBundle.bundleURL];
    [item setDraggingFrame:self.bounds contents:self.image];
    [self beginDraggingSessionWithItems:@[item] event:e source:self];
}
@end

// A sign on a button, which gets the clicks.
@interface BloodcastSign : NSImageView
@end
@implementation BloodcastSign
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
@end

#define BEND 26.0
#define INSET 12.0
#define ROUND 28.0
// How far behind their window it may fall while that is dragged.
#define LAGS 44.0
@interface BloodcastGuide : NSObject <NSWindowDelegate>
@end

static BloodcastGuide *g_guide;

@implementation BloodcastGuide {
    NSPanel *_panel;
    NSView *_page;
    BloodcastHandle *_icon;
    NSTextField *_title, *_line;
    NSButton *_again, *_close;
    BloodcastScene *_scene;
    int _what, _step, _checks;
    bool _by_hand, _leaves, _placed, _ever, _pulls, _sets;
    Seen _seen;
    AllowOks _oks;
    // How much of it is there, where it is, and how far the user has pulled it from its place.
    AllowSpring _out, _x, _y;
    NSPoint _pulled;
    CADisplayLink *_beat;
    dispatch_source_t _watch;
    id _mouse;
    CFTimeInterval _last, _began, _done_at;
}

- (instancetype)init:(int)what {
    if (!(self = [super init])) return nil;
    _what = what, _step = -1;
    _by_hand = what == ALLOW_PASTE && bloodcast_added_by_hand();
    _began = CACurrentMediaTime();
    [self build];
    __weak typeof(self) me = self;
    _watch = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(_watch, DISPATCH_TIME_NOW, NSEC_PER_SEC / 6, NSEC_PER_SEC / 30);
    dispatch_source_set_event_handler(_watch, ^{ [me check]; });
    dispatch_resume(_watch);
    // Their window can only be moved with the button down. From then on it is followed with every picture of the screen.
    _mouse = [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskScrollWheel handler:^(NSEvent *e) { [me clicked:e]; }];
    return self;
}

- (NSTextField *)words:(CGFloat)pt role:(int)role color:(NSColor *)c {
    NSTextField *t = [NSTextField wrappingLabelWithString:@""];
    t.font = bloodcast_font(pt, role), t.textColor = c, t.selectable = NO;
    t.alignment = bloodcast_from_right() ? NSTextAlignmentRight : NSTextAlignmentLeft;
    [_page addSubview:t];
    return t;
}
- (NSButton *)button:(NSString *)sign says:(NSString *)says does:(SEL)does {
    NSButton *b = [NSButton buttonWithTitle:@"" target:self action:does];
    b.toolTip = says, b.accessibilityLabel = says, b.controlSize = NSControlSizeLarge, b.bezelStyle = NSBezelStyleCircular;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) b.bezelStyle = NSBezelStyleGlass, b.borderShape = NSControlBorderShapeCircle;
#endif
    // This window never has the keyboard, and macOS would draw a sign of the button itself as if it could not be used.
    BloodcastSign *over = [BloodcastSign imageViewWithImage:[NSImage imageWithSystemSymbolName:sign accessibilityDescription:nil]];
    over.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightSemibold];
    over.contentTintColor = NSColor.labelColor, over.accessibilityElement = over.cell.accessibilityElement = NO;
    over.frame = b.bounds, over.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [b addSubview:over];
    [_page addSubview:b];
    return b;
}
// Counted from the top, and from the right in a language that is written from there.
- (NSRect)at:(NSRect)r { return NSMakeRect(bloodcast_from_right() ? ALLOW_WIDE - NSMaxX(r) : r.origin.x, ALLOW_HIGH - NSMaxY(r), r.size.width, r.size.height); }

- (void)build {
    NSPanel *p = _panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, ALLOW_WIDE, ALLOW_HIGH) styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:YES];
    p.releasedWhenClosed = NO, p.hidesOnDeactivate = NO, p.opaque = NO, p.hasShadow = YES;
    p.backgroundColor = NSColor.clearColor, p.animationBehavior = NSWindowAnimationBehaviorNone;
    p.level = NSNormalWindowLevel, p.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorIgnoresCycle | NSWindowCollectionBehaviorFullScreenAuxiliary;
    p.title = @"Bloodcast";
    p.contentView = bloodcast_window_glass();
    p.movableByWindowBackground = YES, p.delegate = self;
    // A window without a title bar does not round what is in it.
    for (NSView *v in p.contentView.subviews) {
        if ([v isKindOfClass:NSVisualEffectView.class]) ((NSVisualEffectView *)v).maskImage = [self round];
        else if (v != bloodcast_panel_in(v)) v.layer.cornerRadius = BEND, v.layer.cornerCurve = kCACornerCurveContinuous, v.layer.masksToBounds = YES;
    }
    _page = p.contentView;
    _icon = [[BloodcastHandle alloc] initWithFrame:[self at:NSMakeRect(14, 13, 42, 42)]];
    _icon.image = [NSWorkspace.sharedWorkspace iconForFile:NSBundle.mainBundle.bundlePath];
    _icon.imageScaling = NSImageScaleProportionallyUpOrDown, _icon.wantsLayer = YES;
    _icon.goes = !bloodcast_added_by_hand() && _what <= ALLOW_DISK;
    _icon.accessibilityElement = _icon.cell.accessibilityElement = NO;
    [_page addSubview:_icon];
    _title = [self words:15 role:TYPE_LARGE color:NSColor.labelColor];
    _line = [self words:12 role:TYPE_NOTE color:NSColor.secondaryLabelColor];
    _title.maximumNumberOfLines = 1, _line.maximumNumberOfLines = 2;
    _again = [self button:@"arrow.clockwise" says:W(@"Show the page again") does:@selector(again:)];
    _close = [self button:@"xmark" says:W(@"Close") does:@selector(close:)];
    // Their curve and that of the corner have one middle, as those of the picture below.
    _again.frame = [self at:NSMakeRect(ALLOW_WIDE - INSET - 2 * ROUND - 8, INSET, ROUND, ROUND)], _close.frame = [self at:NSMakeRect(ALLOW_WIDE - INSET - ROUND, INSET, ROUND, ROUND)];
    _scene = [[BloodcastScene alloc] initWithFrame:[self at:NSMakeRect(INSET, ALLOW_HIGH - INSET - 102, ALLOW_WIDE - 2 * INSET, 102)]];
    [_page addSubview:_scene];
}

// A round square that stretches, for the glass of an older macOS.
- (NSImage *)round {
    const CGFloat side = 2 * BEND + 1;
    NSImage *i = [NSImage imageWithSize:NSMakeSize(side, side) flipped:NO drawingHandler:^BOOL(NSRect r) { [[NSBezierPath bezierPathWithRoundedRect:r xRadius:BEND yRadius:BEND] fill]; return YES; }];
    i.capInsets = NSEdgeInsetsMake(BEND, BEND, BEND, BEND), i.resizingMode = NSImageResizingModeStretch;
    return i;
}

- (void)again:(id)sender { (void)sender; [NSWorkspace.sharedWorkspace openURL:page_of(_what)]; }
- (void)close:(id)sender { (void)sender; [self leave]; }
- (void)leave { _leaves = true; [self run]; }
- (void)clicked:(NSEvent *)e {
    const bool list = _step == STEP_OKS || _step == STEP_LAST;
    if (e.type == NSEventTypeScrollWheel) { if (list && e.scrollingDeltaY != 0) allow_scrolled(&_oks); return; }
    [self run];
    const NSPoint p = NSEvent.mouseLocation;
    if (!list || !allow_click(&_oks, _seen.asks, p.x, p.y)) return;
    [self opened];
    if (_step == STEP_OKS) [self hop];
}
- (void)opened {
    [_scene open:allow_oks(&_oks)];
    [self take:allow_step(_by_hand, false, _seen.password, _seen.asks, _seen.menu, allow_oks(&_oks))];
}

- (void)end {
    if (_watch) dispatch_source_cancel(_watch);
    if (_mouse) [NSEvent removeMonitor:_mouse];
    [self rest];
    _watch = nil, _mouse = nil;
    [_panel orderOut:nil];
    // Last, as it may be all that still holds on to this.
    if (g_guide == self) g_guide = nil;
}

#pragma mark What it says

// `words` with what macOS calls something in them.
- (NSString *)with:(NSString *)words word:(NSString *)key or:(NSString *)plain { return [words stringByReplacingOccurrencesOfString:@"{1}" withString:bloodcast_apple_word(key) ?: plain]; }
- (void)take:(int)step {
    if (step == _step) return;
    const bool first = _step < 0;
    _step = step;
    NSString *title, *line = @"";
    const bool switches = _what != ALLOW_CLIPBOARD;
    switch (step) {
        case STEP_DONE:
            title = W(@"That’s it");
            line = _what != ALLOW_PASTE ? @"" : bloodcast_paste_rights() == 1 ? W(@"Only into the apps you chose in System Settings") : W(@"Bloodcast can paste, move windows and press media keys");
            break;
        case STEP_PASSWORD: title = W(@"Confirm that it’s you"), line = W(@"Only macOS sees your password"); break;
        case STEP_SHEET: title = W(@"Choose how far it goes"); break;
        case STEP_APPS: title = W(@"Choose the apps"), line = [self with:W(@"Click +, then set each one to “{1}”") word:@"ACCESSIBILITY_DESTINATION_ALLOWED" or:@"Always"]; break;
        case STEP_OKS: title = [self with:W(@"Click every “{1}”") word:@"BYPASS_APPROVAL_OK" or:@"OK"], line = W(@"Then you can allow it"); break;
        case STEP_LAST: title = W(@"Now allow it"), line = bloodcast_apple_word(@"ACCESSIBILITY_BYPASS_ALLOW") ?: @""; break;
        case STEP_MENU: title = W(@"Choose Bloodcast"), line = bloodcast_apple_word(@"ACCESSIBILITY_ADD_MENU_RECENTLY_REQUESTED") ?: @""; break;
        default:
            if (_by_hand) title = W(@"Click + below the list"), line = W(@"Bloodcast is in the menu that opens");
            else if (_what == ALLOW_CLIPBOARD) title = W(@"Turn on Bloodcast"), line = W(@"So that it can keep what you copy");
            else {
                title = W(@"Turn on Bloodcast");
                NSString *page = _what == ALLOW_DISK && !_icon.goes ? bloodcast_apple_word(@"ALL_FILES") : nil;
                line = page ? [W(@"It’s under “{1}”. Not there? Click + and choose it") stringByReplacingOccurrencesOfString:@"{1}" withString:page] : _icon.goes ? W(@"Not in the list? Drag this icon into it") : W(@"Starts hidden, ready for the shortcut");
            }
    }
    if (!first && !bloodcast_less_motion()) {
        CATransition *fade = [CATransition animation];
        fade.type = kCATransitionFade, fade.duration = 0.2;
        for (NSTextField *t in @[_title, _line]) t.wantsLayer = YES, [t.layer addAnimation:fade forKey:@"words"];
        [self hop];
        bloodcast_liquid_push(_panel, step == STEP_DONE ? 0.9f : 0.5f);
    }
    _title.stringValue = title, _line.stringValue = line;
    // Beside the middle of the icon, and before the buttons.
    const CGFloat x = 66, w = ALLOW_WIDE - x - INSET - 8 - (step == STEP_DONE ? ROUND : 2 * ROUND + 8);
    _title.font = bloodcast_font(bloodcast_fits(title, 15, TYPE_LARGE, w - 4), TYPE_LARGE);
    const CGFloat high = line.length ? MIN(32, [_line sizeThatFits:NSMakeSize(w, 100)].height) : 0;
    const CGFloat top = 34 - (20 + high) / 2;
    _title.frame = [self at:NSMakeRect(x, top, w, 20)], _line.frame = [self at:NSMakeRect(x, top + 20, w, high)];
    [_scene show:step by_hand:_by_hand switches:switches];
    if (step == STEP_DONE) _done_at = CACurrentMediaTime(), _again.hidden = YES;
    NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification, @{NSAccessibilityAnnouncementKey: line.length ? [NSString stringWithFormat:@"%@. %@", title, line] : title, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityHigh)});
}

// The icon jumps for joy when a step is done.
- (void)hop {
    CAKeyframeAnimation *up = [CAKeyframeAnimation animationWithKeyPath:@"transform.translation.y"];
    up.values = @[@0, @9, @0, @3, @0], up.keyTimes = @[@0, @0.3, @0.62, @0.8, @1], up.duration = 0.5;
    CAMediaTimingFunction *rise = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut], *fall = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseIn];
    up.timingFunctions = @[rise, fall, rise, fall];
    [_icon.layer addAnimation:up forKey:@"hop"];
}

#pragma mark Where it is

- (AllowBox)room {
    const AllowBox s = _seen.box;
    NSScreen *on = NSScreen.screens.firstObject;
    double most = 0;
    for (NSScreen *one in NSScreen.screens) {
        const NSRect both = NSIntersectionRect(one.frame, NSMakeRect(s.x, s.y, s.w, s.h));
        if (both.size.width * both.size.height > most) most = both.size.width * both.size.height, on = one;
    }
    const NSRect r = on.visibleFrame;
    return (AllowBox){r.origin.x, r.origin.y, r.size.width, r.size.height};
}

// Looks what has changed, six times a second.
- (void)check {
    NSRunningApplication *theirs = [NSRunningApplication runningApplicationsWithBundleIdentifier:SETTINGS].firstObject;
    const double now = CACurrentMediaTime();
    if (!theirs) { if (_ever || now - _began > 15) [self end]; return; }
    const Seen was = _seen;
    _placed = false;
    _seen = look(theirs.processIdentifier, (CGWindowID)_panel.windowNumber, &_placed);
    if (_step != STEP_DONE) {
        // Once a second is enough for the whole disk: macOS notes every try.
        const bool allowed = (_what != ALLOW_DISK || ++_checks % 6 == 0) && is_allowed(_what);
        if (_seen.window || allowed) [self take:allow_step(_by_hand, allowed, _seen.password, _seen.asks, _seen.menu, allow_oks(&_oks))];
        // Another time it starts with none.
        if (_step < STEP_OKS && allow_oks(&_oks)) _oks = (AllowOks){0}, [_scene open:0];
    } else if (now - _done_at > 3.2 && !_leaves) [self leave];
    if (!_seen.window) {
        // Closed, in the Dock, or on another desktop. It is back with that window.
        if (_ever && _step == STEP_DONE) return [self end];
        [_panel orderOut:nil];
        _out = (AllowSpring){0};
        return;
    }
    _ever = true;
    // It gets no more pictures from a screen that is gone.
    if (_beat && now - _last > 1) [self rest], [self run];
    // The button goes up after the last move, or without any.
    if (_pulls && !(NSEvent.pressedMouseButtons & 1)) [self pulled];
    const bool same = !memcmp(&was.box, &_seen.box, sizeof was.box) && !memcmp(&was.over, &_seen.over, sizeof was.over);
    if (!same || !_panel.visible || !_placed) [self run];
}

// Follows with every picture of the screen, until all is at rest.
- (void)run {
    if (_beat || !g_guide) return;
    _last = 0;
    _beat = [NSScreen.mainScreen displayLinkWithTarget:self selector:@selector(step:)];
    [_beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)rest { [_beat invalidate], _beat = nil; }

- (void)step:(CADisplayLink *)l {
    const double dt = _last ? l.timestamp - _last : 1.0 / 60;
    _last = l.timestamp;
    const CGWindowID theirs = _seen.window;
    // It waits for their window, and only leaves when it is meant to.
    if (!theirs && !_leaves) return [self rest];
    if (theirs) {
        const void *one = (const void *)(uintptr_t)theirs;
        CFArrayRef ask = CFArrayCreate(NULL, &one, 1, NULL);
        NSDictionary *w = [CFBridgingRelease(CGWindowListCreateDescriptionFromArray(ask)) firstObject];
        CFRelease(ask);
        if (w) {
            // What lies on it moves with it.
            const AllowBox was = _seen.box, is = _seen.box = box_of(w);
            _seen.over.x += is.x - was.x, _seen.over.y += is.y - was.y;
        }
    }
    AllowBox to = allow_at(_seen.box, _seen.over, [self room]);
    to.x += _pulled.x, to.y += _pulled.y;
    const double out = _leaves ? 0 : 1;
    const bool held = NSEvent.pressedMouseButtons & 1, comes = !_panel.visible;
    allow_spring(&_out, out, 240, 26, dt);
    // It swims after their window, but never far behind.
    allow_spring(&_x, to.x, 420, 30, dt), allow_spring(&_y, to.y, 420, 30, dt);
    if (theirs) _x.is = fmin(to.x + LAGS, fmax(to.x - LAGS, _x.is)), _y.is = fmin(to.y + LAGS, fmax(to.y - LAGS, _y.is));
    if (bloodcast_less_motion()) _out = (AllowSpring){out, 0};
    if (bloodcast_less_motion() || comes) _x = (AllowSpring){to.x, 0}, _y = (AllowSpring){to.y, 0};
    if (out == 0 && _out.is < 0.01) return [self end];
    if (!_pulls) {
        bloodcast_liquid_push(_panel, (float)hypot(_x.speed, _y.speed) * 0.00012f);
        _panel.alphaValue = fmax(0, fmin(1, _out.is));
        _sets = true;
        // It rises to its place, and leaves from there.
        [_panel setFrameOrigin:NSMakePoint(_x.is, _y.is - (_leaves ? 0 : 22 * (1 - _out.is)))];
        _sets = false;
        if (comes || !_placed) [_panel orderWindow:NSWindowAbove relativeTo:(NSInteger)_seen.front], _placed = true;
    }
    if (held || !allow_rests(&_out, out, 0.002) || !allow_rests(&_x, to.x, 0.2) || !allow_rests(&_y, to.y, 0.2)) return;
    [self rest];
}

// The user pulls it aside. It keeps that distance to their window.
- (void)windowWillMove:(NSNotification *)n { (void)n; _pulls = true; }
- (void)windowDidMove:(NSNotification *)n { (void)n; if (!_sets && _pulls) [self pulled]; }
- (void)pulled {
    const AllowBox to = allow_at(_seen.box, _seen.over, [self room]);
    const NSPoint is = _panel.frame.origin;
    _pulled = NSMakePoint(is.x - to.x, is.y - to.y);
    _x = (AllowSpring){is.x, 0}, _y = (AllowSpring){is.y, 0};
    if (!(NSEvent.pressedMouseButtons & 1)) _pulls = false;
}
@end

void bloodcast_allow(uint64_t what) {
    if (what < ALLOW_PASTE || what > ALLOW_CLIPBOARD) return;
    [g_guide end];
    // With this it is on the list before the page opens.
    if (what == ALLOW_DISK) (void)reads_all();
    [NSWorkspace.sharedWorkspace openURL:page_of((int)what)];
    g_guide = [[BloodcastGuide alloc] init:(int)what];
}

#pragma mark Asking

// Whether our settings window still has to make room for System Settings.
static bool g_step_aside;

// Once System Settings shows its window, moves ours beside it, on the side with more room, so that what
// to do there stays in sight. Leaves it alone when nothing is covered.
void bloodcast_step_aside(void) {
    if (!g_step_aside) return;
    NSWindow *ours = bloodcast_settings_window();
    NSRunningApplication *theirs = [NSRunningApplication runningApplicationsWithBundleIdentifier:SETTINGS].firstObject;
    if (!ours || !theirs) return;
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary *w in all) {
        CGRect r;
        if ([w[(__bridge NSString *)kCGWindowOwnerPID] intValue] != theirs.processIdentifier || [w[(__bridge NSString *)kCGWindowLayer] intValue] != 0) continue;
        if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString *)kCGWindowBounds], &r) || r.size.width < 300) continue;
        g_step_aside = false;
        r.origin.y = NSMaxY(NSScreen.screens.firstObject.frame) - CGRectGetMaxY(r);
        NSRect f = ours.frame, room = ours.screen.visibleFrame;
        if (!NSIntersectsRect(f, r) || !NSIntersectsRect(room, r)) return;
        bool left = NSMinX(r) - NSMinX(room) >= NSMaxX(room) - NSMaxX(r);
        f.origin.x = left ? MAX(NSMinX(room), NSMinX(r) - f.size.width - 12) : MIN(NSMaxX(room) - f.size.width, NSMaxX(r) + 12);
        [ours setFrameOrigin:f.origin];
        return;
    }
}

// Asks macOS for that permission, and leads through its page in System Settings. Since 27.3 macOS shows no question of its
// own: it only offers the app behind the page's + button. Returns 1 then.
uint64_t bloodcast_ask_paste(void) {
    void (^ask)(void) = ^{
        g_step_aside = true;
        bloodcast_wants_paste();
        bloodcast_allow(1);
    };
    // A permission given to an older build stays listed but no longer counts, so take it off the list.
    NSString *me = NSBundle.mainBundle.bundleIdentifier;
    NSTask *reset = [NSTask new];
    reset.executableURL = [NSURL fileURLWithPath:@"/usr/bin/tccutil"];
    reset.arguments = @[@"reset", @"Accessibility", me ?: @""];
    reset.standardOutput = reset.standardError = NSFileHandle.fileHandleWithNullDevice;
    reset.terminationHandler = ^(NSTask *t) { (void)t; dispatch_async(dispatch_get_main_queue(), ask); };
    if (!me || bloodcast_paste_rights() || ![reset launchAndReturnError:nil]) ask();
    return bloodcast_added_by_hand() ? 1 : 0;
}
