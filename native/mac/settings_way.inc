// The way that led to the page there is, which the arrow for Back lists when it is held or pressed with the right button.

static NSTimer *g_hold;
// Whether the arrow was held long enough, and whether AppKit still keeps the press to itself, as macOS before 26 does.
static BOOL g_held, g_kept;

@implementation BloodcastSettings (Way)
// The half for Back of the two arrows in the title bar, on the window.
- (NSRect)back_place {
    NSMutableArray<NSView *> *all = [NSMutableArray arrayWithObject:self.window.contentView.superview];
    for (NSUInteger i = 0; i < all.count; i++) {
        NSView *v = all[i];
        if (v == self.window.contentView) continue;
        if ([v isKindOfClass:NSSegmentedControl.class] && ((NSSegmentedControl *)v).segmentCount == 2) {
            NSRect r = v.bounds;
            r.size.width /= 2;
            if (v.userInterfaceLayoutDirection == NSUserInterfaceLayoutDirectionRightToLeft) r.origin.x += r.size.width;
            return [v convertRect:r toView:nil];
        }
        [all addObjectsFromArray:v.subviews];
    }
    return NSZeroRect;
}
- (void)list_way {
    NSRect at = [self back_place];
    if (self.stops.count < 2 || NSIsEmptyRect(at) || g_editor) return;
    [g_menu end];
    BloodcastPopup *b = [[BloodcastPopup alloc] initWithFrame:[self.window.contentView convertRect:at fromView:nil] pullsDown:NO];
    b.bare = YES;
    b.alphaValue = 0;
    b.accessibilityLabel = W(@"Back");
    for (NSString *s in self.stops) [b.menu addItem:[[NSMenuItem alloc] initWithTitle:s action:nil keyEquivalent:@""]];
    [b selectItemAtIndex:b.numberOfItems - 1];
    b.target = self;
    b.action = @selector(walk:);
    [self.window.contentView addSubview:b];
    [b unfold];
}
- (void)walk:(BloodcastPopup *)b { tell(@"way", [NSString stringWithFormat:@"%ld", (long)b.indexOfSelectedItem]); }
@end

@implementation BloodcastSettingsWindow (Way)
- (void)sendEvent:(NSEvent *)e {
    // Esc held down leads out once.
    if (e.type == NSEventTypeKeyDown && e.keyCode == 53 && e.isARepeat) return;
    const BOOL left = e.type == NSEventTypeLeftMouseDown, right = e.type == NSEventTypeRightMouseDown;
    if (left || right || e.type == NSEventTypeLeftMouseUp) { [g_hold invalidate]; g_hold = nil; }
    BloodcastSettings *s = (BloodcastSettings *)self.delegate;
    if (!(left || right) || s.stops.count < 2 || g_menu.open || !NSPointInRect(e.locationInWindow, [s back_place])) { [super sendEvent:e]; return; }
    if (right || e.modifierFlags & NSEventModifierFlagControl) { [s list_way]; return; }
    __weak BloodcastSettingsWindow *me = self;
    g_hold = [NSTimer timerWithTimeInterval:0.35 repeats:NO block:^(NSTimer *t) { (void)t; [me held]; }];
    [NSRunLoop.mainRunLoop addTimer:g_hold forMode:NSRunLoopCommonModes];
    g_kept = YES;
    [super sendEvent:e];
    g_kept = NO;
    if (g_held) [self list];
    else if (NSApp.currentEvent.type == NSEventTypeLeftMouseUp) { [g_hold invalidate]; g_hold = nil; }
}
// The arrow lets go of the pointer, which chooses in the list from here on.
- (void)held {
    g_hold = nil;
    g_held = YES;
    NSEvent *up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:NSMakePoint(-100, -100) modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:self.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0];
    if (g_kept) { [NSApp postEvent:up atStart:YES]; return; }
    [self sendEvent:up];
    [self list];
}
- (void)list {
    g_held = NO;
    [(BloodcastSettings *)self.delegate list_way];
}
@end
