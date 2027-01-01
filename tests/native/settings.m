// Checks the Settings window: that all of it is in a new language at once, and that no menu is larger than it may be. It takes
// the folder that `scripts/texts.py pack` wrote, and shows no window. With a second folder it leaves pictures there.
#include "../../native/mac/settings_mac.m"
uint64_t bloodcast_flow_state(void);
void bloodcast_flow_back(void);
void bloodcast_flow_reset(void);
uint64_t bloodcast_less_motion(void) { return 0; }
uint64_t bloodcast_more_contrast(void) { return 0; }
#import <objc/runtime.h>
static void bloodcast_words_changed(void);
#include "../../native/words.inc"
#include "../../native/mac/direction.inc"
#include "stand_ins.inc"
// The outline of the small search is drawn by glass.m, which needs the window of the search.
CGPathRef bloodcast_rim(NSRect bar, float radius, const float *drop, const float *wide, int bubbles, CGFloat all_w) { (void)radius, (void)drop, (void)wide, (void)bubbles, (void)all_w; return CGPathCreateWithRect(bar, NULL); }

static int g_failed;
static void check(BOOL ok, NSString *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    g_failed += !ok;
}

// As tongue.blood does.
static NSString *g_folder;
// Whether the languages have one with a name that has no end.
static BOOL g_long;
static void speak(NSString *code) {
    NSString *(^read)(NSString *) = ^(NSString *name) { return [NSString stringWithContentsOfFile:[g_folder stringByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:nil]; };
    NSMutableString *words = [NSMutableString string];
    if (code.length) {
        NSArray *texts = [read(@"texts") componentsSeparatedByString:@"\n"], *said = [read(code) componentsSeparatedByString:@"\n"];
        for (NSUInteger i = 0; i + 1 < said.count && i < texts.count; i++) {
            NSArray *key = [texts[i] componentsSeparatedByString:@"\t"];
            if (key.count == 2 && [said[i + 1] length]) [words appendFormat:@"%@\t%@\n", key[1], said[i + 1]];
        }
    }
    [words replaceOccurrencesOfString:@"\\x01.([0-9])" withString:@"{$1}" options:NSRegularExpressionSearch range:NSMakeRange(0, words.length)];
    NSData *all = [words dataUsingEncoding:NSUTF8StringEncoding];
    bloodcast_words(all.bytes, all.length, [@[@"ar", @"he", @"fa", @"ur"] containsObject:code], (const uint8_t *)code.UTF8String, strlen(code.UTF8String));
}

// The languages by their own names, as `form` lists them.
static NSArray<NSArray<NSString *> *> *languages(void) {
    NSMutableArray *out = [NSMutableArray arrayWithObjects:@[@"auto", W(@"Same as the system")], @[@"en", @"English"], nil];
    for (NSString *line in [[NSString stringWithContentsOfFile:[g_folder stringByAppendingPathComponent:@"languages"] encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) {
        NSArray *l = [line componentsSeparatedByString:@"\t"];
        if (l.count == 2) [out addObject:l];
    }
    if (g_long) [out addObject:@[@"long", [@"" stringByPaddingToLength:200 withString:@"Long " startingAtIndex:0]]];
    return out;
}

// What settings.blood writes for the page General, or for Shortcuts.
static NSString *form(BOOL shortcuts, NSString *language) {
    NSMutableString *s = [NSMutableString stringWithFormat:@"W\t%d\t\t\t\t0\t0\t\t%@\t%d\t\t0\n", shortcuts, shortcuts ? W(@"Shortcuts") : W(@"General"), shortcuts];
    [s appendFormat:@"S\t%@\tsettings\nS\t%@\tkeyboard\nS\t%@\tinfo\n", W(@"General"), W(@"Shortcuts"), W(@"About")];
    if (shortcuts) {
        for (NSString *n in @[@"All", @"Commands", @"Apps"]) [s appendFormat:@"N\t%@\n", W(n)];
        [s appendFormat:@"B\tcmd:trash\t%@\t%@\t\t\t\t\n", W(@"Empty Trash"), W(@"Command")];
        return s;
    }
    [s appendFormat:@"G\t\t\nR\tlogin\t%@\t\t0\nC\tswitch\tlogin\t1\n", W(@"Open at login")];
    [s appendFormat:@"R\tlanguage\t%@\t\t0\nC\tchoose\tlanguage\t%@", W(@"Language"), language];
    for (NSArray *l in languages()) [s appendFormat:@"\t%@\t%@", l[0], l[1]];
    [s appendFormat:@"\nR\tclipboard\t%@\t%@\t0\nC\tswitch\tclipboard\t1\n", W(@"Clipboard history"), W(@"Never saved to disk")];
    return s;
}

// All that can be read in `v`.
static void read_view(NSView *v, NSMutableArray<NSString *> *out) {
    if ([v isKindOfClass:NSPopUpButton.class]) [out addObjectsFromArray:((NSPopUpButton *)v).itemTitles];
    else if ([v isKindOfClass:NSTextField.class]) { NSTextField *f = (NSTextField *)v; [out addObjectsFromArray:@[f.stringValue, f.placeholderString ?: @""]]; }
    if (v.accessibilityLabel) [out addObject:v.accessibilityLabel];
    for (NSView *x in v.subviews) read_view(x, out);
}
static NSArray<NSString *> *read_window(void) {
    NSMutableArray *out = [NSMutableArray array];
    [g_settings.window.contentView layoutSubtreeIfNeeded];
    read_view(g_settings.window.contentView, out);
    return out;
}

static void picture(NSView *v, NSString *name) {
    if (NSProcessInfo.processInfo.arguments.count < 3) return;
    NSBitmapImageRep *i = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:i];
    [[i representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSProcessInfo.processInfo.arguments[2] stringByAppendingPathComponent:name] atomically:YES];
}

static void show_text(NSString *text) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    bloodcast_form_show(d.bytes, d.length);
}
static void show(BOOL shortcuts, NSString *language) { show_text(form(shortcuts, language)); }

// The texts of `code` for what stays in the window and for what comes from settings.blood.
static void all_in(NSString *code, NSString *what) {
    static const char *kept[] = {"Search", "Search settings", "Find an app, command or action", "Show", "Pages", "General", "Shortcuts"};
    for (int page = 0; page < 2; page++) {
        show(page, code.length ? code : @"en");
        NSArray<NSString *> *now = read_window();
        NSMutableArray *want = [NSMutableArray array], *not = [NSMutableArray array];
        for (size_t i = 0; i < sizeof kept / sizeof *kept; i++) [want addObject:W(@(kept[i]))];
        [want addObjectsFromArray:page ? @[W(@"All"), W(@"Commands"), W(@"Apps"), W(@"Empty Trash")] : @[W(@"Open at login"), W(@"Language"), W(@"Clipboard history"), W(@"Never saved to disk"), W(@"Same as the system")]];
        for (NSString *w in want) if (![now containsObject:w]) [not addObject:w];
        check(!not.count, [NSString stringWithFormat:@"%@, %@: %@", what, page ? @"Shortcuts" : @"General", not.count ? [@"missing " stringByAppendingString:[not componentsJoinedByString:@", "]] : @"all of it"]);
        check([g_settings.window.title isEqual:page ? W(@"Shortcuts") : W(@"General")], @"  and its title");
        NSView *all = g_settings.window.contentView, *button = page ? g_settings.shown : g_settings.controls[@"choose:language"];
        BOOL side = NSMinX([all convertRect:g_settings.side.bounds fromView:g_settings.side]) > NSMidX(all.bounds), end = NSMidX([all convertRect:button.bounds fromView:button]) < NSMidX(all.bounds);
        NSButton *shut = [g_settings.window standardWindowButton:NSWindowCloseButton];
        side = side && bloodcast_from_right() ? NSMidX([shut.superview convertRect:shut.frame toView:nil]) > NSMidX(all.bounds) : side;
        check(side == bloodcast_from_right() && end == bloodcast_from_right(), bloodcast_from_right() ? @"  and it starts from the right" : @"  and it starts from the left");
        picture(all, [NSString stringWithFormat:@"%@-%@.png", code.length ? code : @"en", page ? @"shortcuts" : @"general"]);
    }
    show(NO, code.length ? code : @"en");
}

static void menus(void) {
    // Every screen there is, and buttons in any place on it.
    NSArray *screens = @[[NSValue valueWithRect:NSMakeRect(0, 0, 1470, 890)], [NSValue valueWithRect:NSMakeRect(-1920, 200, 1920, 1055)], [NSValue valueWithRect:NSMakeRect(0, 60, 1024, 640)], [NSValue valueWithRect:NSMakeRect(0, 0, 280, 240)]];
    BOOL in = YES, small = YES, beside = YES;
    for (NSValue *s in screens) for (int rtl = 0; rtl < 2; rtl++) for (CGFloat x = 0; x < 1; x += 0.05) for (CGFloat y = 0; y < 1; y += 0.05) for (int n = 1; n < 80; n += 13) {
        NSRect room = s.rectValue, at = NSMakeRect(room.origin.x + x * room.size.width, room.origin.y + y * room.size.height, 120, 24), m = menu_place(at, NSMakeSize(100 + n * 9, n * kLine + 2 * kPad), room, rtl);
        in &= NSContainsRect(room, m);
        small &= m.size.height <= kTallest && m.size.width <= kMenuWidest;
        beside &= m.size.height > 7 * kLine || NSIntersectsRect(NSInsetRect(at, -9, -9), m) || !NSContainsRect(NSInsetRect(room, 8, 8), at);
    }
    check(in, @"a menu stays on the screen, wherever its button is");
    check(small, @"and is no larger than it may be");
    check(beside, @"and is at its button");
}

static NSEvent *key(unichar c) {
    NSString *k = [NSString stringWithCharacters:&c length:1];
    return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:k charactersIgnoringModifiers:k isARepeat:NO keyCode:0];
}
// Whether line `i` of the open menu is in sight, in full.
static BOOL in_sight(NSInteger i) {
    BloodcastMenu *m = g_menu;
    NSRect r = [m.clip convertRect:m.lines[(NSUInteger)i].frame fromView:m.sheet];
    return NSMinY(r) >= 0 && NSMaxY(r) <= NSMaxY(m.clip.bounds);
}

