// The settings window: laid out as System Settings is, on the palette's glass, with the controls macOS has for it:
// a sidebar, grouped rows, a table, switches, pop-up buttons and search fields. `form` in settings.blood says what it shows, line by line, and this file
// only shows it. What the user does is queued as a key and a value until `bloodcast_form_event` asks for it.
#import "settings.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

BloodcastSettings *g_settings;
static NSSize g_size;
static void forget_shown(void);

static NSMutableArray<NSString *> *g_events;
void tell(NSString *key, NSString *value) {
    // A file dialog can outlast the window.
    if (!g_settings) return;
    // The control shows what the user did already. If Bloodcast decides otherwise it has to be put back, even
    // when `form` says the same as before.
    forget_shown();
    if (!g_events) g_events = [NSMutableArray array];
    [g_events addObject:[NSString stringWithFormat:@"%@\t%@", key, [value stringByReplacingOccurrencesOfString:@"\t" withString:@" "]]];
    bloodcast_wake_loop();
}

#pragma mark The window

// What came of the last change, over the page. A press on it goes to what is below.
@interface BloodcastNote : NSVisualEffectView
@end
@implementation BloodcastNote
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
@end

#pragma mark The window itself

NSView *bloodcast_window_glass(void) {
    NSView *v = [NSView new], *back = nil;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSGlassEffectView *g = [NSGlassEffectView new];
        g.style = NSGlassEffectViewStyleClear;
        g.cornerRadius = 26;
        back = g;
    }
#endif
    if (!back) {
        NSVisualEffectView *e = [NSVisualEffectView new];
        e.material = NSVisualEffectMaterialPopover; // as Blood has it
        e.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        e.state = NSVisualEffectStateActive;
        back = e;
    }
    BloodcastShade *shade = [BloodcastShade new];
    shade.wantsLayer = YES;
    for (NSView *x in @[back, shade]) { x.frame = v.bounds; x.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable; [v addSubview:x]; }
    return v;
}

// Has its scroll bar on the left in a language that starts from the right, as macOS does in one of its own.
@interface BloodcastScroll : NSScrollView
@end
@implementation BloodcastScroll
- (void)tile {
    [super tile];
    NSRect bar = self.verticalScroller.frame, in = self.contentView.frame;
    CGFloat w = self.bounds.size.width;
    if (!bloodcast_from_right() || NSMidX(bar) < w / 2) return;
    bar.origin.x = w - NSMaxX(bar);
    in.origin.x = w - NSMaxX(in);
    self.verticalScroller.frame = bar;
    self.contentView.frame = in;
}
@end

@interface BloodcastSettingsWindow : NSWindow
@property(nonatomic) BloodcastHalo *halo;
// Whether the keyboard got to where it is by Tab.
@property(nonatomic) BOOL tabbed;
@end
@implementation BloodcastSettingsWindow
// The buttons in its corner go with the sidebar.
- (NSUserInterfaceLayoutDirection)windowTitlebarLayoutDirection { return NSApp.userInterfaceLayoutDirection; }
// Esc leaves, as it always did, unless a field or a recording has a use for it.
- (void)cancelOperation:(id)sender { (void)sender; if (g_editor) [g_editor leave:nil]; else [(BloodcastSettings *)self.delegate step_out]; }
// The pill is brighter while the arrow keys go through the pages.
- (BOOL)makeFirstResponder:(NSResponder *)r {
    BOOL done = [super makeFirstResponder:r];
    BloodcastSettings *s = (BloodcastSettings *)self.delegate;
    s.pill.lit = self.firstResponder == s.side;
    NSEvent *e = NSApp.currentEvent;
    if (e.type == NSEventTypeKeyDown) { if (e.keyCode == 48) self.tabbed = YES; }
    else if (e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeLeftMouseUp) self.tabbed = NO;
    [self mark];
    return done;
}
// Moves the halo to what has the keyboard.
- (void)mark {
    [self.halo removeFromSuperview];
    self.halo = nil;
    NSView *v = (NSView *)self.firstResponder;
    if ([v isKindOfClass:NSText.class] && ((NSText *)v).fieldEditor) {
        ((NSText *)v).drawsBackground = NO;
        v = (NSView *)((NSText *)v).delegate;
    }
    if (!self.keyWindow || ![v isKindOfClass:NSControl.class] || [v isKindOfClass:NSTableView.class] || ![v isDescendantOf:self.contentView]) return;
    BOOL field = [v isKindOfClass:NSTextField.class];
    if (!field && (!self.tabbed || ([v isKindOfClass:BloodcastKeys.class] && ((BloodcastKeys *)v).recording))) return;
    CGFloat out = field ? 0 : 3;
    BOOL pill = [v.superview isKindOfClass:BloodcastWell.class];
    if (pill) v = v.superview;
    BloodcastHalo *h = [BloodcastHalo new];
    h.wantsLayer = YES;
    h.soft = field;
    h.radius = [v isKindOfClass:NSSwitch.class] || [v isKindOfClass:BloodcastLargeKeys.class] || [v isKindOfClass:BloodcastPlus.class] || [v isKindOfClass:BloodcastPick.class] || pill ? 100 : field ? 6 : 9;
    h.translatesAutoresizingMaskIntoConstraints = NO;
    [v.superview addSubview:h positioned:NSWindowAbove relativeTo:v];
    [NSLayoutConstraint activateConstraints:@[
        [h.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:-out], [h.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:out],
        [h.topAnchor constraintEqualToAnchor:v.topAnchor constant:-out], [h.bottomAnchor constraintEqualToAnchor:v.bottomAnchor constant:out],
    ]];
    self.halo = h;
}
- (BOOL)performKeyEquivalent:(NSEvent *)e {
    if ([super performKeyEquivalent:e]) return YES;
    const NSEventModifierFlags mods = e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl);
    // A field takes back what was typed in it, and everywhere else the last change of a setting is taken back.
    if ((mods & ~NSEventModifierFlagShift) == NSEventModifierFlagCommand && !g_editor && ![self.firstResponder isKindOfClass:NSText.class] && [[e charactersByApplyingModifiers:NSEventModifierFlagCommand].lowercaseString isEqualToString:@"z"]) {
        tell(mods & NSEventModifierFlagShift ? @"redo" : @"undo", @"");
        return YES;
    }
    if (mods != NSEventModifierFlagCommand) return NO;
    // What the key types with Command is what macOS goes by: a Russian keyboard has Latin letters then, and "Dvorak - QWERTY
    // Command" others than without it.
    NSString *k = [e charactersByApplyingModifiers:NSEventModifierFlagCommand].lowercaseString;
    if (!k.length) k = e.charactersIgnoringModifiers;
    unichar c = k.length ? [k characterAtIndex:0] : 0;
    // A digit that takes Shift goes by its place, as `shortcut_char` in prefs.blood does it.
    if (!is_plain(c) && c != '[' && c != ']') {
        static const unsigned short digits[] = { 18, 19, 20, 21, 23, 22, 26 };
        for (int i = 0; i < 7; i++) if (e.keyCode == digits[i]) c = '1' + i;
    }
    // The page below the editor stays.
    if (g_editor) return (c >= '1' && c <= '7') || c == '[' || c == ']' || c == 'r' || c == 'f' || c == 's';
    if (c >= '1' && c <= '7') tell([NSString stringWithFormat:@"page:%d", c - '1'], @"");
    else if (c == '[') tell(@"back", @"");
    else if (c == ']') tell(@"forward", @"");
    else if (c == 'r') tell(@"reload", @"");
    else if (c == 'f') {
        BloodcastSettings *s = (BloodcastSettings *)self.delegate;
        [self makeFirstResponder:s.grid.hidden ? s.find : s.find_target];
    } else return NO;
    return YES;
}
@end

