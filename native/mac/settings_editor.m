// The editor that opens over the pages of Settings, for one of the user's own files.
#import "settings.h"

@implementation BloodcastVeil
- (BOOL)wantsUpdateLayer { return YES; }
- (void)updateLayer { self.layer.backgroundColor = (is_dark(self.effectiveAppearance) ? [NSColor colorWithWhite:0 alpha:0.45] : [NSColor colorWithWhite:0.93 alpha:0.6]).CGColor; }
- (void)mouseDown:(NSEvent *)e { (void)e; self.click(); }
- (void)rightMouseDown:(NSEvent *)e { (void)e; }
- (void)scrollWheel:(NSEvent *)e { (void)e; }
- (BOOL)isAccessibilityElement { return NO; }
@end

BloodcastEditor *g_editor;

@implementation BloodcastEditor

- (NSString *)real { return self.path.stringByResolvingSymlinksInPath; }
// Whether something has this name, also a link that leads nowhere, for example to a disk that is not there now.
- (BOOL)taken { return [NSFileManager.defaultManager attributesOfItemAtPath:self.path error:nil] != nil; }
- (NSString *)draft { return [self.path.stringByDeletingLastPathComponent stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.draft", self.path.lastPathComponent]]; }

// Writes next to the file and then puts it in place, so that it is never half there. A link stays one, and who may read
// the file stays as it was.
static BOOL put_file(NSString *path, NSData *data, NSNumber *rights) {
    NSString *half = [path.stringByDeletingLastPathComponent stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.%d.half", path.lastPathComponent, getpid()]];
    NSNumber *mode = rights ?: [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil][NSFilePosixPermissions] ?: @0644;
    [NSFileManager.defaultManager removeItemAtPath:half error:nil];
    if (![NSFileManager.defaultManager createFileAtPath:half contents:data attributes:@{NSFilePosixPermissions: mode}]) return NO;
    BOOL whole = [[NSData dataWithContentsOfFile:half] isEqualToData:data];
    if (whole && rename(half.fileSystemRepresentation, path.fileSystemRepresentation) == 0) return YES;
    [NSFileManager.defaultManager removeItemAtPath:half error:nil];
    return NO;
}

// The words in `data`, or nil when it is not text. Some editors start a file with a mark, which stays in the file.
- (NSString *)words:(NSData *)data {
    self.marked = data.length >= 3 && !memcmp(data.bytes, "\xEF\xBB\xBF", 3);
    return [[NSString alloc] initWithData:self.marked ? [data subdataWithRange:NSMakeRange(3, data.length - 3)] : data encoding:NSUTF8StringEncoding];
}
- (NSData *)data {
    NSMutableData *d = [NSMutableData data];
    if (self.marked) [d appendBytes:"\xEF\xBB\xBF" length:3];
    [d appendData:[self.text.string dataUsingEncoding:NSUTF8StringEncoding]];
    return d;
}

- (NSButton *)button:(NSString *)title does:(SEL)what {
    NSButton *b = [NSButton buttonWithTitle:title target:self action:what];
    b.font = bloodcast_font(13, TYPE_TEXT);
    b.focusRingType = NSFocusRingTypeNone;
    b.translatesAutoresizingMaskIntoConstraints = NO;
    [b setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [b setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    return b;
}

- (void)open:(NSButton *)b path:(NSString *)path title:(NSString *)title help:(NSString *)help {
    self.path = path;
    self.key = [@"push:" stringByAppendingString:b.identifier];
    self.help = help;
    NSView *root = b.window.contentView;
    self.veil = [BloodcastVeil new];
    self.veil.wantsLayer = YES;
    self.veil.frame = root.bounds;
    self.veil.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    __weak BloodcastEditor *me = self;
    self.veil.click = ^{ [me leave:nil]; };
    [root addSubview:self.veil];
    self.glass = glass_of(14);
    [self.veil addSubview:self.glass];
    self.clip = [NSView new];
    self.clip.wantsLayer = YES;
    self.clip.layer.masksToBounds = YES;
    self.clip.layer.cornerCurve = kCACornerCurveContinuous;
    [self.veil addSubview:self.clip];
    self.sheet = [NSView new];
    self.sheet.wantsLayer = YES;
    [self.clip addSubview:self.sheet];

    NSTextField *name = label(title, 14, TYPE_LABEL, NSColor.labelColor), *file = label(path.lastPathComponent, 11, TYPE_NOTE, NSColor.secondaryLabelColor);
    name.accessibilityRole = @"AXHeading";
    self.save = [self button:W(@"Save") does:@selector(write:)];
    self.save.keyEquivalent = @"s";
    self.save.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    BloodcastPlus *shut = [BloodcastPlus buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:nil] target:self action:@selector(shut:)];
    shut.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:11 weight:NSFontWeightSemibold];
    shut.bezelStyle = NSBezelStyleCircular;
    shut.controlSize = NSControlSizeLarge;
    shut.focusRingType = NSFocusRingTypeNone;
    shut.toolTip = shut.accessibilityLabel = W(@"Close");
    shut.translatesAutoresizingMaskIntoConstraints = NO;
    self.yes = [self button:@"" does:@selector(agree:)];
    self.no = [self button:@"" does:@selector(refuse:)];
    self.foot = label(@"", 11, TYPE_NOTE, NSColor.secondaryLabelColor);

    // The words lie on a card, so that they can be read over anything.
    BloodcastCard *card = [BloodcastCard with:FaceCard];
    NSScrollView *scroll = [NSScrollView new];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.drawsBackground = NO;
    scroll.hasVerticalScroller = scroll.hasHorizontalScroller = YES;
    scroll.autohidesScrollers = YES;
    NSTextView *t = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 400, 300)];
    self.text = t;
    t.delegate = self;
    t.richText = t.importsGraphics = NO;
    t.allowsUndo = YES;
    t.drawsBackground = NO;
    t.focusRingType = NSFocusRingTypeNone;
    t.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    t.textColor = NSColor.labelColor;
    t.insertionPointColor = NSColor.labelColor;
    t.automaticQuoteSubstitutionEnabled = t.automaticDashSubstitutionEnabled = t.automaticTextReplacementEnabled = t.automaticSpellingCorrectionEnabled = t.automaticLinkDetectionEnabled = t.automaticDataDetectionEnabled = NO;
    t.continuousSpellCheckingEnabled = t.grammarCheckingEnabled = NO;
    t.automaticTextCompletionEnabled = NO;
    if (@available(macOS 15.0, *)) t.writingToolsBehavior = NSWritingToolsBehaviorNone;
    t.textContainerInset = NSMakeSize(8, 12);
    // Lines go on to the right, as the parts of one belong side by side, and Tab leaves room between those.
    t.verticallyResizable = t.horizontallyResizable = YES;
    t.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    t.autoresizingMask = NSViewWidthSizable;
    t.textContainer.widthTracksTextView = NO;
    t.textContainer.containerSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    NSMutableParagraphStyle *lines = [NSMutableParagraphStyle new];
    lines.tabStops = @[];
    lines.defaultTabInterval = 88;
    lines.lineSpacing = 4;
    t.defaultParagraphStyle = lines;
    t.typingAttributes = @{NSFontAttributeName: t.font, NSForegroundColorAttributeName: NSColor.labelColor, NSParagraphStyleAttributeName: lines};
    t.accessibilityLabel = [NSString stringWithFormat:@"%@, %@", title, path.lastPathComponent];
    scroll.documentView = t;
    [card addSubview:scroll];
    NSStackView *head = [NSStackView stackViewWithViews:@[name, file]];
    head.orientation = NSUserInterfaceLayoutOrientationVertical;
    head.alignment = NSLayoutAttributeLeading;
    head.spacing = 1;
    head.translatesAutoresizingMaskIntoConstraints = NO;
    NSView *v = self.sheet;
    for (NSView *x in @[head, self.save, shut, card, self.foot, self.no, self.yes]) [v addSubview:x];
    [self.foot setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSLayoutConstraint *room = [self.foot.trailingAnchor constraintLessThanOrEqualToAnchor:self.no.leadingAnchor constant:-10];
    [NSLayoutConstraint activateConstraints:@[
        [head.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:22], [head.centerYAnchor constraintEqualToAnchor:v.topAnchor constant:30],
        [head.trailingAnchor constraintLessThanOrEqualToAnchor:self.save.leadingAnchor constant:-10],
        [shut.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-16], [shut.centerYAnchor constraintEqualToAnchor:head.centerYAnchor],
        [self.save.trailingAnchor constraintEqualToAnchor:shut.leadingAnchor constant:-10], [self.save.centerYAnchor constraintEqualToAnchor:head.centerYAnchor],
        [card.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:8], [card.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-8],
        [card.topAnchor constraintEqualToAnchor:v.topAnchor constant:58], [card.bottomAnchor constraintEqualToAnchor:v.bottomAnchor constant:-42],
        [scroll.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:8], [scroll.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-8],
        [scroll.topAnchor constraintEqualToAnchor:card.topAnchor constant:2], [scroll.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-6],
        [self.foot.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:22], [self.foot.centerYAnchor constraintEqualToAnchor:v.bottomAnchor constant:-21], room,
        [self.yes.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-16], [self.yes.centerYAnchor constraintEqualToAnchor:self.foot.centerYAnchor],
        [self.no.trailingAnchor constraintEqualToAnchor:self.yes.leadingAnchor constant:-8], [self.no.centerYAnchor constraintEqualToAnchor:self.foot.centerYAnchor],
    ]];

    [self read];
    self.from = [b convertRect:b.bounds toView:self.veil];
    for (NSView *x in root.subviews) if (x != self.veil) x.accessibilityHidden = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(resized:) name:NSViewFrameDidChangeNotification object:self.veil];
    self.veil.postsFrameChangedNotifications = YES;
    self.spring = [BloodcastSpring on:self.veil draw:^{ [me draw]; } done:^{ if (me.closing) [me end]; }];
    [self draw];
    [self.veil layoutSubtreeIfNeeded];
    [b.window makeFirstResponder:self.locked ? (NSView *)shut : t];
    [t setSelectedRange:NSMakeRange(0, 0)];
    [self.spring go:1];
}

// Takes in the file, and the draft of last time if there is one.
- (void)read {
    NSError *why = nil;
    NSFileManager *files = NSFileManager.defaultManager;
    self.base = [NSData dataWithContentsOfFile:self.real options:0 error:&why];
    NSString *words = self.base ? [self words:self.base] : @"";
    self.locked = !words || (!self.base && self.taken);
    self.text.editable = !self.locked;
    [self fill:words ?: @""];
    self.dirty = NO;
    NSString *left = self.locked ? nil : [NSString stringWithContentsOfFile:self.draft encoding:NSUTF8StringEncoding error:nil];
    if (left && ![left isEqualToString:self.text.string]) {
        // What is in the file now may be newer than the draft, so then saving asks first.
        NSDate *then = [files attributesOfItemAtPath:self.draft error:nil].fileModificationDate, *now = [files attributesOfItemAtPath:self.real error:nil].fileModificationDate;
        if (now && [now compare:then] == NSOrderedDescending) self.base = nil;
        [self fill:left];
        self.dirty = YES;
        [self tell_foot];
        self.foot.stringValue = W(@"What you had not saved is back");
        return;
    }
    [self tell_foot];
}
- (void)fill:(NSString *)words {
    [self.text.textStorage setAttributedString:[[NSAttributedString alloc] initWithString:words attributes:self.text.typingAttributes]];
    [self.text.undoManager removeAllActions];
}

// What the line at the bottom says, with a button for each answer when it asks.
- (void)tell_foot {
    NSString *say = self.help, *yes = @"", *no = @"";
    BOOL bad = NO;
    if (self.locked) { say = W(@"This file is not plain text, so Bloodcast leaves it alone"); bad = YES; }
    else if (self.asks == AskLeave) { say = W(@"Save what you changed?"); yes = W(@"Save"); no = W(@"Don’t Save"); }
    else if (self.asks == AskTheirs) { say = W(@"Another app changed this file"); bad = YES; yes = W(@"Keep Mine"); no = W(@"Load Theirs"); }
    else if (self.dirty && self.lost) { say = W(@"Could not be saved. What you typed is still here"); bad = YES; }
    else if (self.dirty) say = W(@"Not saved yet");
    else if (self.problems.count) { say = [W(@"Saved, but {1}") stringByReplacingOccurrencesOfString:@"{1}" withString:self.problems[0]]; bad = YES; if (!self.saved) say = [self.problems[0] stringByReplacingCharactersInRange:NSMakeRange(0, MIN(1, self.problems[0].length)) withString:[self.problems[0] substringToIndex:MIN(1, self.problems[0].length)].uppercaseString]; }
    else if (self.saved) say = W(@"Saved");
    BOOL news = ![say isEqualToString:self.foot.stringValue];
    self.foot.stringValue = self.foot.toolTip = say;
    self.foot.textColor = bad ? NSColor.systemRedColor : NSColor.secondaryLabelColor;
    self.yes.title = yes;
    self.no.title = no;
    self.yes.hidden = self.no.hidden = !yes.length;
    // Return may still come from typing, so it never writes over another app's changes.
    self.yes.keyEquivalent = self.asks == AskLeave ? @"\r" : @"";
    self.save.enabled = self.dirty && self.asks == AskNothing;
    self.text.editable = !self.locked && self.asks == AskNothing;
    if (news && self.spring) announce(self.veil.window, say);
}

// The problems that Bloodcast found in its files: of each what it says, the file and the line. Those of this file are shown
// without its name, and the line of the first is marked.
- (void)found:(NSArray<NSArray<NSString *> *> *)all {
    NSMutableArray *own = [NSMutableArray array];
    NSString *name = self.path.lastPathComponent;
    self.bad_line = 0;
    for (NSArray<NSString *> *p in all) {
        if (![field(p, 2) isEqualToString:name]) continue;
        if (!own.count) self.bad_line = field(p, 3).integerValue;
        // Each language has its own colon.
        NSString *say = field(p, 1);
        NSRange named = [say rangeOfString:name];
        [own addObject:[[say substringFromIndex:named.length ? NSMaxRange(named) : 0] stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@" \u00A0\u202F:：\u200F"]]];
    }
    self.problems = own;
    if (self.asks != AskNothing || self.dirty) return;
    [self tell_foot];
    [self mark_line];
}
- (void)mark_line {
    NSLayoutManager *l = self.text.layoutManager;
    NSString *s = self.text.string;
    [l removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:NSMakeRange(0, s.length)];
    NSInteger n = self.bad_line;
    if (n < 1) return;
    NSUInteger at = 0;
    while (--n > 0 && at < s.length) at = NSMaxRange([s lineRangeForRange:NSMakeRange(at, 0)]);
    if (at >= s.length) return;
    NSRange line = [s lineRangeForRange:NSMakeRange(at, 0)];
    [l addTemporaryAttribute:NSBackgroundColorAttributeName value:[NSColor.systemRedColor colorWithAlphaComponent:0.22] forCharacterRange:line];
    [self.text scrollRangeToVisible:NSMakeRange(line.location, 0)];
}