// A press or a release of the mouse at a place of the menu, wherever the pointer of this Mac is.
static NSEvent *mouse(NSEventType type, NSPoint at) {
    return [NSEvent mouseEventWithType:type location:[g_menu.panel convertPointToScreen:at] modifierFlags:0 timestamp:0 windowNumber:0 context:nil eventNumber:0 clickCount:1 pressure:1];
}

// Where the buttons in the toolbar and the scroll bars are, from the side that the language starts from.
static NSView *view_named(NSView *v, NSString *name) {
    if ([NSStringFromClass(v.class) isEqual:name]) return v;
    for (NSView *x in v.subviews) { NSView *y = view_named(x, name); if (y) return y; }
    return nil;
}
static void sides(NSString *what) {
    BloodcastSettings *s = g_settings;
    [s.window layoutIfNeeded];
    // Only newer versions of macOS have this view.
    static CGFloat first;
    NSView *ways = view_named([s.window standardWindowButton:NSWindowCloseButton].superview.superview, @"NSToolbarItemGroupPickerView");
    if (!first) first = ways.bounds.size.width;
    check(ways.bounds.size.width == first, [NSString stringWithFormat:@"%@: back and forward are %.0f wide, as in every language", what, ways.bounds.size.width]);
    NSTableCellView *files = (NSTableCellView *)[s tableView:s.side viewForTableColumn:nil row:0];
    BOOL quiet = files.subviews.count > 0;
    for (NSView *v in files.subviews) if ([v isKindOfClass:NSImageView.class]) quiet &= !v.accessibilityElement && !((NSImageView *)v).cell.accessibilityElement;
    check(quiet, @"  the signs beside the pages are not read");
    CGFloat wide = s.window.frame.size.width;
    NSView *room = s.room.firstItem;
    NSRect r = [room convertRect:room.bounds toView:nil];
    CGFloat end = bloodcast_from_right() ? wide - NSMinX(r) : NSMaxX(r);
    // From the left it depends on where this macOS starts its toolbar. From the right it is measured.
    check(room.window == s.window && (bloodcast_from_right() ? fabs(end - kSide - 12) < 1 : end >= kSide && end < kSide + 40), [NSString stringWithFormat:@"%@: back and forward are over the page, %.0f from the edge", what, end]);
    BOOL all = YES;
    for (NSScrollView *v in @[s.scroll, s.grid]) {
        v.scrollerStyle = NSScrollerStyleLegacy;
        v.autohidesScrollers = NO;
        [v tile];
        NSRect bar = v.verticalScroller.frame, in = v.contentView.frame;
        all &= bar.size.width > 0 && (bloodcast_from_right() ? NSMaxX(bar) <= NSMinX(in) : NSMinX(bar) >= NSMaxX(in));
        v.autohidesScrollers = YES;
    }
    check(all, @"  and the scroll bars at the far side of it");
    check([s.ways.subitems[0].image.accessibilityDescription isEqual:W(@"Back")] && [s.ways.subitems[1].image.accessibilityDescription isEqual:W(@"Forward")], [@"  and they are read as " stringByAppendingString:s.ways.subitems[0].image.accessibilityDescription]);
}

// hide_windows normally forces Reduce Motion. Watch the actual choice between the animator and a direct move.
@interface MenuLightProbe : BloodcastCard
@property(nonatomic) BOOL animated;
@end
@implementation MenuLightProbe
- (id)animator { self.animated = YES; return self; }
@end
static BOOL motion_allowed(id self, SEL name) { (void)self; (void)name; return NO; }
@interface BloodcastSpring (FrameTest)
- (void)step:(CADisplayLink *)link;
@end
@interface TestBeat : NSObject
@property(nonatomic) double timestamp, targetTimestamp;
@end
@implementation TestBeat
@end
static void first_beat(void) {
    Method pref = class_getInstanceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(accessibilityDisplayShouldReduceMotion));
    IMP restore = method_setImplementation(pref, (IMP)motion_allowed);
    TestBeat *beat = [TestBeat new];
    beat.timestamp = 1;
    CGFloat last = 1;
    for (int hz = 60; hz <= 120; hz += 60) {
        beat.targetTimestamp = 1 + 1.0 / hz;
        BloodcastSpring *spring = [BloodcastSpring on:nil draw:^{} done:^{}];
        spring.goal = 1;
        [spring step:(CADisplayLink *)beat];
        check(spring.grown > 0 && spring.grown < last, [NSString stringWithFormat:@"first frame at %d Hz advances %.4f", hz, spring.grown]);
        last = spring.grown;
        method_setImplementation(pref, restore);
        [spring step:(CADisplayLink *)beat];
        check(spring.grown == 1 && spring.speed == 0, @"turning on Reduce Motion ends the spring");
        method_setImplementation(pref, (IMP)motion_allowed);
    }
    method_setImplementation(pref, restore);
}