#include "settings_way.inc"

static void forget_shown(void) { g_settings.last = nil; }

// Whether macOS still has to give Bloodcast the menu bar, now that it has a Dock icon.
static bool lacks_menu_bar(void) {
    return NSApp.activationPolicy == NSApplicationActivationPolicyRegular && NSWorkspace.sharedWorkspace.menuBarOwningApplication.processIdentifier != getpid();
}

// macOS gives the menu bar to an app as it comes to the front. One that is there already when it gets its Dock icon, as when the
// palette turns into Settings, has to come there once more: after the Dock, which shows nothing when it is in front.
static void bloodcast_ask_menu_bar(void) {
    if (NSApp.active && lacks_menu_bar()) [[NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"].firstObject activateWithOptions:0];
}

// Brings a window in front of everything, and tries again until macOS has done it.
static void bloodcast_come_forward(NSWindow *w, int tries) {
    if (NSApp.hidden) [NSApp unhideWithoutActivation];
    if (w.miniaturized) [w deminiaturize:nil];
    [w makeKeyAndOrderFront:nil];
    [w orderFrontRegardless];
    if (!NSApp.active) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
        [NSRunningApplication.currentApplication activateWithOptions:NSApplicationActivateAllWindows];
    }
    if (tries <= 0) return;
    __weak NSWindow *same = w;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        // It may be closed by now.
        NSWindow *w = same;
        if (!w.visible || w.miniaturized || (bloodcast_palette_window().visible && !g_flowing)) return;
        if (!(NSApp.active && w.keyWindow && !NSApp.hidden && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == getpid()) || lacks_menu_bar()) bloodcast_come_forward(w, tries - 1);
    });
}

@implementation BloodcastSettings

- (void)build {
    NSWindow *w = [[BloodcastSettingsWindow alloc] initWithContentRect:NSMakeRect(0, 0, 780, 560)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView
        backing:NSBackingStoreBuffered defer:YES];
    self.window = w;
    self.from_right = bloodcast_from_right();
    w.releasedWhenClosed = NO;
    w.title = W(@"Bloodcast Settings");
    w.delegate = self;
    w.toolbarStyle = NSWindowToolbarStyleUnified;
    w.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenNone;
    w.contentMinSize = NSMakeSize(700, 420);
    w.titleVisibility = NSWindowTitleHidden;
    w.titlebarAppearsTransparent = YES;
    w.opaque = NO;
    w.backgroundColor = NSColor.clearColor;
    w.movableByWindowBackground = YES;
    w.restorable = NO;

    NSView *all = [NSView new], *left = [self sidebar], *right = [self page], *glass = bloodcast_window_glass();
    for (NSView *v in @[glass, left, right]) { v.translatesAutoresizingMaskIntoConstraints = NO; [all addSubview:v]; }
    [NSLayoutConstraint activateConstraints:@[
        [glass.leadingAnchor constraintEqualToAnchor:all.leadingAnchor], [glass.trailingAnchor constraintEqualToAnchor:all.trailingAnchor],
        [glass.topAnchor constraintEqualToAnchor:all.topAnchor], [glass.bottomAnchor constraintEqualToAnchor:all.bottomAnchor],
        self.left_at = [left.leadingAnchor constraintEqualToAnchor:all.leadingAnchor], [left.topAnchor constraintEqualToAnchor:all.topAnchor],
        [left.bottomAnchor constraintEqualToAnchor:all.bottomAnchor], [left.widthAnchor constraintEqualToConstant:kSide],
        [right.leadingAnchor constraintEqualToAnchor:all.leadingAnchor constant:kSide], [right.trailingAnchor constraintEqualToAnchor:all.trailingAnchor],
        self.right_at = [right.topAnchor constraintEqualToAnchor:all.topAnchor], [right.heightAnchor constraintEqualToAnchor:all.heightAnchor],
    ]];
    self.left = left;
    self.right = right;
    w.contentView = all;

    NSToolbar *bar = [[NSToolbar alloc] initWithIdentifier:@"BloodcastSettings"];
    bar.delegate = self;
    bar.displayMode = NSToolbarDisplayModeIconOnly;
    bar.allowsUserCustomization = NO;
    w.toolbar = bar;
    [w setContentSize:NSMakeSize(780, 560)];
    // From the right, the toolbar of macOS starts below the buttons of the window instead of after them.
    [w layoutIfNeeded];
    NSView *room = self.room.firstItem;
    if (bloodcast_from_right() && room.window == w) self.room.constant += kSide + 12 - (w.frame.size.width - NSMinX([room convertRect:room.bounds toView:nil]));
    w.initialFirstResponder = self.side;
    // Pages come and go, and Tab has to find the controls of each.
    w.autorecalculatesKeyViewLoop = YES;
    self.controls = [NSMutableDictionary dictionary];
    self.subs = [NSMutableDictionary dictionary];
    self.files = [NSMutableDictionary dictionary];
    self.titles = [NSMutableDictionary dictionary];
    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self selector:@selector(look_again:) name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(look_again:) name:BloodcastLookChanged object:nil];
}