- (void)textDidChange:(NSNotification *)n {
    (void)n;
    BOOL was = self.dirty;
    self.dirty = ![self.data isEqualToData:self.base ?: NSData.data];
    self.saved = NO;
    if (!was && self.dirty) [self.text.layoutManager removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:NSMakeRange(0, self.text.string.length)];
    [self tell_foot];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(keep) object:nil];
    [self performSelector:@selector(keep) withObject:nil afterDelay:0.6];
}
// Keeps what is not saved yet, or drops the draft when all is.
- (void)keep {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(keep) object:nil];
    if (self.locked) return;
    NSFileManager *files = NSFileManager.defaultManager;
    if (!self.dirty) { self.lost = NO; [files removeItemAtPath:self.draft error:nil]; return; }
    self.lost = !put_file(self.draft, [self.text.string dataUsingEncoding:NSUTF8StringEncoding], @0600);
    // The file changed since it was read. The draft then counts as older, so that saving asks the next time too.
    if (!self.lost && ![self same]) self.lost = ![files setAttributes:@{NSFileModificationDate: [NSDate dateWithTimeIntervalSince1970:0]} ofItemAtPath:self.draft error:nil];
    [self tell_foot];
}

// Whether the file is still as it was when it was read.
- (BOOL)same {
    NSData *now = [NSData dataWithContentsOfFile:self.real];
    if (!now && !self.base) return !self.taken;
    return now && self.base && [now isEqualToData:self.base];
}
- (void)write:(id)sender { (void)sender; if (self.dirty && self.asks == AskNothing) [self write_over:NO]; }
- (BOOL)write_over:(BOOL)theirs {
    if (!theirs && ![self same]) { self.asks = AskTheirs; [self tell_foot]; return NO; }
    self.asks = AskNothing;
    NSData *d = self.data;
    if (!put_file(self.real, d, nil)) {
        [self tell_foot];
        self.foot.stringValue = W(@"Could not be saved. What you typed is still here");
        self.foot.textColor = NSColor.systemRedColor;
        announce(self.veil.window, self.foot.stringValue);
        self.then = nil;
        return NO;
    }
    self.base = d;
    self.dirty = NO;
    self.saved = YES;
    self.problems = nil;
    self.bad_line = 0;
    [self keep];
    [self tell_foot];
    tell(@"reload", @"");
    if (self.then) [self fold];
    return YES;
}
- (void)agree:(id)sender {
    (void)sender;
    BOOL theirs = self.asks == AskTheirs;
    self.asks = AskNothing;
    // Closing gives the keyboard back to the button that opened it.
    if ([self write_over:theirs] && !self.closing) [self.text.window makeFirstResponder:self.text];
}
- (void)refuse:(id)sender {
    (void)sender;
    Question q = self.asks;
    self.asks = AskNothing;
    self.dirty = NO;
    [self keep];
    if (q == AskLeave) { [self fold]; return; }
    self.then = nil;
    [self read];
    [self.text.window makeFirstResponder:self.text];
}
- (void)shut:(id)sender { (void)sender; [self leave:nil]; }