static void held_keys(void) {
    BloodcastLargeKeys *k = [[BloodcastLargeKeys alloc] initWithTarget:@"open"];
    [k show:@"\u2318 Space" recording:NO name:@"Bloodcast"];
    k.frame = NSMakeRect(0, 0, k.wide.constant, 60);
    [k layoutSubtreeIfNeeded];
    [k highlight:YES];
    [k drawRect:k.bounds];
    CGRect ink = k.ink.path ? CGPathGetBoundingBox(k.ink.path) : CGRectZero;
    check(CGRectEqualToRect(ink, NSUnionRect(k.faces.firstObject.frame, k.faces.lastObject.frame)), @"held large keys show it on every key");
    NSView *over = (NSView *)[k.stage.subviews objectAtIndex:1];
    check(over.layer == k.ink && [k.stage.subviews indexOfObject:k.words[0]] > 1, @"over the glass and under the words");
    [k highlight:NO];
    [k drawRect:k.bounds];
    check(!k.ink.path, @"and no longer once they are let go");
}

static void key_light(BloodcastMenu *m) {
    BloodcastCard *old = m.lit;
    MenuLightProbe *probe = [MenuLightProbe new];
    m.lit = probe;
    Method pref = class_getInstanceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(accessibilityDisplayShouldReduceMotion));
    IMP restore = method_setImplementation(pref, (IMP)motion_allowed);
    [m see:key(NSDownArrowFunctionKey)];
    check(!probe.animated && NSEqualRects(probe.frame, m.lines[1].frame), @"Down places the light on the next line in its first frame");
    [m see:mouse(NSEventTypeMouseMoved, NSMakePoint(NSMidX(m.to), NSMaxY(m.to) - kPad - kLine / 2))];
    check(probe.animated && m.sel == 0, @"the pointer still glides");
    method_setImplementation(pref, restore);
    m.lit = old;
    [m see:key(NSHomeFunctionKey)];
}

// What VoiceOver was told last.
static NSString *g_heard;
void NSAccessibilityPostNotificationWithUserInfo(id of, NSAccessibilityNotificationName name, NSDictionary *info) { (void)of; if ([name isEqual:NSAccessibilityAnnouncementRequestedNotification]) g_heard = info[NSAccessibilityAnnouncementKey]; }

static void add_heard(NSMutableArray<NSString *> *all, id of) {
    for (id x in NSAccessibilityUnignoredChildren([of accessibilityChildren] ?: @[])) { [all addObject:[x accessibilityRole] ?: @""]; add_heard(all, x); }
}
static void signs_are_not_read(void) {
    NSMutableArray<NSString *> *all = [NSMutableArray new];
    add_heard(all, [BloodcastWell search:[NSTextField textFieldWithString:@""]]);
    check([all containsObject:NSAccessibilityTextFieldRole] && ![all containsObject:NSAccessibilityImageRole], [@"a field to search in is read without its glass: " stringByAppendingString:[all componentsJoinedByString:@" "]]);
    [all removeAllObjects];
    BloodcastBind *row = [[BloodcastBind alloc] initWithFrame:NSMakeRect(0, 0, 500, 40)];
    [row.keys show:@"" recording:NO name:@"Notes"];
    add_heard(all, row);
    check([all.firstObject isEqual:NSAccessibilityStaticTextRole] && [all containsObject:NSAccessibilityButtonRole] && ![all containsObject:NSAccessibilityImageRole], [@"a shortcut is read after its name, without the picture: " stringByAppendingString:[all componentsJoinedByString:@" "]]);
}

static void recording_is_said(void) {
    BloodcastKeys *k = [[BloodcastKeys alloc] initWithTarget:@"app:Notes"], *own = [[BloodcastKeys alloc] initWithTarget:@""];
    for (NSView *v in @[k, own]) [g_settings.window.contentView addSubview:v];
    [k show:@"" recording:NO name:@"Notes"];
    g_heard = nil;
    [k show:@"" recording:YES name:@"Notes"];
    check([g_heard isEqual:W(@"Recording, type a shortcut")], @"that a shortcut is being recorded is said");
    [k show:@"\u2325 N" recording:NO name:@"Notes"];
    check([g_heard isEqual:@"\u2325 N"], @"and which one it is then");
    g_heard = nil;
    [k show:@"\u2325 N" recording:NO name:@"Notes"];
    check(!g_heard, @"once");
    [own show:@"" recording:YES name:@"Bloodcast"];
    g_heard = nil;
    [own show:@"\u2325 Space" recording:NO name:@"Bloodcast"];
    check(!g_heard, @"the one of Bloodcast has a message of its own");
    for (NSView *v in @[k, own]) [v removeFromSuperview];
}