// The user wants more contrast, other glass or other icons.
- (void)look_again:(NSNotification *)n {
    (void)n;
    self.shape = nil;
    for (NSView *v in self.window.contentView.subviews) for (NSView *x in v.subviews) { x.needsLayout = YES; x.needsDisplay = YES; }
    tell(@"look", @"");
}

- (NSView *)sidebar {
    NSView *v = [NSView new];
    // A pane of its own, whose corners share their centers with the window's.
    BloodcastCard *pane = [BloodcastCard with:FacePane];
    [v addSubview:pane];
    self.find = [NSTextField textFieldWithString:@""];
    self.find.delegate = self;
    BloodcastWell *find = [BloodcastWell search:self.find];
    self.side = [NSTableView new];
    self.side.style = NSTableViewStylePlain;
    self.side.backgroundColor = NSColor.clearColor;
    self.side.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    self.side.focusRingType = NSFocusRingTypeNone;
    self.side.intercellSpacing = NSMakeSize(0, 2);
    self.side.headerView = nil;
    self.side.rowSizeStyle = NSTableViewRowSizeStyleCustom;
    self.side.rowHeight = kRowH;
    self.side.dataSource = self;
    self.side.delegate = self;
    self.side.allowsEmptySelection = YES;
    [self.side addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"page"]];
    // One pill glides to the chosen page, as the palette's highlight does.
    self.pill = [BloodcastCard with:FaceRow];
    self.pill.translatesAutoresizingMaskIntoConstraints = YES;
    self.pill.hidden = YES;
    [self.side addSubview:self.pill positioned:NSWindowBelow relativeTo:nil];
    NSScrollView *list = [NSScrollView new];
    list.documentView = self.side;
    list.drawsBackground = NO;
    list.translatesAutoresizingMaskIntoConstraints = NO;
    [v addSubview:find];
    [v addSubview:list];
    [NSLayoutConstraint activateConstraints:@[
        [pane.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:kEdge], [pane.trailingAnchor constraintEqualToAnchor:v.trailingAnchor],
        [pane.topAnchor constraintEqualToAnchor:v.topAnchor constant:kEdge], [pane.bottomAnchor constraintEqualToAnchor:v.bottomAnchor constant:-kEdge],
        [find.topAnchor constraintEqualToAnchor:v.topAnchor constant:kTop],
        [find.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:kEdge + kAside],
        [find.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-kAside],
        [list.topAnchor constraintEqualToAnchor:find.bottomAnchor constant:12],
        [list.leadingAnchor constraintEqualToAnchor:find.leadingAnchor],
        [list.trailingAnchor constraintEqualToAnchor:find.trailingAnchor],
        [list.bottomAnchor constraintEqualToAnchor:v.bottomAnchor],
    ]];
    return v;
}

