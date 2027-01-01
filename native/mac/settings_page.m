// What stands on a page of Settings: the sidebar that leads to it, the table of shortcuts, and the rows with their controls.
#import "settings.h"

@implementation BloodcastPage
- (BOOL)isFlipped { return YES; }
@end

@implementation BloodcastSettings (Page)
- (NSArray<NSString *> *)row_of:(NSString *)target {
    for (NSArray<NSString *> *r in self.rows) if ([field(r, 1) isEqualToString:target]) return r;
    return nil;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { return (NSInteger)(t == self.side ? self.sides.count : self.rows.count); }
- (BOOL)tableView:(NSTableView *)t shouldSelectRow:(NSInteger)row { return t == self.side && [self is_page:row]; }
- (BOOL)is_page:(NSInteger)row { return row >= 0 && [field(self.sides[(NSUInteger)row], 0) isEqualToString:@"S"]; }
- (CGFloat)tableView:(NSTableView *)t heightOfRow:(NSInteger)row {
    if (t != self.side) return t.rowHeight;
    return [self is_page:row] ? kRowH : field(self.sides[(NSUInteger)row], 1).length ? 30 : 10;
}
- (void)tableViewSelectionDidChange:(NSNotification *)n {
    if (n.object != self.side || self.filling || ![self is_page:self.side.selectedRow]) return;
    tell([NSString stringWithFormat:@"page:%lu", (unsigned long)[self.pages indexOfObjectIdenticalTo:self.sides[(NSUInteger)self.side.selectedRow]]], @"");
}

- (NSView *)side_cell:(NSArray<NSString *> *)p {
    NSTableCellView *c = [NSTableCellView new];
    BOOL page = [field(p, 0) isEqualToString:@"S"];
    NSTextField *t = label(field(p, 1), page ? 13 : 11, page ? TYPE_TEXT : TYPE_LABEL, page ? NSColor.labelColor : NSColor.secondaryLabelColor);
    [c addSubview:t];
    c.textField = t;
    if (!page) {
        [NSLayoutConstraint activateConstraints:@[[t.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:(kRowH - kTile) / 2], [t.bottomAnchor constraintEqualToAnchor:c.bottomAnchor constant:-5]]];
        return c;
    }
    BloodcastTile *tile = [BloodcastTile with:field(p, 2) side:kTile corner:kIcon];
    [c addSubview:tile positioned:NSWindowBelow relativeTo:t];
    [NSLayoutConstraint activateConstraints:@[
        [tile.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:(kRowH - kTile) / 2], [tile.centerYAnchor constraintEqualToAnchor:c.centerYAnchor],
        [t.leadingAnchor constraintEqualToAnchor:tile.trailingAnchor constant:9], [t.trailingAnchor constraintEqualToAnchor:c.trailingAnchor constant:-8], [t.centerYAnchor constraintEqualToAnchor:c.centerYAnchor],
    ]];
    return c;
}

- (void)picture:(BloodcastBind *)c of:(NSArray<NSString *> *)r {
    NSString *icon = field(r, 5), *is = [NSString stringWithFormat:@"%u %@", bloodcast_icon_turn(), icon];
    if (icon.length && [c.objectValue isEqual:is]) return;
    c.objectValue = is;
    if ([icon hasPrefix:@"/"]) {
        __weak BloodcastBind *cell = c;
        c.imageView.image = nil;
        bloodcast_file_icon(icon, 24, self.table.window.backingScaleFactor ?: 2.0, ^(NSImage *i) { if ([cell.objectValue isEqual:is]) cell.imageView.image = i; });
    } else {
        NSImage *mark = icon.length ? bloodcast_icon_named(icon) : nil;
        mark.template = YES;
        mark.size = NSMakeSize(16, 16);
        c.imageView.image = mark;
    }
}

- (NSView *)bind_cell:(NSArray<NSString *> *)r {
    // One made in another language has the letters of that.
    NSString *kind = [NSString stringWithFormat:@"row%u", self.worded];
    BloodcastBind *c = [self.table makeViewWithIdentifier:kind owner:nil];
    if (!c) {
        c = [[BloodcastBind alloc] initWithFrame:NSZeroRect];
        c.identifier = kind;
        c.alias.delegate = self;
        __weak BloodcastBind *cell = c;
        __weak BloodcastSettings *me = self;
        c.alias.begin = ^{ me.opened = cell.target; [cell slide:YES jump:NO]; [me hint:cell.target]; };
    }
    [self fill_bind:c with:r];
    return c;
}
- (void)fill_bind:(BloodcastBind *)c with:(NSArray<NSString *> *)r {
    NSString *target = field(r, 1);
    BOOL other = ![c.target isEqualToString:target];
    if (other) c.keys.recording = NO;
    c.target = c.keys.target_ = target;
    BOOL on = [self.recording isEqualToString:[@"1" stringByAppendingString:target]];
    [c.keys show:field(r, 7) recording:on name:field(r, 2)];
    c.keys.accessibilityHelp = field(r, 3);
    c.alias.accessibilityLabel = [W(@"Alias for {1}") stringByReplacingOccurrencesOfString:@"{1}" withString:field(r, 2)];
    // What is being typed stays as it is.
    if (other || !c.alias.currentEditor) {
        c.alias.identifier = [@"alias:" stringByAppendingString:target];
        c.alias.stringValue = field(r, 6);
    }
    c.name.stringValue = field(r, 2);
    [self picture:c of:r];
    [c slide:on || [self.opened isEqualToString:target] jump:other];
    [self tell_kind:c of:r];
}

- (BloodcastBind *)bind_of:(NSString *)target {
    for (NSUInteger i = 0; target.length && i < self.rows.count; i++)
        if ([field(self.rows[i], 1) isEqualToString:target]) return [self.table viewAtColumn:0 row:(NSInteger)i makeIfNecessary:NO];
    return nil;
}
// What the row says below its name: what to do while it is changed, or else what it is.
- (void)hint:(NSString *)target {
    [self.table enumerateAvailableRowViewsUsingBlock:^(NSTableRowView *view, NSInteger row) {
        NSArray<NSString *> *r = self.rows[(NSUInteger)row];
        if (!target || [field(r, 1) isEqualToString:target]) [self tell_kind:[view viewAtColumn:0] of:r];
    }];
}
- (void)tell_kind:(BloodcastBind *)c of:(NSArray<NSString *> *)r {
    BOOL bad = [field(r, 4) isEqualToString:@"1"], on = [self.recording isEqualToString:[@"1" stringByAppendingString:field(r, 1)]];
    BOOL types = !on && c.alias.currentEditor;
    NSTextField *kind = c.kind;
    kind.stringValue = types ? W(@"Type it, then Return") : field(r, 3);
    kind.textColor = bad && !on && !types ? NSColor.systemRedColor : NSColor.secondaryLabelColor;
}
// Closes the pill of the row that was changed last.
- (void)close_opened {
    BloodcastBind *c = [self bind_of:self.opened];
    self.opened = nil;
    [c slide:NO jump:NO];
}
// After a recording: with new keys the pill waits for a moment, in case an alias is wanted too.
- (void)recorded:(NSString *)was {
    if ([self.opened isEqualToString:was] && [self bind_of:was].alias.currentEditor) return;
    NSUInteger i = [self.rows indexOfObjectPassingTest:^BOOL(NSArray<NSString *> *r, NSUInteger n, BOOL *stop) { (void)n; (void)stop; return [field(r, 1) isEqualToString:was]; }];
    BOOL changed = i != NSNotFound && field(self.rows[i], 7).length && ![field(self.rows[i], 7) isEqualToString:self.keys_before];
    self.opened = was;
    if (!changed) { [self close_opened]; return; }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (g_settings == self && !self.recording.length && [self.opened isEqualToString:was] && ![self bind_of:was].alias.currentEditor) [self close_opened];
    });
}

- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)col row:(NSInteger)row {
    if (t == self.side) return [self side_cell:self.sides[(NSUInteger)row]];
    NSArray<NSString *> *r = self.rows[(NSUInteger)row];
    return [self bind_cell:r];
}

- (void)fill_table:(NSArray<NSArray<NSString *> *> *)rows {
    // Without any from before, those in the table may be of another language.
    BOOL same = self.rows && rows.count == self.rows.count;
    for (NSUInteger i = 0; same && i < rows.count; i++) same = [field(rows[i], 1) isEqualToString:field(self.rows[i], 1)];
    self.rows = rows;
    if (!same) { [self.table reloadData]; return; }
    [self.table enumerateAvailableRowViewsUsingBlock:^(NSTableRowView *view, NSInteger row) {
        NSArray<NSString *> *r = self.rows[(NSUInteger)row];
        [self fill_bind:[view viewAtColumn:0] with:r];
    }];
}

#pragma mark Rows

- (NSView *)control:(NSArray<NSString *> *)c name:(NSString *)name large:(BOOL)large {
    NSString *kind = field(c, 1), *key = field(c, 2);
    NSControl *made;
    if ([kind isEqualToString:@"switch"]) {
        NSSwitch *s = [NSSwitch new];
        s.controlSize = NSControlSizeSmall;
        s.target = self;
        s.action = @selector(flip:);
        s.accessibilityLabel = name;
        made = s;
    } else if ([kind isEqualToString:@"choose"]) {
        NSPopUpButton *p = [[BloodcastPopup alloc] initWithFrame:NSZeroRect pullsDown:NO];
        for (NSUInteger i = 4; i + 1 < c.count; i += 2) {
            [p addItemWithTitle:c[i + 1]];
            p.lastItem.representedObject = c[i];
        }
        p.target = self;
        p.action = @selector(choose:);
        p.accessibilityLabel = name;
        p.lineBreakMode = NSLineBreakByTruncatingTail;
        [p.widthAnchor constraintLessThanOrEqualToConstant:kButtonWidest].active = YES;
        // The page may be made anew while a menu goes back into its button.
        if (g_menu && [g_menu.owner.identifier isEqualToString:key]) { p.alphaValue = 0; g_menu.owner = (BloodcastPopup *)p; g_menu.sheet.accessibilityParent = p; }
        made = p;
    } else if ([kind isEqualToString:@"pick"]) {
        made = [BloodcastPick with:[c subarrayWithRange:NSMakeRange(4, c.count - 4)] target:self action:@selector(pick:)];
        made.accessibilityLabel = name;
    } else if ([kind isEqualToString:@"tick"]) {
        made = [BloodcastPick ticks:[c subarrayWithRange:NSMakeRange(3, c.count - 3)] target:self action:@selector(tick:)];
        made.accessibilityLabel = name;
    } else if ([kind isEqualToString:@"keys"]) {
        BloodcastKeys *k = [[(large ? BloodcastLargeKeys.class : BloodcastKeys.class) alloc] initWithTarget:key];
        if (!large) [k.widthAnchor constraintGreaterThanOrEqualToConstant:84].active = YES;
        made = k;
    } else {
        NSButton *b = [NSButton buttonWithTitle:@"" target:self action:@selector(push:)];
        made = b;
    }
    made.identifier = key;
    if (![kind isEqualToString:@"switch"]) made.font = bloodcast_font(13, TYPE_TEXT);
    made.focusRingType = NSFocusRingTypeNone;
    made.translatesAutoresizingMaskIntoConstraints = NO;
    [made setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    // A long choice is cut before the button gets wider than it may.
    [made setContentCompressionResistancePriority:[kind isEqualToString:@"choose"] ? NSLayoutPriorityRequired - 1 : NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    self.controls[[NSString stringWithFormat:@"%@:%@", kind, key]] = made;
    return made;
}

- (NSView *)plus:(NSArray<NSString *> *)c {
    BloodcastPlus *b = [BloodcastPlus buttonWithImage:[NSImage imageWithSystemSymbolName:@"plus" accessibilityDescription:nil] target:self action:@selector(push:)];
    b.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:11 weight:NSFontWeightSemibold];
    b.bezelStyle = NSBezelStyleCircular;
    b.controlSize = NSControlSizeLarge;
    b.identifier = field(c, 2);
    b.focusRingType = NSFocusRingTypeNone;
    b.toolTip = b.accessibilityLabel = field(c, 3);
    b.translatesAutoresizingMaskIntoConstraints = NO;
    self.controls[[@"push:" stringByAppendingString:field(c, 2)]] = b;
    return b;
}

- (void)fill_control:(NSArray<NSString *> *)c name:(NSString *)name help:(NSString *)help {
    NSString *kind = field(c, 1), *key = field(c, 2);
    if ([self.controls[[NSString stringWithFormat:@"%@:%@", kind, key]] isKindOfClass:BloodcastPlus.class]) return;
    NSView *v = self.controls[[NSString stringWithFormat:@"%@:%@", kind, key]];
    v.accessibilityHelp = help;
    if ([kind isEqualToString:@"switch"]) {
        NSControlStateValue on = [field(c, 3) isEqualToString:@"1"] ? NSControlStateValueOn : NSControlStateValueOff;
        // On a page that just came nothing slides.
        NSSwitch *s = (NSSwitch *)v;
        if (s.state != on) { if (self.fresh) s.state = on; else s.animator.state = on; }
    } else if ([kind isEqualToString:@"choose"]) {
        NSPopUpButton *p = (NSPopUpButton *)v;
        [p selectItemAtIndex:[p indexOfItemWithRepresentedObject:field(c, 3)]];
    } else if ([kind isEqualToString:@"pick"]) {
        ((BloodcastPick *)v).value = field(c, 3);
    } else if ([kind isEqualToString:@"tick"]) {
        [(BloodcastPick *)v tick:[c subarrayWithRange:NSMakeRange(3, c.count - 3)]];
    } else if ([kind isEqualToString:@"keys"]) {
        [(BloodcastKeys *)v show:field(c, 3) recording:[self.recording isEqualToString:[@"1" stringByAppendingString:key]] name:name];
    } else {
        NSButton *b = (NSButton *)v;
        b.title = field(c, 3);
        self.files[key] = field(c, 5);
        self.titles[key] = name;
        // Several rows have a button of the same name.
        b.accessibilityLabel = name.length ? [NSString stringWithFormat:@"%@, %@", b.title, name] : b.title;
        BOOL asks = [field(c, 4) isEqualToString:@"1"];
        if (asks && !b.hasDestructiveAction) announce(self.window, name);
        // The answer that changes nothing is the one that Return gives.
        b.keyEquivalent = [key isEqualToString:@"cancel"] ? @"\r" : @"";
        b.hasDestructiveAction = asks;
        if (asks)
            b.attributedTitle = [[NSAttributedString alloc] initWithString:b.title attributes:@{NSForegroundColorAttributeName: NSColor.systemRedColor, NSFontAttributeName: b.font}];
    }
}

- (NSView *)row:(NSArray<NSString *> *)r controls:(NSArray<NSArray<NSString *> *> *)controls {
    NSView *row = [NSView new];
    row.translatesAutoresizingMaskIntoConstraints = NO;
    NSTextField *title = paragraph(field(r, 2), 13, NSColor.labelColor);
    NSMutableArray<NSView *> *words = [NSMutableArray arrayWithObject:title];
    if (field(r, 3).length) {
        NSTextField *sub = paragraph(field(r, 3), 11, NSColor.secondaryLabelColor);
        self.subs[field(r, 1)] = sub;
        [words addObject:sub];
    } else {
        self.subs[field(r, 1)] = title;
    }
    NSStackView *left = [NSStackView stackViewWithViews:words];
    left.orientation = NSUserInterfaceLayoutOrientationVertical;
    left.alignment = NSLayoutAttributeLeading;
    left.spacing = 2;
    left.translatesAutoresizingMaskIntoConstraints = NO;
    NSMutableArray<NSView *> *ends = [NSMutableArray array];
    for (NSArray<NSString *> *c in controls) [ends addObject:[self control:c name:field(r, 2) large:NO]];
    NSStackView *right = [NSStackView stackViewWithViews:ends];
    right.spacing = 10;
    right.translatesAutoresizingMaskIntoConstraints = NO;
    [right setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [row addSubview:left];
    [row addSubview:right];
    // Choices side by side stand below their name where the smallest window has no room for both, in any size of it.
    if (ends.count == 1 && [ends[0] isKindOfClass:BloodcastPick.class] && ceil(title.intrinsicContentSize.width) + right.fittingSize.width + 16 + 2 * kInset > kNarrow) {
        [NSLayoutConstraint activateConstraints:@[
            [left.leadingAnchor constraintEqualToAnchor:row.leadingAnchor constant:kInset], [left.trailingAnchor constraintLessThanOrEqualToAnchor:row.trailingAnchor constant:-kInset],
            [left.topAnchor constraintEqualToAnchor:row.topAnchor constant:11],
            [right.leadingAnchor constraintEqualToAnchor:row.leadingAnchor constant:kInset], [right.trailingAnchor constraintLessThanOrEqualToAnchor:row.trailingAnchor constant:-kInset],
            [right.topAnchor constraintEqualToAnchor:left.bottomAnchor constant:8], [right.bottomAnchor constraintEqualToAnchor:row.bottomAnchor constant:-11],
        ]];
        return row;
    }
    [NSLayoutConstraint activateConstraints:@[
        [row.heightAnchor constraintGreaterThanOrEqualToConstant:42],
        [left.leadingAnchor constraintEqualToAnchor:row.leadingAnchor constant:kInset],
        [left.trailingAnchor constraintLessThanOrEqualToAnchor:right.leadingAnchor constant:-16],
        [left.centerYAnchor constraintEqualToAnchor:row.centerYAnchor],
        [left.topAnchor constraintGreaterThanOrEqualToAnchor:row.topAnchor constant:9],
        [left.bottomAnchor constraintLessThanOrEqualToAnchor:row.bottomAnchor constant:-9],
        [right.trailingAnchor constraintEqualToAnchor:row.trailingAnchor constant:-kInset],
        [right.centerYAnchor constraintEqualToAnchor:row.centerYAnchor],
    ]];
    return row;
}

// What a page is most about, large and in the middle: its control above its words.
- (NSView *)lead:(NSArray<NSString *> *)r controls:(NSArray<NSArray<NSString *> *> *)controls {
    NSView *box = [NSView new];
    NSTextField *title = label(field(r, 2), 15, TYPE_LABEL, NSColor.labelColor), *sub = paragraph(field(r, 3), 12, NSColor.secondaryLabelColor);
    sub.alignment = NSTextAlignmentCenter;
    self.subs[field(r, 1)] = sub;
    NSMutableArray<NSView *> *all = [NSMutableArray array];
    for (NSArray<NSString *> *c in controls) [all addObject:[self control:c name:field(r, 2) large:YES]];
    [all addObject:title];
    [all addObject:sub];
    NSStackView *s = [NSStackView stackViewWithViews:all];
    s.orientation = NSUserInterfaceLayoutOrientationVertical;
    s.alignment = NSLayoutAttributeCenterX;
    s.spacing = 4;
    if (controls.count) [s setCustomSpacing:20 afterView:all[controls.count - 1]];
    s.translatesAutoresizingMaskIntoConstraints = NO;
    [box addSubview:s];
    [NSLayoutConstraint activateConstraints:@[
        [s.topAnchor constraintEqualToAnchor:box.topAnchor constant:34], [s.bottomAnchor constraintEqualToAnchor:box.bottomAnchor constant:-22],
        [s.leadingAnchor constraintEqualToAnchor:box.leadingAnchor constant:kInset], [s.trailingAnchor constraintEqualToAnchor:box.trailingAnchor constant:-kInset],
    ]];
    return box;
}

- (NSView *)about:(NSArray<NSString *> *)h {
    BloodcastMark *icon = [BloodcastMark buttonWithImage:[NSImage new] target:self action:@selector(turn:)];
    icon.bordered = NO;
    icon.imageScaling = NSImageScaleProportionallyUpOrDown;
    icon.focusRingType = NSFocusRingTypeNone;
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    icon.wantsLayer = YES;
    [icon.widthAnchor constraintEqualToConstant:80].active = YES;
    [icon.heightAnchor constraintEqualToConstant:80].active = YES;
    [icon show];
    NSStackView *s = [NSStackView stackViewWithViews:@[icon, label(field(h, 1), 22, TYPE_LARGE, NSColor.labelColor), label(field(h, 2), 13, TYPE_TEXT, NSColor.secondaryLabelColor), label(field(h, 3), 11, TYPE_NOTE, NSColor.tertiaryLabelColor)]];
    s.orientation = NSUserInterfaceLayoutOrientationVertical;
    s.alignment = NSLayoutAttributeCenterX;
    s.spacing = 3;
    [s setCustomSpacing:8 afterView:icon];
    return s;
}
// Each click shows the icon in the next style of macOS. The app's own icon stays as it is.
- (void)turn:(BloodcastMark *)icon {
    icon.style = (icon.style ?: icon.present) % 4 + 1;
    if (!still()) {
        CATransition *to = [CATransition animation];
        to.type = kCATransitionFade;
        to.duration = 0.25;
        [icon.layer addAnimation:to forKey:@"style"];
    }
    [icon show];
    announce(self.window, icon.accessibilityValue);
}

// The page anew, when other rows are on it than before.
- (void)lay_out:(NSArray<NSArray<NSString *> *> *)lines {
    [self.controls removeAllObjects];
    [self.subs removeAllObjects];
    BloodcastPage *page = [BloodcastPage new];
    page.translatesAutoresizingMaskIntoConstraints = NO;
    NSStackView *all = [NSStackView new];
    all.orientation = NSUserInterfaceLayoutOrientationVertical;
    all.alignment = NSLayoutAttributeLeading;
    all.spacing = 20;
    all.translatesAutoresizingMaskIntoConstraints = NO;
    [page addSubview:all];
    NSStackView *card = nil;
    NSString *look = @"";
    for (NSUInteger i = 0; i < lines.count; i++) {
        NSArray<NSString *> *l = lines[i];
        NSString *kind = field(l, 0);
        NSView *add = nil;
        if ([kind isEqualToString:@"H"]) {
            add = [self about:l];
        } else if ([kind isEqualToString:@"E"]) {
            add = paragraph(field(l, 1), 13, NSColor.secondaryLabelColor);
        } else if ([kind isEqualToString:@"G"]) {
            look = field(l, 2);
            BloodcastCard *ground = [BloodcastCard with:FaceCard];
            card = [NSStackView new];
            card.orientation = NSUserInterfaceLayoutOrientationVertical;
            card.spacing = 0;
            card.translatesAutoresizingMaskIntoConstraints = NO;
            [ground addSubview:card];
            [NSLayoutConstraint activateConstraints:@[[card.topAnchor constraintEqualToAnchor:ground.topAnchor], [card.bottomAnchor constraintEqualToAnchor:ground.bottomAnchor], [card.leadingAnchor constraintEqualToAnchor:ground.leadingAnchor], [card.trailingAnchor constraintEqualToAnchor:ground.trailingAnchor]]];
            if (field(l, 1).length) {
                NSTextField *t = label(field(l, 1), 13, TYPE_LABEL, NSColor.labelColor);
                NSView *box = [NSView new];
                [box addSubview:t];
                [NSLayoutConstraint activateConstraints:@[[t.leadingAnchor constraintEqualToAnchor:box.leadingAnchor constant:kInset], [t.topAnchor constraintEqualToAnchor:box.topAnchor], [t.bottomAnchor constraintEqualToAnchor:box.bottomAnchor]]];
                while (i + 1 < lines.count && [field(lines[i + 1], 0) isEqualToString:@"C"]) {
                    NSView *plus = [self plus:lines[++i]];
                    [box addSubview:plus];
                    [NSLayoutConstraint activateConstraints:@[[plus.trailingAnchor constraintEqualToAnchor:box.trailingAnchor constant:-kInset], [plus.centerYAnchor constraintEqualToAnchor:t.centerYAnchor]]];
                }
                [all addArrangedSubview:box];
                [box.widthAnchor constraintEqualToAnchor:all.widthAnchor].active = YES;
                [all setCustomSpacing:8 afterView:box];
            }
            if (!look.length) add = ground;
        } else if ([kind isEqualToString:@"F"]) {
            NSTextField *t = paragraph(field(l, 1), 11, NSColor.secondaryLabelColor);
            NSView *box = [NSView new];
            [box addSubview:t];
            [NSLayoutConstraint activateConstraints:@[[t.leadingAnchor constraintEqualToAnchor:box.leadingAnchor constant:kInset], [t.trailingAnchor constraintEqualToAnchor:box.trailingAnchor constant:-kInset], [t.topAnchor constraintEqualToAnchor:box.topAnchor], [t.bottomAnchor constraintEqualToAnchor:box.bottomAnchor]]];
            [all setCustomSpacing:8 afterView:all.arrangedSubviews.lastObject];
            add = box;
        } else if ([kind isEqualToString:@"V"]) {
            // The same one on every page made anew, or it would start again.
            if (!self.stage) self.stage = [BloodcastSample new];
            [card addArrangedSubview:self.stage];
            [self.stage.widthAnchor constraintEqualToAnchor:card.widthAnchor].active = YES;
        } else if ([kind isEqualToString:@"R"]) {
            NSMutableArray *controls = [NSMutableArray array];
            while (i + 1 < lines.count && [field(lines[i + 1], 0) isEqualToString:@"C"]) [controls addObject:lines[++i]];
            if ([look isEqualToString:@"lead"]) add = [self lead:l controls:controls];
            if (add) {
                [all addArrangedSubview:add];
                [add.widthAnchor constraintEqualToAnchor:all.widthAnchor].active = YES;
                continue;
            }
            if (card.arrangedSubviews.count && card.arrangedSubviews.lastObject != self.stage) {
                NSBox *line = [NSBox new];
                line.boxType = NSBoxSeparator;
                [card addArrangedSubview:line];
                [line.widthAnchor constraintEqualToAnchor:card.widthAnchor constant:-2 * kInset].active = YES;
            }
            NSView *row = [self row:l controls:controls];
            [card addArrangedSubview:row];
            [row.widthAnchor constraintEqualToAnchor:card.widthAnchor].active = YES;
        }
        if (add) {
            [all addArrangedSubview:add];
            [add.widthAnchor constraintEqualToAnchor:all.widthAnchor].active = YES;
        }
    }
    self.scroll.documentView = page;
    NSClipView *clip = self.scroll.contentView;
    NSLayoutConstraint *wide = [all.widthAnchor constraintEqualToAnchor:page.widthAnchor constant:-2 * kMargin];
    wide.priority = NSLayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[
        [page.leadingAnchor constraintEqualToAnchor:clip.leadingAnchor], [page.widthAnchor constraintEqualToAnchor:clip.widthAnchor], [page.topAnchor constraintEqualToAnchor:clip.topAnchor],
        [all.topAnchor constraintEqualToAnchor:page.topAnchor constant:8], [all.bottomAnchor constraintEqualToAnchor:page.bottomAnchor constant:-kMargin],
        [all.centerXAnchor constraintEqualToAnchor:page.centerXAnchor], [all.widthAnchor constraintLessThanOrEqualToConstant:kWidest], wide,
    ]];
}

// Takes the pill and the color to a page, or away during a search. The pill glides, but not to where it first shows.
- (void)choose_side:(NSInteger)page {
    for (NSInteger i = 0; i < self.side.numberOfRows; i++) if ([self is_page:i]) ((BloodcastTile *)[self.side viewAtColumn:0 row:i makeIfNecessary:YES].subviews.firstObject).chosen = i == page;
    if (page < 0) { self.pill.hidden = YES; return; }
    [self.side layoutSubtreeIfNeeded];
    NSRect to = NSMakeRect(0, [self.side rectOfRow:page].origin.y + 1, kSide - kEdge - 2 * kAside, kRowH);
    BOOL jump = self.pill.hidden || still();
    self.pill.hidden = NO;
    if (NSEqualRects(self.pill.frame, to)) return;
    if (jump) { self.pill.frame = to; return; }
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = 0.28;
        c.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2 :0.9 :0.25 :1];
        self.pill.animator.frame = to;
    }];
}
@end