static void picker(NSString *code) {
    speak(code);
    show(NO, code);
    [g_settings.window.contentView layoutSubtreeIfNeeded];
    BloodcastPopup *b = (BloodcastPopup *)g_settings.controls[@"choose:language"];
    check([b.accessibilityChildren isEqual:@[b.cell]] && b.cell.accessibilityElement, @"the button itself can be read");
    NSInteger n = b.numberOfItems, now = b.indexOfSelectedItem;
    // The limit counts the button alone. On macOS 15 its frame has an empty edge around it.
    CGFloat wide = NSWidth([b alignmentRectForFrame:b.frame]);
    check(n > 45 && wide <= kButtonWidest, [NSString stringWithFormat:@"%@: the button of %ld languages is %.0f wide", code, (long)n, wide]);
    [b unfold];
    BloodcastMenu *m = g_menu;
    NSRect room = (b.window.screen ?: NSScreen.mainScreen).visibleFrame, at = [m.panel convertRectToScreen:m.to];
    check(NSContainsRect(room, at) && at.size.height <= kTallest && at.size.width <= kMenuWidest, [NSString stringWithFormat:@"its menu is on the screen, %.0f by %.0f", at.size.width, at.size.height]);
    check(in_sight(now) && m.sel == now, @"and starts at the language there is");
    picture(m.panel.contentView, [NSString stringWithFormat:@"%@-menu.png", code]);
    check(b.accessibilityChildren.count == 2 && b.accessibilityChildren[0] == b.cell && b.accessibilityChildren[1] == m.sheet && m.sheet.accessibilityParent == b && m.sheet.accessibilityChildren.count >= (NSUInteger)n, @"and is read as part of its button");
    NSMutableArray<NSString *> *read = [NSMutableArray new];
    add_heard(read, m.panel.contentView);
    check([read containsObject:NSAccessibilityMenuItemRole] && ![read containsObject:NSAccessibilityImageRole] && ![read containsObject:NSAccessibilityStaticTextRole], @"each line once, without its signs");
    [m see:key(NSEndFunctionKey)];
    NSString *place = [[W(@"{1} of {2}") stringByReplacingOccurrencesOfString:@"{1}" withString:@(n).stringValue] stringByReplacingOccurrencesOfString:@"{2}" withString:@(n).stringValue];
    check([g_heard hasSuffix:[@", " stringByAppendingString:place]], [@"where it is in the list is said in the user's language: " stringByAppendingString:g_heard ?: @""]);
    [m see:key(NSHomeFunctionKey)];
    check(in_sight(0) && m.sel == 0 && m.above == 0 && [m.lines[0].accessibilityLabel isEqual:W(@"Same as the system")], [@"Home leads to the first: " stringByAppendingString:m.lines[0].accessibilityLabel]);
    picture(m.panel.contentView, [NSString stringWithFormat:@"%@-menu-top.png", code]);
    key_light(m);
    BOOL all = YES;
    for (NSInteger i = 1; i < n; i++) { [m see:key(NSDownArrowFunctionKey)]; all &= m.sel == i && in_sight(i); }
    check(all, @"the arrow keys lead to every one, always in sight");
    for (NSInteger i = n - 2; i >= 0; i--) { [m see:key(NSUpArrowFunctionKey)]; all &= m.sel == i && in_sight(i); }
    check(all, @"and back");
    NSInteger pages = 0;
    while (m.sel < n - 1 && pages < 99) { NSInteger was = m.sel; [m see:key(NSPageDownFunctionKey)]; all &= in_sight(m.sel) && m.sel > was; pages++; }
    check(all && pages > 3 && pages < 10, [NSString stringWithFormat:@"%ld pages lead to the end", (long)pages]);
    [m see:key(NSHomeFunctionKey)];
    for (int i = 0; i < 8; i++) [m scroll_by:0.125];
    check(m.above == 1, @"eight eighths of a point scroll a whole point");
    [m scroll_by:-100];
    for (int i = 0; i < 8; i++) [m scroll_by:0.125];
    check(m.above == 1, @"reversing at the edge needs no extra travel");
    [m scroll_by:-1];
    CGEventRef wheel = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 1, -200);
    [m see:[NSEvent eventWithCGEvent:wheel]];
    CFRelease(wheel);
    check(m.above > 0, [NSString stringWithFormat:@"the wheel scrolls it by %.0f", m.above]);
    [m scroll_by:1e6];
    check(fabs(m.above + m.to.size.height - m.tall) < 1 && in_sight(n - 1), @"but not past the end");
    NSInteger under = [m row_at:NSMakePoint(NSMidX(m.to), NSMinY(m.to) + kPad + kLine / 2)];
    check(under == n - 1 && [m row_at:NSMakePoint(NSMidX(m.to), NSMinY(m.to) - 20)] == -1 && [m row_at:NSMakePoint(NSMidX(m.to), NSMaxY(m.to) + 20)] == -1, @"a click takes the line that is there, and none that is out of sight");
    [m scroll_by:-1e6];
    // The first is the one that nobody could reach.
    [g_events removeAllObjects];
    NSPoint first = NSMakePoint(NSMidX(m.to), NSMaxY(m.to) - kPad - kLine / 2);
    [m see:mouse(NSEventTypeLeftMouseDown, first)];
    check(m.open, @"a press on a line does not close it");
    check(m.lit.held && m.sel == 0 && NSEqualRects(m.lit.frame, m.lines[0].frame), @"a press lights its own line immediately");
    picture(m.panel.contentView, [NSString stringWithFormat:@"%@-held.png", code]);
    NSPoint outside = NSMakePoint(NSMinX(m.to) - 10, first.y);
    [m see:mouse(NSEventTypeLeftMouseDragged, outside)];
    check(!m.lit.held, @"dragging out takes the press back");
    [m see:mouse(NSEventTypeLeftMouseUp, outside)];
    check(!g_menu && !g_events.count, @"letting go outside makes no choice");
    [b unfold];
    m = g_menu;
    [m see:key(NSHomeFunctionKey)];
    first = NSMakePoint(NSMidX(m.to), NSMaxY(m.to) - kPad - kLine / 2);
    [m see:mouse(NSEventTypeLeftMouseDown, first)];
    [m see:mouse(NSEventTypeLeftMouseUp, first)];
    check([g_events isEqual:@[@"language\tauto"]] && !g_menu && b.alphaValue == 1, @"a click on the first chooses it");
    [b unfold];
    [g_events removeAllObjects];
    [g_menu see:mouse(NSEventTypeLeftMouseDown, NSMakePoint(NSMidX(g_menu.to), NSMinY(g_menu.to) - 20))];
    check(!g_menu && !g_events.count, @"a click outside only closes it");
}

// The page can be made anew while a menu of it is open, as when something is copied.
static void made_anew(void) {
    show(NO, @"en");
    [(BloodcastPopup *)g_settings.controls[@"choose:language"] unfold];
    BloodcastMenu *m = g_menu;
    NSView *was = g_settings.controls[@"choose:language"];
    show_text([form(NO, @"en") stringByAppendingString:@"G\t\t\nR\tmore\tMore\t\t0\nC\tswitch\tmore\t1\n"]);
    NSView *now = g_settings.controls[@"choose:language"];
    check(now != was && g_menu == m && m.open && m.owner == now && m.sheet.accessibilityParent == now && [now.accessibilityChildren containsObject:m.sheet], @"an open menu belongs to the new button when its page is made anew");
    [m end];
}

// A language that starts from the other side comes while a file is being edited, and Settings opens again without the search.
static void turned(void) {
    NSString *file = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"bloodcast-%d.tsv", getpid()]], *draft;
    [@"a\turl\tb\n" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
    show(NO, @"en");
    g_editor = [BloodcastEditor new];
    [g_editor open:(NSButton *)g_settings.controls[@"switch:login"] ?: (NSButton *)g_settings.controls[@"choose:language"] path:file title:@"File" help:@""];
    draft = g_editor.draft;
    [g_editor.text insertText:@"more" replacementRange:NSMakeRange(0, 0)];
    BOOL dirty = g_editor.dirty;
    speak(@"he");
    show(NO, @"he");
    check(dirty && !g_editor && [[NSString stringWithContentsOfFile:draft encoding:NSUTF8StringEncoding error:nil] hasPrefix:@"more"], @"a file that was being edited is kept as a draft when the window turns round, and holds nothing up");
    for (NSString *f in @[file, draft]) [NSFileManager.defaultManager removeItemAtPath:f error:nil];
    speak(@"");
    show(NO, @"en");
    g_flowing = YES;
    NSData *d = [form(NO, @"en") dataUsingEncoding:NSUTF8StringEncoding];
    bloodcast_form_open(d.bytes, d.length);
    check(g_settings.window.alphaValue == 1, @"Settings is there when the search that it was to come out of is not");
    g_flowing = NO;
}