- (NSView *)page {
    NSView *v = [NSView new];
    self.scroll = [BloodcastScroll new];
    self.scroll.hasVerticalScroller = YES;
    self.scroll.autohidesScrollers = YES;
    self.scroll.drawsBackground = NO;
    self.scroll.translatesAutoresizingMaskIntoConstraints = NO;
    self.scroll.automaticallyAdjustsContentInsets = NO;
    self.scroll.contentInsets = NSEdgeInsetsMake(kTop, 0, 0, 0);
    BloodcastFade *fade = [BloodcastFade new];
    fade.wantsLayer = YES;
    fade.translatesAutoresizingMaskIntoConstraints = NO;
    [fade addSubview:self.scroll];
    self.name = label(@"", 15, TYPE_LABEL, NSColor.labelColor);
    self.name.accessibilityRole = @"AXHeading";

    // The Shortcuts page: a table, with what narrows it above.
    self.head = [NSView new];
    self.head.translatesAutoresizingMaskIntoConstraints = NO;
    self.find_target = [NSTextField textFieldWithString:@""];
    self.find_target.delegate = self;
    BloodcastWell *find = [BloodcastWell search:self.find_target];
    self.shown = [[BloodcastPopup alloc] initWithFrame:NSZeroRect pullsDown:NO];
    self.shown.target = self;
    self.shown.focusRingType = NSFocusRingTypeNone;
    self.shown.action = @selector(narrow:);
    self.shown.translatesAutoresizingMaskIntoConstraints = NO;
    [self.shown setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [self.head addSubview:find];
    [self.head addSubview:self.shown];

    self.table = [NSTableView new];
    self.table.style = NSTableViewStyleInset;
    self.table.rowHeight = 36;
    self.table.usesAlternatingRowBackgroundColors = NO;
    self.table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    self.table.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    self.table.allowsColumnReordering = NO;
    self.table.backgroundColor = NSColor.clearColor;
    self.table.gridStyleMask = NSTableViewSolidHorizontalGridLineMask;
    self.table.dataSource = self;
    self.table.delegate = self;
    NSTableColumn *only = [[NSTableColumn alloc] initWithIdentifier:@"row"];
    only.minWidth = 300;
    [self.table addTableColumn:only];
    self.table.headerView = nil;
    self.grid = [BloodcastScroll new];
    self.grid.documentView = self.table;
    self.grid.hasVerticalScroller = YES;
    self.grid.autohidesScrollers = YES;
    self.grid.drawsBackground = NO;
    self.grid.translatesAutoresizingMaskIntoConstraints = NO;

    self.none = label(@"", 13, TYPE_TEXT, NSColor.secondaryLabelColor);
    self.none.hidden = YES;

    // What came of the last change floats over the page, so that nothing under the pointer moves.
    self.note_box = [BloodcastNote new];
    NSVisualEffectView *back = (NSVisualEffectView *)self.note_box;
    back.material = NSVisualEffectMaterialHUDWindow;
    back.blendingMode = NSVisualEffectBlendingModeWithinWindow;
    back.state = NSVisualEffectStateActive;
    back.wantsLayer = YES;
    back.layer.cornerRadius = 15;
    back.layer.masksToBounds = YES;
    back.translatesAutoresizingMaskIntoConstraints = NO;
    back.hidden = YES;
    // A warning says what to do about it, which can take two lines.
    self.note = paragraph(@"", 12, NSColor.labelColor);
    [back addSubview:self.note];

    for (NSView *x in @[fade, self.name, self.head, self.grid, self.none, back]) [v addSubview:x];
    NSLayoutGuide *safe = v.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [fade.topAnchor constraintEqualToAnchor:v.topAnchor], [fade.bottomAnchor constraintEqualToAnchor:v.bottomAnchor],
        [fade.leadingAnchor constraintEqualToAnchor:v.leadingAnchor], [fade.trailingAnchor constraintEqualToAnchor:v.trailingAnchor],
        [self.scroll.topAnchor constraintEqualToAnchor:fade.topAnchor], [self.scroll.bottomAnchor constraintEqualToAnchor:fade.bottomAnchor],
        [self.scroll.leadingAnchor constraintEqualToAnchor:fade.leadingAnchor], [self.scroll.trailingAnchor constraintEqualToAnchor:fade.trailingAnchor],
        [self.name.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:kMargin + kWays],
        [self.name.centerYAnchor constraintEqualToAnchor:v.topAnchor constant:kTop / 2],
        [self.head.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [self.head.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:kMargin],
        [self.head.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-kMargin],
        [self.head.heightAnchor constraintEqualToConstant:40],
        [find.leadingAnchor constraintEqualToAnchor:self.head.leadingAnchor],
        [find.centerYAnchor constraintEqualToAnchor:self.head.centerYAnchor],
        [self.shown.leadingAnchor constraintEqualToAnchor:find.trailingAnchor constant:10],
        [self.shown.trailingAnchor constraintEqualToAnchor:self.head.trailingAnchor],
        [self.shown.centerYAnchor constraintEqualToAnchor:self.head.centerYAnchor],
        [self.grid.topAnchor constraintEqualToAnchor:self.head.bottomAnchor constant:4],
        [self.grid.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:kMargin - 10],
        [self.grid.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-(kMargin - 10)],
        [self.grid.bottomAnchor constraintEqualToAnchor:v.bottomAnchor],
        [back.centerXAnchor constraintEqualToAnchor:v.centerXAnchor],
        [back.bottomAnchor constraintEqualToAnchor:v.bottomAnchor constant:-16],
        [self.none.centerXAnchor constraintEqualToAnchor:self.grid.centerXAnchor],
        [self.none.topAnchor constraintEqualToAnchor:self.grid.topAnchor constant:90],
        [self.none.widthAnchor constraintLessThanOrEqualToAnchor:self.grid.widthAnchor constant:-2 * kMargin],
        [back.widthAnchor constraintLessThanOrEqualToAnchor:v.widthAnchor constant:-40],
        [self.note.leadingAnchor constraintEqualToAnchor:back.leadingAnchor constant:14],
        [self.note.trailingAnchor constraintEqualToAnchor:back.trailingAnchor constant:-14],
        [self.note.topAnchor constraintEqualToAnchor:back.topAnchor constant:7],
        [self.note.bottomAnchor constraintEqualToAnchor:back.bottomAnchor constant:-7],
    ]];
    return v;
}

#pragma mark Toolbar

- (NSArray<NSToolbarItemIdentifier> *)toolbarDefaultItemIdentifiers:(NSToolbar *)bar { (void)bar; return @[@"room", @"ways"]; }
- (NSArray<NSToolbarItemIdentifier> *)toolbarAllowedItemIdentifiers:(NSToolbar *)bar { return [self toolbarDefaultItemIdentifiers:bar]; }
- (NSToolbarItem *)toolbar:(NSToolbar *)bar itemForItemIdentifier:(NSToolbarItemIdentifier)name willBeInsertedIntoToolbar:(BOOL)now {
    (void)bar; (void)now;
    if ([name isEqualToString:@"room"]) {
        // Up to where the page starts.
        NSToolbarItem *room = [[NSToolbarItem alloc] initWithItemIdentifier:name];
        room.view = [NSView new];
        self.room = [room.view.widthAnchor constraintEqualToConstant:kRoom];
        self.room.active = YES;
        [room.view.heightAnchor constraintEqualToConstant:1].active = YES;
        if (@available(macOS 26.0, *)) room.bordered = NO;
        return room;
    }
    if (![name isEqualToString:@"ways"]) return nil;
    NSImage *back = [NSImage imageWithSystemSymbolName:@"chevron.backward" accessibilityDescription:nil], *on = [NSImage imageWithSystemSymbolName:@"chevron.forward" accessibilityDescription:nil];
    // macOS makes them as wide as the names they begin with, which nobody sees. So they begin with the same in every language.
    self.ways = [NSToolbarItemGroup groupWithItemIdentifier:name images:@[back, on] selectionMode:NSToolbarItemGroupSelectionModeMomentary labels:@[@"Back", @"Forward"] target:self action:@selector(go:)];
    self.ways.autovalidates = NO;
    for (NSToolbarItem *i in self.ways.subitems) i.autovalidates = NO;
    [self name_ways];
    return self.ways;
}
- (void)name_ways {
    NSArray<NSToolbarItem *> *ways = self.ways.subitems;
    if (ways.count == 2) for (NSUInteger i = 0; i < 2; i++) ways[i].label = ways[i].image.accessibilityDescription = i ? W(@"Forward") : W(@"Back");
}
- (void)go:(NSToolbarItemGroup *)ways { if (g_held) return; if (g_editor) { [g_editor leave:nil]; return; } tell(ways.selectedIndex == 0 ? @"back" : @"forward", @""); }

#pragma mark What the user does