// Closes the editor and then does `then`. With changes it asks first; asked again, it goes on editing.
- (void)leave:(void (^)(void))then {
    if (self.closing) return;
    if (self.asks != AskNothing) {
        self.asks = AskNothing;
        self.then = nil;
        [self tell_foot];
        [self.text.window makeFirstResponder:self.text];
        return;
    }
    self.then = then ?: ^{};
    if (!self.dirty) { [self fold]; return; }
    self.asks = AskLeave;
    [self tell_foot];
    [self.veil.window makeFirstResponder:self.yes];
}
- (BOOL)textView:(NSTextView *)t doCommandBySelector:(SEL)what {
    (void)t;
    if (what == @selector(cancelOperation:) || what == @selector(complete:)) { [self leave:nil]; return YES; }
    return NO;
}

// The window has the keyboard again: the file may have been changed in another app meanwhile.
- (void)look {
    if (self.locked || self.closing || self.asks != AskNothing || [self same]) return;
    if (!self.dirty) { [self read]; return; }
    self.asks = AskTheirs;
    [self tell_foot];
}

- (void)resized:(NSNotification *)n { (void)n; [self draw]; }
- (void)draw {
    // The page below may have been laid out anew, with another button.
    NSView *b = bloodcast_settings_control(self.key);
    if (b.window) self.from = [b convertRect:b.bounds toView:self.veil];
    CGFloat g = self.spring.grown, in = MAX(0, MIN(1, g));
    NSSize all = self.veil.bounds.size;
    NSRect a = self.from, to = NSMakeRect(bloodcast_from_right() ? 8 : kSide + 8, 8, all.width - kSide - 16, all.height - kTop - 10);
    NSRect f = NSMakeRect(a.origin.x + (to.origin.x - a.origin.x) * g, a.origin.y + (to.origin.y - a.origin.y) * g, MAX(1, a.size.width + (to.size.width - a.size.width) * g), MAX(1, a.size.height + (to.size.height - a.size.height) * g));
    CGFloat bend = MIN(MIN(f.size.width, f.size.height) / 2, 12 + 6 * in);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.glass.frame = self.clip.frame = f;
    bend_glass(self.glass, bend);
    self.clip.layer.cornerRadius = bend;
    self.sheet.frame = NSMakeRect(to.origin.x - f.origin.x, to.origin.y - f.origin.y, to.size.width, to.size.height);
    self.sheet.alphaValue = MAX(0, MIN(1, (in - 0.45) / 0.4));
    self.veil.alphaValue = MIN(1, in * 5 + (self.closing ? 0 : 0.2));
    [CATransaction commit];
}
- (void)fold {
    if (self.closing) return;
    self.closing = YES;
    [self keep];
    NSWindow *w = self.veil.window;
    for (NSView *x in w.contentView.subviews) x.accessibilityHidden = NO;
    [w makeFirstResponder:bloodcast_settings_control(self.key)];
    [self.spring go:0];
}
- (void)end {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self keep];
    [self.spring stop];
    [self.text.undoManager removeAllActions];
    [self.veil removeFromSuperview];
    if (g_editor == self) g_editor = nil;
    void (^then)(void) = self.then;
    self.then = nil;
    if (then) then();
}
@end