// A draft that cannot be written leaves the editor saying so.
static void draft_trouble(void) {
    NSString *file = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"bloodcast-draft-%d.tsv", getpid()]];
    NSString *draft = [[file stringByDeletingLastPathComponent] stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.draft", file.lastPathComponent]];
    [@"a\turl\tb\n" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [NSFileManager.defaultManager createDirectoryAtPath:draft withIntermediateDirectories:YES attributes:nil error:nil];
    show(NO, @"en");
    g_editor = [BloodcastEditor new];
    [g_editor open:(NSButton *)g_settings.controls[@"switch:login"] ?: (NSButton *)g_settings.controls[@"choose:language"] path:file title:@"File" help:@""];
    [g_editor.text insertText:@"more" replacementRange:NSMakeRange(0, 0)];
    [g_editor performSelector:@selector(keep)];
    [g_editor performSelector:@selector(tell_foot)];
    check([g_editor.foot.stringValue isEqual:W(@"Could not be saved. What you typed is still here")] && [g_editor.foot.textColor isEqual:NSColor.systemRedColor], @"a draft that cannot be written is told while what was typed is still there");
    [g_editor end];
    [NSFileManager.defaultManager removeItemAtPath:draft error:nil];
    [NSFileManager.defaultManager removeItemAtPath:file error:nil];
}

// A link that leads nowhere now, for example to a disk that is not there, is no missing file: a new one would take its place.
static void lost_link(void) {
    NSString *file = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"bloodcast-link-%d.tsv", getpid()]];
    NSFileManager *files = NSFileManager.defaultManager;
    [files createSymbolicLinkAtPath:file withDestinationPath:@"/nowhere/at/all.tsv" error:nil];
    show(NO, @"en");
    g_editor = [BloodcastEditor new];
    [g_editor open:(NSButton *)g_settings.controls[@"switch:login"] ?: (NSButton *)g_settings.controls[@"choose:language"] path:file title:@"File" help:@""];
    check(!g_editor.text.editable, @"a link that leads nowhere is not edited as an empty file");
    [g_editor end];
    unlink(file.fileSystemRepresentation);
}

// What is wrong in the file is told and its line marked in any language, whatever colon that has.
static void wrong_line(void) {
    NSString *file = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"bloodcast-wrong-%d.tsv", getpid()]], *name = file.lastPathComponent;
    [@"a\turl\tb\nc\n" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
    for (NSArray<NSString *> *l in @[@[@"en", @": line 2 is short"], @[@"fr", @"\u00A0: la ligne 2 est courte"], @[@"zh-Hans", @"：第 2 行太短"], @[@"he", @": שורה 2 קצרה"]]) {
        speak([l[0] isEqual:@"en"] ? @"" : l[0]);
        show_text([form(NO, l[0]) stringByAppendingFormat:@"P\t%@%@%@\t%@\t2\nP\tother.tsv: line 1\tother.tsv\t1\n", [l[0] isEqual:@"he"] ? @"\u200F" : @"", name, l[1], name]);
        g_editor = [BloodcastEditor new];
        [g_editor open:(NSButton *)g_settings.controls[@"choose:language"] path:file title:@"File" help:@""];
        [g_editor found:g_settings.problems];
        NSLayoutManager *m = g_editor.text.layoutManager;
        check([g_editor.foot.stringValue hasSuffix:[l[1] substringFromIndex:l[1].length - 5]] && ![g_editor.foot.stringValue containsString:name] && ![g_editor.foot.stringValue hasPrefix:@":"]
            && [m temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:9 effectiveRange:NULL] && ![m temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:0 effectiveRange:NULL],
            [@"a faulty line is told and marked: " stringByAppendingString:g_editor.foot.stringValue]);
        [g_editor end];
    }
    speak(@"");
    [NSFileManager.defaultManager removeItemAtPath:file error:nil];
}

// A long file name stays clear of the buttons of the editor.
static void editor_wide(void) {
    NSString *dir = NSTemporaryDirectory();
    NSString *title = [@"" stringByPaddingToLength:120 withString:@"Edit the commands and links " startingAtIndex:0];
    NSString *name = [[@"" stringByPaddingToLength:200 withString:@"a-very-long-file-name-" startingAtIndex:0] stringByAppendingString:@".tsv"];
    NSString *file = [dir stringByAppendingPathComponent:name];
    [@"a\turl\tb\n" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
    show(NO, @"en");
    g_editor = [BloodcastEditor new];
    [g_editor open:(NSButton *)g_settings.controls[@"choose:language"] path:file title:title help:@""];
    [g_settings.window.contentView layoutSubtreeIfNeeded];
    NSView *sheet = g_editor.sheet;
    // As they look: a button of macOS 15 has an empty edge.
    NSRect (^seen)(NSView *) = ^(NSView *v) { return [v.superview convertRect:[v alignmentRectForFrame:v.frame] toView:sheet]; };
    NSRect save = seen(g_editor.save);
    NSMutableArray<NSView *> *all = [NSMutableArray arrayWithObject:sheet];
    for (NSUInteger i = 0; i < all.count; i++) [all addObjectsFromArray:((NSView *)all[i]).subviews];
    BOOL fine = YES;
    for (NSView *v in all) if ([v isKindOfClass:NSTextField.class]) {
        NSTextField *t = (NSTextField *)v;
        if (![t.stringValue isEqualToString:title] && ![t.stringValue isEqualToString:name]) continue;
        NSRect r = seen(t);
        BOOL clear = NSMaxX(r) <= NSMinX(save) - 8 && NSMinX(r) >= 0 && NSMinY(r) >= 0 && NSMaxY(r) <= sheet.bounds.size.height;
        if (!clear) printf("      %s, save at %s, sheet %s\n", NSStringFromRect(r).UTF8String, NSStringFromRect(save).UTF8String, NSStringFromRect(sheet.bounds).UTF8String);
        fine &= clear;
    }
    check(fine, @"a long title and file name stay clear of the buttons of the editor");
    NSString *draft = g_editor.draft;
    [g_editor end];
    for (NSString *f in @[file, draft]) [NSFileManager.defaultManager removeItemAtPath:f error:nil];
}

static void press_at(NSPoint p, NSTimeInterval lasts) {
    NSWindow *w = g_settings.window;
    for (int up = 0; up < 2; up++) {
        NSEvent *e = [NSEvent mouseEventWithType:up ? NSEventTypeLeftMouseUp : NSEventTypeLeftMouseDown location:p modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                    windowNumber:w.windowNumber context:nil eventNumber:1 clickCount:1 pressure:!up];
        if (!up || !g_menu.open) [w sendEvent:e];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:up ? 0.1 : lasts]];
    }
}

// The arrow for Back lists the way below itself, and leaves nothing behind.
static void lists_the_way(void) {
    for (NSString *tongue in @[@"en", @"he"]) {
        speak(tongue);
        show_text([form(NO, tongue) stringByAppendingString:@"Y\tBloodcast\nY\tAbout\nY\tClipboard\n"]);
        const NSUInteger before = g_settings.window.contentView.subviews.count;
        const NSRect at = [g_settings.window convertRectToScreen:[g_settings back_place]];
        check(at.size.width > 20 && at.size.width < 60, @"the arrow for Back is found in the title bar");
        [g_settings list_way];
        BloodcastMenu *m = g_menu;
        const NSRect to = [m.panel convertRectToScreen:m.to];
        check(m.open && m.lines.count == 3 && m.sel == 2 && m.mark, @"the way is listed, with where it is now at the end");
        check(NSMaxY(to) < NSMinY(at) && fabs(bloodcast_from_right() ? NSMaxX(to) - NSMaxX(at) : NSMinX(to) - NSMinX(at)) < 6, @"the list opens below the arrow");
        [g_events removeAllObjects];
        m.lines[0].take();
        [m end];
        check([g_events isEqual:@[@"way\t0"]] && !g_menu && g_settings.window.contentView.subviews.count == before, @"a choice in it goes there, and nothing is left of the list");
    }
    speak(@"");
    show_text([form(NO, @"en") stringByAppendingString:@"Y\tBloodcast\nY\tAbout\n"]);
    for (int held = 0; held < 2; held++) {
        const NSRect at = [g_settings back_place];
        [g_events removeAllObjects];
        press_at(NSMakePoint(NSMidX(at), NSMidY(at)), held ? 0.5 : 0.1);
        check(!!g_menu.open == held && !g_events.count, held ? @"holding the arrow lists the way" : @"a short press lists nothing");
        [g_menu end];
    }
    show(NO, @"en");
    [g_settings list_way];
    check(!g_menu, @"without a way there is nothing to list");
}