- (void)flip:(NSSwitch *)s { tell(s.identifier, s.state == NSControlStateValueOn ? @"1" : @"0"); }
- (void)push:(NSButton *)b {
    NSString *path = self.files[b.identifier];
    if (!path.length) { tell(b.identifier, @""); return; }
    if (g_editor) return;
    g_editor = [BloodcastEditor new];
    [g_editor open:b path:path title:self.titles[b.identifier] help:W(@"A name, Tab, url, shell or app, Tab, and what to open or run")];
    [g_editor found:self.problems];
}
- (void)choose:(NSPopUpButton *)p { tell(p.identifier, p.selectedItem.representedObject ?: @""); }
- (void)pick:(BloodcastPick *)p { tell(p.identifier, p.value); }
- (void)tick:(BloodcastPick *)p {
    NSString *what = p.clicked;
    if (what.length) tell([NSString stringWithFormat:@"%@:%@", p.identifier, what], @"");
}
- (void)narrow:(NSPopUpButton *)p { tell(@"shown", @(p.indexOfSelectedItem).stringValue); }
- (void)controlTextDidChange:(NSNotification *)n {
    if ([[n.object superview] isKindOfClass:BloodcastWell.class]) [(BloodcastWell *)[n.object superview] typed];
    if (n.object == self.find) tell(@"find", self.find.stringValue);
    if (n.object == self.find_target) tell(@"find_target", self.find_target.stringValue);
}
- (void)controlTextDidEndEditing:(NSNotification *)n {
    NSTextField *f = n.object;
    if (![f.identifier hasPrefix:@"alias:"]) return;
    NSString *target = [f.identifier substringFromIndex:6], *was = [self row_of:target][6];
    if (was && ![was isEqualToString:f.stringValue]) tell(f.identifier, f.stringValue);
    if ([n.userInfo[@"NSTextMovement"] integerValue] == NSTextMovementReturn) [self.window makeFirstResponder:self.table];
    dispatch_async(dispatch_get_main_queue(), ^{
        if ([self.opened isEqualToString:target] && ![self bind_of:target].alias.currentEditor) [self close_opened];
        [self hint:target];
    });
}
- (BOOL)control:(NSControl *)c textView:(NSTextView *)t doCommandBySelector:(SEL)what {
    (void)t;
    if (what == @selector(cancelOperation:)) {
        // The first Esc empties a field or drops an edit, the next one closes the window.
        if ([c.identifier hasPrefix:@"alias:"]) { [c abortEditing]; [self.window makeFirstResponder:self.table]; [self close_opened]; [self hint:nil]; return YES; }
        if (!c.stringValue.length) { [self step_out]; return YES; }
        [(BloodcastWell *)c.superview empty:nil];
        return YES;
    }
    // Down leaves the search for the pages.
    if (c == self.find && what == @selector(moveDown:)) { [self.window makeFirstResponder:self.side]; return YES; }
    return NO;
}
- (void)windowDidEndLiveResize:(NSNotification *)n { (void)n; g_size = self.window.frame.size; }
- (BOOL)windowShouldClose:(NSWindow *)w {
    if (g_editor) { [g_editor leave:g_editor.asks == AskNothing ? ^{ [w performClose:nil]; } : nil]; return NO; }
    [w makeFirstResponder:nil];
    tell(@"close", @"");
    return NO;
}
- (void)windowDidResignKey:(NSNotification *)n { (void)n; [g_menu fold]; [(BloodcastSettingsWindow *)self.window mark]; if (self.recording.length) tell(@"lost", @""); }
- (void)windowDidBecomeKey:(NSNotification *)n { (void)n; [(BloodcastSettingsWindow *)self.window mark]; [g_editor look]; tell(@"look", @""); }

// The end of the page can be scrolled up from under a note.
- (void)make_room {
    [self.note_box layoutSubtreeIfNeeded];
    CGFloat low = self.note_box.hidden ? 0 : self.note_box.fittingSize.height + 28;
    self.scroll.contentInsets = NSEdgeInsetsMake(kTop, 0, low, 0);
    self.grid.automaticallyAdjustsContentInsets = NO;
    self.grid.contentInsets = NSEdgeInsetsMake(0, 0, low, 0);
}
- (void)say:(NSString *)text bad:(BOOL)bad turn:(NSString *)turn {
    if ([text isEqualToString:self.shown_note] && [turn isEqualToString:self.heard_turn]) return;
    self.shown_note = text;
    self.heard_turn = turn;
    self.note_box.hidden = !text.length;
    self.note.stringValue = text;
    self.note.textColor = bad ? NSColor.systemRedColor : NSColor.labelColor;
    [self make_room];
    if (!text.length) return;
    announce(self.window, text);
    if (bad) return;
    // Long enough to read. The same words said again start over.
    NSUInteger mine = ++self.notes;
    int64_t wait = MAX(3000, (int64_t)text.length * 70);
    __weak BloodcastSettings *me = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, wait * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (me.notes == mine && [me.shown_note isEqualToString:text]) { me.note_box.hidden = YES; [me make_room]; } });
}

// What stays in the window while its pages change, in the language there is now. All else is made again from what comes.
- (void)word {
    uint32_t turn;
    bloodcast_language(&turn);
    if (self.worded == turn + 1) return;
    self.worded = turn + 1;
    self.name.font = bloodcast_font(15, TYPE_LABEL);
    self.note.font = bloodcast_font(12, TYPE_TITLE);
    for (NSControl *c in @[self.none, self.find, self.find_target, self.shown]) c.font = bloodcast_font(13, TYPE_TEXT);
    self.find.placeholderString = W(@"Search");
    self.find.accessibilityLabel = W(@"Search settings");
    self.find_target.placeholderString = self.find_target.accessibilityLabel = W(@"Find an app, command or action");
    for (NSTextField *f in @[self.find, self.find_target]) ((BloodcastWell *)f.superview).wipe.accessibilityLabel = W(@"Clear");
    self.side.accessibilityLabel = W(@"Pages");
    self.shown.accessibilityLabel = W(@"Show");
    self.table.accessibilityLabel = W(@"Shortcuts");
    [self name_ways];
    [self.shown removeAllItems];
    self.pages = self.rows = nil;
    self.shape = nil;
}

- (void)show:(NSString *)text {
    if ([text isEqualToString:self.last]) return;
    self.last = text;
    [self word];
    NSMutableArray<NSArray<NSString *> *> *pages = [NSMutableArray array], *rows = [NSMutableArray array], *names = [NSMutableArray array], *body = [NSMutableArray array], *sides = [NSMutableArray array], *problems = [NSMutableArray array];
    NSMutableArray<NSString *> *stops = [NSMutableArray array];
    NSArray<NSString *> *w = @[];
    NSMutableString *shape = [NSMutableString string];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        if (!line.length) continue;
        NSArray<NSString *> *l = [line componentsSeparatedByString:@"\t"];
        unichar kind = [line characterAtIndex:0];
        if (kind == 'W') w = l;
        else if (kind == 'S') { [pages addObject:l]; [sides addObject:l]; }
        else if (kind == 'T') [sides addObject:l];
        else if (kind == 'B') [rows addObject:l];
        else if (kind == 'N') [names addObject:l];
        else if (kind == 'P') [problems addObject:l];
        else if (kind == 'Y') [stops addObject:field(l, 1)];
        else {
            [body addObject:l];
            // A row that only says or shows something else keeps its controls, so that a switch can slide.
            if (kind == 'R') [shape appendFormat:@"R%@\t%d\n", field(l, 1), field(l, 3).length > 0];
            else if (kind == 'C') {
                [shape appendFormat:@"C%@\t%@", field(l, 1), field(l, 2)];
                if ([field(l, 1) isEqualToString:@"choose"] || [field(l, 1) isEqualToString:@"pick"]) for (NSUInteger i = 4; i < l.count; i += 2) [shape appendString:l[i]];
                [shape appendString:@"\n"];
            } else [shape appendFormat:@"%@\n", kind == 'V' ? [@"V" stringByAppendingString:field(l, 1)] : line];
        }
    }
    self.filling = YES;
    self.problems = problems;
    self.stops = stops;
    [g_editor found:problems];
    NSString *held_keys = [self.recording hasPrefix:@"1"] ? [self.recording substringFromIndex:1] : @"";
    self.recording = field(w, 7);
    NSString *now_keys = [self.recording hasPrefix:@"1"] ? [self.recording substringFromIndex:1] : @"";
    if (now_keys.length && ![now_keys isEqualToString:held_keys]) {
        if (self.opened.length) [self close_opened];
        for (NSArray<NSString *> *r in rows) if ([field(r, 1) isEqualToString:now_keys]) self.keys_before = field(r, 7);
    }
    if (![pages isEqualToArray:self.pages]) { self.pages = pages; self.sides = sides; [self.side reloadData]; }
    BOOL searching = [field(w, 4) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].length > 0;
    NSUInteger at = (NSUInteger)field(w, 1).integerValue;
    NSInteger page = searching || at >= self.pages.count ? -1 : (NSInteger)[self.sides indexOfObjectIdenticalTo:self.pages[at]];
    if (page < 0) [self.side deselectAll:nil];
    else if (self.side.selectedRow != page) [self.side selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)page] byExtendingSelection:NO];
    [self choose_side:page];
    if (![self.find.stringValue isEqualToString:field(w, 4)]) self.find.stringValue = field(w, 4);
    [(BloodcastWell *)self.find.superview typed];
    self.window.title = self.name.stringValue = field(w, 8);
    NSArray<NSToolbarItem *> *ways = self.ways.subitems;
    if (ways.count == 2) { ways[0].enabled = [field(w, 5) isEqualToString:@"1"]; ways[1].enabled = [field(w, 6) isEqualToString:@"1"]; }

    BOOL table = [field(w, 9) isEqualToString:@"1"];
    self.scroll.hidden = table;
    self.grid.hidden = self.head.hidden = !table;
    self.none.hidden = !table || rows.count;
    if (table) {
        if ((NSUInteger)self.shown.numberOfItems != names.count) { [self.shown removeAllItems]; for (NSArray<NSString *> *n in names) [self.shown addItemWithTitle:field(n, 1)]; }
        [self.shown selectItemAtIndex:field(w, 11).integerValue];
        if (![self.find_target.stringValue isEqualToString:field(w, 10)]) self.find_target.stringValue = field(w, 10);
        [(BloodcastWell *)self.find_target.superview typed];
        // The keys just recorded keep their pill for now.
        if (held_keys.length && ![held_keys isEqualToString:now_keys]) self.opened = held_keys;
        [self fill_table:rows];
        if (held_keys.length && ![held_keys isEqualToString:now_keys]) [self recorded:held_keys];
        self.none.stringValue = field(body.firstObject, 1);
        self.shape = nil;
    } else {
        NSString *where = searching ? @"find" : field(w, 1);
        BOOL moved = ![where isEqualToString:self.where];
        NSString *held = nil;
        if (![shape isEqualToString:self.shape]) {
            NSClipView *clip = self.scroll.contentView;
            NSPoint at = clip.bounds.origin;
            NSResponder *had = self.window.firstResponder;
            for (NSString *key in self.controls) if (self.controls[key] == had) held = key;
            const BOOL asked = self.controls[@"push:cancel"] != nil;
            [self lay_out:body];
            self.shape = shape;
            self.fresh = YES;
            [self.scroll layoutSubtreeIfNeeded];
            [clip scrollToPoint:moved ? NSMakePoint(0, -clip.contentInsets.top) : [clip constrainBoundsRect:(NSRect){at, clip.bounds.size}].origin];
            [self.scroll reflectScrolledClipView:clip];
            // A question has the keyboard, and gives it back to the button that asked.
            for (NSArray<NSString *> *l in body) if ([field(l, 0) isEqualToString:@"C"] && [field(l, 4) isEqualToString:@"1"] && [field(l, 1) isEqualToString:@"push"]) self.asker = field(l, 2);
            if (self.controls[@"push:cancel"]) held = @"push:cancel"; else if (asked) held = [self.controls[[@"push:" stringByAppendingString:self.asker]] ? @"push:" : @"switch:" stringByAppendingString:self.asker];
        }
        NSString *name = @"", *help = @"";
        for (NSArray<NSString *> *l in body) {
            if ([field(l, 0) isEqualToString:@"R"]) {
                name = field(l, 2);
                help = field(l, 3);
                NSTextField *sub = self.subs[field(l, 1)];
                sub.stringValue = field(l, 3).length ? field(l, 3) : name;
                sub.textColor = [field(l, 4) isEqualToString:@"1"] ? NSColor.systemRedColor : field(l, 3).length ? NSColor.secondaryLabelColor : NSColor.labelColor;
            } else if ([field(l, 0) isEqualToString:@"V"]) [self.stage show:l];
            else if ([field(l, 0) isEqualToString:@"C"]) [self fill_control:l name:name help:help];
        }
        self.fresh = NO;
        if (moved && self.where && !still()) {
            CABasicAnimation *in = [CABasicAnimation animationWithKeyPath:@"opacity"];
            in.fromValue = @0;
            in.duration = 0.2;
            [self.scroll.layer addAnimation:in forKey:@"in"];
        }
        // The keyboard stays on the control that brought other rows, such as the switch of the history.
        if (held && !moved && self.controls[held]) [self.window makeFirstResponder:self.controls[held]];
        self.where = where;
    }
    [self say:field(w, 2) bad:[field(w, 3) isEqualToString:@"1"] turn:field(w, 12)];
    self.filling = NO;
}