@interface MadeUpSearch : NSPanel
@end
@implementation MadeUpSearch
- (BOOL)isVisible { return YES; }
@end
static BOOL no(id self, SEL name) { (void)self, (void)name; return NO; }

// Settings comes out of the search, and is closed before it is there.
static void closed_early(void) {
    Method m = class_getInstanceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(accessibilityDisplayShouldReduceMotion));
    IMP was = method_setImplementation(m, (IMP)no);
    bloodcast_form_close();
    g_palette = [[MadeUpSearch alloc] initWithContentRect:NSMakeRect(-20000, -20000, 760, 500) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
    g_flowing = YES;
    BloodcastSettings *closed;
    @autoreleasepool {
        NSData *d = [form(NO, @"en") dataUsingEncoding:NSUTF8StringEncoding];
        bloodcast_form_open(d.bytes, d.length);
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        closed = g_settings;
        bloodcast_form_close();
    }
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    check(!closed.flow.beat, @"nothing moves any more in a window that was closed while it came out of the search");
    bloodcast_flow_reset();
    g_palette = nil;
    method_setImplementation(m, was);
}

// Asking a closed Settings window to go back does nothing.
static void flow_without_settings(void) {
    bloodcast_form_close();
    bloodcast_flow_back();
    check(bloodcast_flow_state() == 0, @"asking for Settings to go back without a window changes nothing");
    bloodcast_flow_reset();
}

static NSView *first(NSView *v, NSString *name) {
    if ([v.className isEqual:name]) return v;
    for (NSView *x in v.subviews) { NSView *found = first(x, name); if (found) return found; }
    return nil;
}
static NSNumber *bend_in(CALayer *l) {
    for (NSObject *f in l.filters) if ([[f valueForKey:@"name"] isEqual:@"glassBackground"]) return [l valueForKeyPath:@"filters.glassBackground.inputInnerRefractionAmount"];
    for (CALayer *x in l.sublayers) { NSNumber *found = bend_in(x); if (found) return found; }
    return nil;
}

// The window has the shade and the glass that liquid.m gives to the search, also after it became larger.
static void glass(void) {
    NSWindow *w = g_settings.window;
    BloodcastShade *shade = (BloodcastShade *)first(w.contentView, @"BloodcastShade");
    BOOL same = shade != nil;
    for (int i = 0; i < 2; i++) {
        [w setContentSize:NSMakeSize(780 + 60 * i, 560 + 140 * i)];
        [w layoutIfNeeded];
        [w displayIfNeeded];
        CAGradientLayer *l = [CAGradientLayer layer];
        bloodcast_shade(l, shade.bounds, !is_dark(shade.effectiveAppearance));
        same = same && CGRectEqualToRect(shade.paint.frame, w.contentView.bounds) && [shade.paint.colors isEqual:l.colors] && [shade.paint.locations isEqual:l.locations];
    }
    check(same, @"the shade of Settings is that of the search, in any size");
    [CATransaction flush];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    NSNumber *bend = bend_in(first(w.contentView, @"NSGlassEffectView").layer);
    if (bend) check(bend.floatValue == -150, @"and its glass bends as far");
    else puts("skip  this macOS makes its glass in another way");
    [w setContentSize:NSMakeSize(780, 560)];
}