// Shows the window in front of every other app's and gives it the keyboard and the menu bar. The palette went
// just before, which hands the front to another app, and Bloodcast is turning from an app without a menu bar into
// one with it. Either can finish late and put the window behind others, so this goes on until all is as it should
// be, for a second at most, or until the palette opens again: that one goes in front, and hides when it is pushed away.
- (void)come_forward:(int)tries { bloodcast_come_forward(self.window, tries); }
@end

NSWindow *bloodcast_settings_window(void) { return g_settings.window; }
NSView *bloodcast_settings_control(NSString *key) { return g_settings.controls[key]; }

// 1 when something in the window is not finished, or it waits in the Dock.
uint64_t bloodcast_form_busy(void) { return g_editor || g_settings.window.attachedSheet || g_settings.window.miniaturized; }

// macOS goes to the desktop that an app's windows are on when the app comes forward. So when Settings is on another
// one than the palette is about to open on, such as behind a full-screen app, it steps aside until the palette is gone.
static NSHashTable<NSWindow *> *g_aside;

void bloodcast_settings_aside(void) {
    if (!g_aside) g_aside = [NSHashTable weakObjectsHashTable];
    NSWindow *w = g_settings.window;
    if (!w.visible || w.onActiveSpace) return;
    [g_aside addObject:w];
    [w orderOut:nil];
}

// Once the app from before is in front again, or macOS would still go to that desktop.
void bloodcast_settings_back(void) {
    if (!g_aside.anyObject) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        // The palette may be open again, and hides again later.
        if (bloodcast_palette_window().visible) return;
        for (NSWindow *w in g_aside.allObjects) if (w == g_settings.window && !w.visible) [w orderBack:nil];
        [g_aside removeAllObjects];
    });
}

// Where its middle and its top are.
float bloodcast_form_middle(void) { return g_settings.window ? (float)NSMidX(g_settings.window.frame) : -1e6f; }
float bloodcast_form_top(void) { return g_settings.window ? (float)NSMaxY(g_settings.window.frame) : -1e6f; }
float bloodcast_form_room(uint64_t side) {
    const NSRect r = (g_settings.window.screen ?: NSScreen.mainScreen).visibleFrame;
    return (float)(side == 0 ? r.origin.x : side == 1 ? r.origin.y : side == 2 ? r.size.width : r.size.height);
}

// Opens the window with `text` in it, on the display the pointer is on, or brings it to the front.
void bloodcast_form_open(const uint8_t *text, size_t len) {
    @autoreleasepool {
        BOOL fresh = !g_settings;
        if (fresh) {
            [g_events removeAllObjects];
            g_settings = [BloodcastSettings new];
            [g_settings build];
        }
        [g_settings show:bloodcast_text_of(text, len)];
        NSWindow *w = g_settings.window;
        // It takes the place of the palette, also when that was only going to open there. Before macOS 26 that has no glass view.
        NSWindow *p = bloodcast_palette_window(); NSView *glass = bloodcast_panel_in(p.contentView);
        BOOL out = g_flowing && p.visible;
        const BOOL fade = out ? fades() || (glass && glass.frame.size.height < p.frame.size.height) : still();
        if (fresh) {
            NSRect at = p.frame, room = (out ? p.screen : bloodcast_pointed_screen()).visibleFrame, f = w.frame;
            // As large as the user made it last.
            if (g_size.width > 0) f.size = g_size;
            f.size = NSMakeSize(MIN(f.size.width, room.size.width), MIN(f.size.height, room.size.height));
            if (!p) at = NSMakeRect(NSMidX(room) - 380, NSMidY(room) - 250, 760, 500);
            f.origin.x = round(MAX(NSMinX(room), MIN(NSMidX(at) - f.size.width / 2, NSMaxX(room) - f.size.width)));
            f.origin.y = round(MAX(NSMinY(room), MIN(NSMaxY(at) - f.size.height, NSMaxY(room) - f.size.height)));
            [w setFrame:f display:NO];
        }
        if (!fresh && g_settings.flow.beat) { [g_settings flow:1]; out = NO; if (g_flowing) [p orderOut:nil]; }
        else if (fresh || out) {
            g_settings.flow_to = w.frame;
            g_settings.flow_from = out ? p.frame : NSInsetRect(w.frame, 18, 14);
            g_settings.appears = !out;
            g_settings.flow.grown = 0;
            w.alphaValue = 0;
            if (!fade) [g_settings flow_to:0];
        }
        if (!out) [g_settings come_forward:20];
        if (out) {
            // The words of the palette go first. What is left of it looks like this window, which takes over then. They wait
            // until this one is made, has been drawn once and has the keyboard, all unseen: that takes a quarter of a second
            // the first time, and the glass would stand empty meanwhile.
            BloodcastSettings *s = g_settings;
            if (!fade) {
                [w orderWindow:NSWindowBelow relativeTo:p.windowNumber];
                [s flow_to:0.9];
                [CATransaction flush];
                [s flow_to:0];
            }
            bloodcast_ask_menu_bar();
            [s come_forward:20];
            [CATransaction flush];
            // What macOS has to tell a window that comes to the front would hold up the first steps.
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, fade ? 0 : 20 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            if (g_flowing && g_settings == s) palette_words(0, fade ? 0.12 : 0.08);
            [CATransaction flush];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, fade ? 0 : 75 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
                if (!g_flowing || g_settings != s) { s.window.alphaValue = 1; if (s && g_settings == s) [s flow:1]; return; }
                if (fade) {
                    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.16; w.animator.alphaValue = 1; p.animator.alphaValue = 0; } completionHandler:^{ if (g_flowing) [p orderOut:nil]; }];
                    return;
                }
                w.alphaValue = 1;
                p.alphaValue = 0;
                [CATransaction flush];
                [p orderOut:nil];
                [s flow:1];
            });
            });
        } else if (w.alphaValue < 1 && still()) {
            [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.16; w.animator.alphaValue = 1; } completionHandler:nil];
        } else if (fresh) [g_settings flow:1];
    }
}