// What settings.blood writes for the page Appearance, with a style and the bubbles that are on.
static NSString *looks(NSString *style, NSArray<NSString *> *on, NSString *note) {
    NSArray *all = @[@[@"clipboard", @"Clipboard History"], @[@"files", @"Files"], @[@"screenshots", @"Screenshots"], @[@"snippets", @"Snippets"], @[@"emoji", @"Emoji & Symbols"], @[@"apps", @"All Apps"]];
    NSMutableString *s = [NSMutableString stringWithFormat:@"W\t0\t\t\t\t0\t0\t%@\tAppearance\t0\t\t0\nS\tGeneral\tsettings\nG\t\t\nV\t0\tPicture of it\t%@\tno\tSearch, calculate, or convert\tSearch\tsearch\t%lu", note, style, on.count];
    for (NSArray *v in all) [s appendFormat:@"\tfolder\t%@", v[1]];
    [s appendString:@"\t|"];
    for (NSArray *v in all) [s appendFormat:@"\tfolder\t%@\tView\t2", v[1]];
    [s appendString:@"\tfolder\tNotes\tApp\t3"];
    [s appendFormat:@"\nR\tsearch_bar\tOpen as\t\t0\nC\tpick\tsearch_bar\t%@\toff\tWindow\tlist\tBar with List\tbubbles\tBar with Bubbles\n", style];
    if ([style isEqual:@"bubbles"]) {
        [s appendString:@"R\tbubbles\tBubbles\t\t0\nC\ttick\tbubble"];
        for (NSArray *v in all) [s appendFormat:@"\t%@\tfolder\t%@\t%d", v[0], v[1], [on containsObject:v[0]]];
        [s appendString:@"\n"];
    }
    return s;
}
static void go(double seconds) { [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }
// As the screen would do it, which a window that is not shown has not. The clock of the picture goes with it, or a busy Mac
// would have played further than was asked.
static void turn(NSView *stage, double seconds) {
    static double begun, played;
    if ([[stage valueForKey:@"began"] doubleValue] != begun) played = 0;
    for (int i = 0; i < seconds * 60; i++) {
        const double now = CACurrentMediaTime();
        begun = now - (played += 1.0 / 60);
        [stage setValue:@(begun) forKey:@"began"];
        [stage setValue:@(now - 1.0 / 60) forKey:@"last"];
        [stage performSelector:@selector(turn:) withObject:nil];
    }
}
// How high the search in the picture is now.
static CGFloat search_high(NSView *stage) {
    CGFloat high = 0;
    for (CALayer *l in stage.layer.sublayers) if ([l isKindOfClass:CAShapeLayer.class]) high = fmax(high, CGPathGetBoundingBox(((CAShapeLayer *)l).path).size.height);
    return high;
}
static void tap(BloodcastPick *p, NSInteger at) { [p setSelected:![p isSelectedForSegment:at] forSegment:at]; [p sendAction:p.action to:p.target]; }

static void appearance(void) {
    show_text(looks(@"off", @[@"clipboard", @"files"], @""));
    [g_settings.window.contentView layoutSubtreeIfNeeded];
    NSView *stage = g_settings.stage;
    check([stage.accessibilityRole isEqual:NSAccessibilityImageRole] && [stage.accessibilityLabel isEqual:@"Picture of it"], @"the picture is read as one thing");
    const CGFloat window = search_high(stage);
    show_text(looks(@"bubbles", @[@"clipboard", @"files"], @""));
    check(g_settings.stage == stage, @"another style makes new rows around the same picture");
    // The picture had begun to play the other style.
    turn(stage, 0.4);
    check(search_high(stage) < window / 3, [NSString stringWithFormat:@"and it shows that style at once: %.0f high, from %.0f", search_high(stage), window]);
    show_text(looks(@"bubbles", @[@"clipboard", @"files"], @"A note"));
    turn(stage, 0.05);
    check(g_settings.stage == stage && search_high(stage) < window / 3, @"a note does not start it again");
    BloodcastPick *ticks = (BloodcastPick *)g_settings.controls[@"tick:bubble"];
    [g_events removeAllObjects];
    tap(ticks, 4);
    check([g_events isEqual:@[@"bubble:emoji\t"]], [@"a click on a bubble tells which: " stringByAppendingString:[g_events componentsJoinedByString:@", "]]);
    show_text(looks(@"bubbles", @[@"files"], @""));
    check(g_settings.controls[@"tick:bubble"] == ticks && ![ticks isSelectedForSegment:0] && [ticks isSelectedForSegment:1] && ![ticks isSelectedForSegment:4], @"the same buttons follow what is chosen");
    [g_events removeAllObjects];
    tap(ticks, 1);
    check(!g_events.count && [ticks isSelectedForSegment:1], @"and the last one stays");
    show_text(looks(@"off", @[@"files"], @""));
    turn(stage, 0.6);
    check(search_high(stage) <= stage.bounds.size.height - 30, @"the window has its lower edge in the picture");
}

// What destroys something is asked about in its row, with Cancel chosen.
static void question(void) {
    NSString *(^page)(BOOL) = ^(BOOL asks) { return [NSString stringWithFormat:@"W\t0\t\t\t\t0\t0\t\tClipboard\t0\t\t0\nS\tClipboard\tsettings\nG\t\t\n%@", asks ? @"R\thistory\tClear all clipboard history?\t\t0\nC\tpush\tcancel\tCancel\t0\nC\tpush\tclear\tClear History\t1\n" : @"R\thistory\tClear history\t2 items\t0\nC\tpush\tclear\tClear\t0\n"]; };
    show_text(page(NO));
    [g_settings.window makeFirstResponder:g_settings.controls[@"push:clear"]];
    show_text(page(YES));
    NSButton *keep = (NSButton *)g_settings.controls[@"push:cancel"], *clear = (NSButton *)g_settings.controls[@"push:clear"];
    check([keep.keyEquivalent isEqual:@"\r"] && !clear.keyEquivalent.length && clear.hasDestructiveAction && g_settings.window.firstResponder != clear, @"a question has Cancel chosen, and Return never clears");
    [g_events removeAllObjects];
    [g_settings.window cancelOperation:nil];
    check([g_events isEqual:@[@"cancel\t"]] && g_settings.window, @"Esc answers it and leaves the window open");
    show_text(page(NO));
    check(!((NSButton *)g_settings.controls[@"push:clear"]).hasDestructiveAction, @"and then the row is as it was");
    NSString *(^history)(BOOL) = ^(BOOL asks) { return [NSString stringWithFormat:@"W\t0\t\t\t\t0\t0\t\tClipboard\t0\t\t0\nS\tClipboard\tsettings\nG\t\t\n%@", asks ? @"R\tclipboard\tClear all clipboard history?\t\t0\nC\tpush\tcancel\tCancel\t0\nC\tpush\tswitch:clipboard\tClear History\t1\n" : @"R\tclipboard\tClipboard history\t\t0\nC\tswitch\tswitch:clipboard\t1\n"]; };
    for (int i = 0; i < 2; i++) show_text(history(i == 0));
    check(g_settings.window.firstResponder == g_settings.controls[@"switch:switch:clipboard"], @"a switch that asked has the keyboard again after the answer");
}

// In every language the name of a row is on one line, also in the smallest window.
static void narrow(void) {
    [g_settings.window setContentSize:NSMakeSize(700, 420)];
    NSMutableArray *bad = [NSMutableArray array];
    for (NSArray *l in languages()) {
        if ([l[0] isEqual:@"auto"] || [l[0] isEqual:@"long"]) continue;
        speak([l[0] isEqual:@"en"] ? @"" : l[0]);
        NSString *text = [NSString stringWithFormat:@"W\t0\t\t\t\t0\t0\t\t%@\t0\t\t0\nS\tGeneral\tsettings\nG\t\t\nR\tsearch_bar\t%@\t\t0\nC\tpick\tsearch_bar\toff\toff\t%@\tlist\t%@\tbubbles\t%@\n", W(@"General"), W(@"Open as"), W(@"Window"), W(@"Bar with List"), W(@"Bar with Bubbles")];
        show_text(text);
        [g_settings.window.contentView layoutSubtreeIfNeeded];
        NSView *pick = g_settings.controls[@"pick:search_bar"], *row = pick.superview;
        while (row && !NSEqualRects(row.bounds, NSZeroRect) && row.bounds.size.width < 380) row = row.superview;
        NSRect p = [row convertRect:pick.bounds fromView:pick];
        BOOL fine = p.origin.x >= -1 && NSMaxX(p) <= row.bounds.size.width + 1;
        NSMutableArray *fields = [NSMutableArray array];
        for (NSView *v in row.subviews) [fields addObject:v];
        for (NSUInteger i = 0; i < fields.count; i++) {
            [fields addObjectsFromArray:((NSView *)fields[i]).subviews];
            if (![fields[i] isKindOfClass:NSTextField.class] || ![((NSTextField *)fields[i]).stringValue isEqual:W(@"Open as")]) continue;
            NSTextField *f = fields[i];
            NSRect at = [row convertRect:f.bounds fromView:f];
            fine &= f.bounds.size.height < 24 && f.bounds.size.width >= f.attributedStringValue.size.width - 1 && !NSIntersectsRect(NSInsetRect(at, 1, 1), NSInsetRect(p, 1, 1));
        }
        if (!fine) [bad addObject:l[0]];
    }
    check(!bad.count, [NSString stringWithFormat:@"each name and its choices have room in the smallest window%@", bad.count ? [@", but not in " stringByAppendingString:[bad componentsJoinedByString:@", "]] : @""]);
    [g_settings.window setContentSize:NSMakeSize(780, 560)];
    speak(@"");
}

// The key that types `k` with Command, wherever it is on this keyboard.
static NSEvent *press(NSString *k, NSEventModifierFlags mods) {
    NSEvent *e = nil;
    for (unsigned short code = 0; code < 50 && ![[e charactersByApplyingModifiers:NSEventModifierFlagCommand] isEqual:k]; code++) e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods timestamp:0 windowNumber:g_settings.window.windowNumber context:nil characters:k charactersIgnoringModifiers:k isARepeat:NO keyCode:code];
    return e;
}
static void held_escape(void) {
    show(NO, @"en");
    NSEvent *(^esc)(BOOL) = ^(BOOL again) { return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:g_settings.window.windowNumber context:nil characters:@"\e" charactersIgnoringModifiers:@"\e" isARepeat:again keyCode:53]; };
    [g_settings.window makeFirstResponder:g_settings.find];
    [g_events removeAllObjects];
    [g_settings.window sendEvent:esc(YES)];
    check(!g_events.count, @"Esc that is still held from before does not close the window");
    [g_settings.window sendEvent:esc(NO)];
    check([g_events containsObject:@"leave\t"], [@"and pressed anew it does: " stringByAppendingString:[g_events componentsJoinedByString:@", "]]);
}
// A key of "Dvorak - QWERTY Command", or of a French keyboard: it types something else while Command is held, or a sign where others have a digit.
@interface Moved : NSEvent
@end
static NSString *g_with_command;
@implementation Moved
- (NSString *)charactersByApplyingModifiers:(NSEventModifierFlags)f { return f & NSEventModifierFlagCommand ? g_with_command : self.charactersIgnoringModifiers; }
@end
static void moved_keys(void) {
    show(NO, @"en");
    for (NSArray *one in @[@[@"u", @"f", @3, @"find"], @[@"\u0430", @"f", @3, @"find"], @[@"&", @"&", @18, @"page:0"], @[@"2", @"2", @19, @"page:1"]]) {
        NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:g_settings.window.windowNumber context:nil characters:one[0] charactersIgnoringModifiers:one[0] isARepeat:NO keyCode:[one[2] unsignedShortValue]];
        object_setClass(e, Moved.class);
        g_with_command = one[1];
        [g_settings.window makeFirstResponder:g_settings.side];
        [g_events removeAllObjects];
        [g_settings.window performKeyEquivalent:e];
        BOOL found = [one[3] isEqual:@"find"] ? g_settings.find.currentEditor != nil : [g_events containsObject:[one[3] stringByAppendingString:@"\t"]];
        check(found, [NSString stringWithFormat:@"Cmd and the key that types %@ is Cmd+%@: %@", one[0], one[1], one[3]]);
    }
    BloodcastKeys *k = [[BloodcastKeys alloc] initWithTarget:@"app:notes"];
    [k show:@"" recording:YES name:@"Notes"];
    for (NSNumber *mods in @[@(NSEventModifierFlagCommand), @(NSEventModifierFlagControl)]) {
        NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods.unsignedIntegerValue timestamp:0 windowNumber:0 context:nil characters:@"k" charactersIgnoringModifiers:@"k" isARepeat:NO keyCode:9];
        object_setClass(e, Moved.class);
        g_with_command = @"v";
        [g_events removeAllObjects];
        [k performKeyEquivalent:e];
        check([g_events isEqual:@[mods.unsignedIntegerValue == NSEventModifierFlagCommand ? @"chord\t1 118" : @"chord\t8 107"]], [@"a shortcut is recorded as the letter that the key has with those keys held: " stringByAppendingString:[g_events componentsJoinedByString:@", "]]);
    }
}
static void take_back(void) {
    show(NO, @"en");
    [g_events removeAllObjects];
    [g_settings.window makeFirstResponder:g_settings.side];
    [g_settings.window performKeyEquivalent:press(@"z", NSEventModifierFlagCommand)];
    [g_settings.window performKeyEquivalent:press(@"z", NSEventModifierFlagCommand | NSEventModifierFlagShift)];
    check([g_events isEqual:@[@"undo\t", @"redo\t"]], [@"Cmd+Z takes a change back, with Shift it makes it again: " stringByAppendingString:[g_events componentsJoinedByString:@", "]]);
    [g_events removeAllObjects];
    [g_settings.window makeFirstResponder:g_settings.find];
    [g_settings.window performKeyEquivalent:press(@"z", NSEventModifierFlagCommand)];
    check(![g_events containsObject:@"undo\t"], @"but in a field it is about what is typed");
}