// A window keeps the side it was made to start from. For a language that starts from the other one, a new window takes its
// place, where it is.
static void turn_window(void) {
    BloodcastSettings *old = g_settings, *new = [BloodcastSettings new];
    NSWindow *was = old.window;
    BOOL key = was.keyWindow;
    [g_menu end];
    g_editor.then = nil;
    [g_editor end];
    [old.flow stop];
    was.delegate = nil;
    old.find.delegate = old.find_target.delegate = nil;
    g_settings = new;
    [new build];
    [new.window setFrame:was.frame display:NO];
    [new.window orderWindow:NSWindowAbove relativeTo:was.windowNumber];
    if (key) [new.window makeKeyAndOrderFront:nil];
    [was close];
}

// Shows `text`, if the window is open.
void bloodcast_form_show(const uint8_t *text, size_t len) {
    @autoreleasepool {
        if (g_settings && g_settings.from_right != bloodcast_from_right()) turn_window();
        [g_settings show:bloodcast_text_of(text, len)];
    }
}

// Closes the window. An alias that was still being typed is left behind as an event.
void bloodcast_form_close(void) {
    @autoreleasepool {
        BloodcastSettings *s = g_settings;
        [s.flow stop];
        [g_menu end];
        g_editor.then = nil;
        [g_editor end];
        s.window.delegate = nil;
        [s.window makeFirstResponder:nil];
        g_settings = nil;
        s.find.delegate = s.find_target.delegate = nil;
        if (s.handed && fades()) {
            NSWindow *w = s.window;
            w.ignoresMouseEvents = YES;
            [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.16; w.animator.alphaValue = 0; } completionHandler:^{ [w close]; }];
        } else [s.window close];
    }
}

// Writes what the user did first and was not told of yet, as key, tab and value. Returns its length, or 0.
uint64_t bloodcast_form_event(uint8_t *out, size_t cap) {
    NSString *e = g_events.firstObject;
    if (!e) return 0;
    [g_events removeObjectAtIndex:0];
    return bloodcast_put_text(e, out, cap);
}

#include "choosers.inc"

// The settings window above is AppKit's own, so these do nothing here: the drawn one of Linux asks them.
void bloodcast_form_record(uint64_t on) {}
void bloodcast_drag_window(void) {}
uint64_t bloodcast_fold_window(uint64_t now) { (void)now; return 0; }

// For the self-check. Clicks the control that `form` named, as "switch:switch:files" or "push:clear", or a row
// of the sidebar as "side:2". "see:push:clear" only scrolls to it. Returns 0 when there is none, or it was out of sight.
uint64_t bloodcast_form_press(const uint8_t *name, size_t len) {
    NSString *n = bloodcast_text_of(name, len);
    if ([n hasPrefix:@"side:"]) { [g_settings.side selectRowIndexes:[NSIndexSet indexSetWithIndex:[g_settings.sides indexOfObjectIdenticalTo:g_settings.pages[(NSUInteger)[n substringFromIndex:5].integerValue]]] byExtendingSelection:NO]; return g_settings != nil; }
    if ([n isEqualToString:@"way"]) { [g_settings list_way]; return g_menu.open; }
    if ([n hasPrefix:@"see:"]) {
        NSView *seen = g_settings.controls[[n substringFromIndex:4]];
        const BOOL was = !NSIsEmptyRect(seen.visibleRect);
        [seen scrollRectToVisible:seen.bounds];
        return seen && was;
    }
    NSView *v = g_settings.controls[n];
    if ([n hasPrefix:@"row:"]) {
        for (NSUInteger i = 0; i < g_settings.rows.count; i++) {
            if (![field(g_settings.rows[i], 1) isEqualToString:[n substringFromIndex:4]]) continue;
            v = ((BloodcastBind *)[g_settings.table viewAtColumn:0 row:(NSInteger)i makeIfNecessary:YES]).keys;
        }
    }
    if (![v isKindOfClass:NSControl.class]) return 0;
    [(NSControl *)v performClick:nil];
    return 1;
}

// For the self-check. Sends a real key to the window: `ch` with `mods` as in `bloodcast_shortcut_taken`.
void bloodcast_form_key(uint64_t ch, uint64_t code, uint64_t mods) {
    NSWindow *w = g_settings.window;
    unichar c = (unichar)ch;
    NSString *s = [NSString stringWithCharacters:&c length:1];
    NSEventModifierFlags f = (mods & 1 ? NSEventModifierFlagCommand : 0) | (mods & 2 ? NSEventModifierFlagShift : 0) | (mods & 4 ? NSEventModifierFlagOption : 0) | (mods & 8 ? NSEventModifierFlagControl : 0);
    NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:f timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:w.windowNumber context:nil characters:s charactersIgnoringModifiers:s isARepeat:NO keyCode:(unsigned short)code];
    [NSApp postEvent:e atStart:NO];
}

// For the self-check: 1 the window is on screen, 2 it has the keyboard, 4 Bloodcast is the app in front, 8 no
// ordinary window of another app is above it, 16 all three of its buttons work.
uint64_t bloodcast_form_state(void) {
    NSWindow *w = g_settings.window;
    if (!w) return 0;
    uint64_t state = (w.visible ? 1 : 0) | (w.keyWindow ? 2 : 0) | (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == getpid() ? 4 : 0);
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary *o in all) {
        if ([o[(__bridge NSString *)kCGWindowLayer] intValue] != 0) continue;
        if ([o[(__bridge NSString *)kCGWindowNumber] integerValue] == w.windowNumber) state |= 8;
        break;
    }
    if ([w standardWindowButton:NSWindowCloseButton].enabled && [w standardWindowButton:NSWindowMiniaturizeButton].enabled && [w standardWindowButton:NSWindowZoomButton].enabled) state |= 16;
    return state;
}