// The picture runs with the screen while it plays, and that must not hold the window once it is closed.
static void let_go(void) {
    enum { TIMES = 10 };
    __weak NSView *stages[TIMES];
    bloodcast_form_close();
    for (int i = 0; i < TIMES; i++) @autoreleasepool {
        NSData *d = [looks(@"list", @[@"files"], @"") dataUsingEncoding:NSUTF8StringEncoding];
        bloodcast_form_open(d.bytes, d.length);
        // Some of them are still playing when the window is closed.
        [g_settings.window.contentView layoutSubtreeIfNeeded];
        stages[i] = g_settings.stage;
        go(i % 2 ? 0.02 : 0.1);
        bloodcast_form_close();
    }
    @autoreleasepool { go(0.6); }
    int left = 0;
    for (int i = 0; i < TIMES; i++) left += stages[i] != nil;
    check(!left, [NSString stringWithFormat:@"of %d pictures %d are left once their windows are closed", TIMES, left]);
}

static void same_problem(void) {
    NSString *note = @"Could not save";
    NSString *(^page)(NSString *, NSString *) = ^(NSString *items, NSString *turn) {
        return [NSString stringWithFormat:@"W\t0\t%@\t1\t\t0\t0\t\tClipboard\t0\t\t0\t%@\nS\tClipboard\tsettings\nG\t\t\nR\thistory\tClear history\t%@\t0\nC\tpush\tclear\tClear\t0\n", note, turn, items];
    };
    g_heard = nil;
    show_text(page(@"2 items", @"1"));
    check([g_heard isEqual:note], @"a problem is read aloud");
    g_heard = nil;
    show_text(page(@"3 items", @"1"));
    check(!g_heard, @"but not twice for one time");
    g_heard = nil;
    show_text(page(@"3 items", @"2"));
    check([g_heard isEqual:note], @"and again when the same problem happens again");
    show_text([NSString stringWithFormat:@"W\t0\t\t0\t\t0\t0\t\tClipboard\t0\t\t0\t2\nS\tClipboard\tsettings\nG\t\t\n"]);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 2) return 2;
        g_folder = @(argv[1]);
        [NSApplication sharedApplication];
        hide_windows();
        speak(@"");
        g_settings = [BloodcastSettings new];
        [g_settings build];
        glass();
        all_in(@"", @"in English");
        for (NSString *code in @[@"zh-Hans", @"he", @"zh-Hans", @"zh-Hant", @"zh-HK", @"zh-Hans", @"de", @""]) { speak(code); all_in(code, code.length ? [@"now in " stringByAppendingString:code] : @"in English again"); if (!code.length || [code isEqual:@"he"] || [code isEqual:@"zh-Hans"]) sides(code.length ? code : @"en"); }
        // The open page is told anew before anyone goes to another.
        show(NO, @"en");
        speak(@"zh-Hans");
        show(NO, @"zh-Hans");
        check([read_window() containsObject:@"语言"] && ![read_window() containsObject:@"Language"], @"General is in Simplified Chinese without leaving it");
        // What is looked for can be there in one language only.
        show(YES, @"zh-Hans");
        speak(@"");
        show(NO, @"en");
        NSMutableArray *none = [NSMutableArray array];
        for (NSString *l in [form(YES, @"en") componentsSeparatedByString:@"\n"]) if (![l hasPrefix:@"B"]) [none addObject:l];
        show_text([none componentsJoinedByString:@"\n"]);
        check(g_settings.table.numberOfRows == 0, @"a table that is empty in the new language is empty");
        menus();
        first_beat();
        held_keys();
        recording_is_said();
        signs_are_not_read();
        for (NSString *code in @[@"zh-Hans", @"he"]) picker(code);
        speak(@"");
        made_anew();
        turned();
        draft_trouble();
        lost_link();
        wrong_line();
        editor_wide();
    lists_the_way();
        // Another name for a page that has the same rows.
        g_long = YES;
        picker(@"zh-Hans");
        g_long = NO;
        speak(@"");
        appearance();
        question();
        same_problem();
        narrow();
        held_escape();
    moved_keys();
    take_back();
        let_go();
        closed_early();
        flow_without_settings();
    }
    return g_failed != 0;
}
