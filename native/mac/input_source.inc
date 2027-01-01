// Only enabled keyboard sources that macOS allows the user to select.
static NSArray *keyboard_sources(void) {
    NSDictionary *filter = @{
        (__bridge NSString *)kTISPropertyInputSourceCategory: (__bridge NSString *)kTISCategoryKeyboardInputSource,
        (__bridge NSString *)kTISPropertyInputSourceIsSelectCapable: @YES,
        (__bridge NSString *)kTISPropertyInputSourceIsEnabled: @YES
    };
    return CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)filter, false));
}

static NSString *source_property(id source, CFStringRef key) {
    return source ? (__bridge NSString *)TISGetInputSourceProperty((__bridge TISInputSourceRef)source, key) : nil;
}

static NSString *source_id(id source) {
    return source_property(source, kTISPropertyInputSourceID);
}

uint64_t bloodcast_input_sources(uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSMutableString *list = [NSMutableString string];
        for (id source in keyboard_sources()) {
            NSString *key = source_id(source);
            NSString *label = source_property(source, kTISPropertyLocalizedName);
            if (key.length && label.length) [list appendFormat:@"%@\t%@\n", key, label];
        }
        return bloodcast_put_text(list, out, cap);
    }
}

// Capture the source before activation. macOS can switch it when a window takes focus.
static id previous_source;
static NSString *requested_source, *selected_source;

// What a start after a crash needs to give the source back: the one selected here, the one before, and when.
static NSString *const LEFT_SOURCE = @"InputSourceToRestore";
// Later than this, in seconds, the user has settled on a source themselves.
static const NSTimeInterval LEFT_FOR = 3600;

static id source_named(NSString *name) {
    for (id source in keyboard_sources()) if ([source_id(source) isEqualToString:name]) return source;
    return nil;
}

void bloodcast_recover_input(void) {
    NSArray *left = [NSUserDefaults.standardUserDefaults stringArrayForKey:LEFT_SOURCE];
    [NSUserDefaults.standardUserDefaults removeObjectForKey:LEFT_SOURCE];
    if (left.count != 3) return;
    NSTimeInterval age = NSDate.date.timeIntervalSince1970 - [left[2] doubleValue];
    id current = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
    if (age < 0 || age > LEFT_FOR || ![source_id(current) isEqualToString:left[0]]) return;
    id before = source_named(left[1]);
    if (before) TISSelectInputSource((__bridge TISInputSourceRef)before);
}

void bloodcast_prepare_input(const uint8_t *bytes, size_t length) {
    if (previous_source) return;
    previous_source = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
    if (previous_source) requested_source = bloodcast_text_of(bytes, length);
}

void bloodcast_focus_input(void) {
    if (!requested_source || !bloodcast_palette_window().isKeyWindow || !NSApp.active) return;
    NSString *request = requested_source;
    requested_source = nil;
    id target = nil;
    if ([request isEqualToString:@"latin"]) {
        target = CFBridgingRelease(TISCopyCurrentASCIICapableKeyboardInputSource());
    } else target = source_named(request);
    if (!target) return;
    id current = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
    if (current && ![source_id(target) isEqualToString:source_id(current)] &&
        TISSelectInputSource((__bridge TISInputSourceRef)target) == noErr) {
        selected_source = source_id(target);
        NSString *before = source_id(previous_source);
        NSString *now = [NSString stringWithFormat:@"%.0f", NSDate.date.timeIntervalSince1970];
        if (before && ![before isEqualToString:selected_source])
            [NSUserDefaults.standardUserDefaults setObject:@[selected_source, before, now] forKey:LEFT_SOURCE];
    }
}

void bloodcast_restore_input(void) {
    if (!previous_source) return;
    // Leave a manual change or another app's own source alone.
    if (selected_source && ![selected_source isEqualToString:source_id(previous_source)]) {
        id current = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
        if ([source_id(current) isEqualToString:selected_source])
            TISSelectInputSource((__bridge TISInputSourceRef)previous_source);
    }
    [NSUserDefaults.standardUserDefaults removeObjectForKey:LEFT_SOURCE];
    requested_source = selected_source = nil;
    previous_source = nil;
}

#pragma mark Shortcuts on letters

static bool g_keys_moved;
static void source_changed(CFNotificationCenterRef c, void *o, CFNotificationName n, const void *from, CFDictionaryRef more) {
    (void)c, (void)o, (void)n, (void)from, (void)more;
    g_keys_moved = true;
    bloodcast_wake_loop();
}

// Whether the letters lie on other keys than when this was asked last. The layout that Bloodcast only has for the search is none.
uint64_t bloodcast_keys_moved(void) {
    static NSString *known;
    if (known && (!g_keys_moved || previous_source)) return 0;
    g_keys_moved = false;
    NSString *now = source_id(CFBridgingRelease(TISCopyCurrentASCIICapableKeyboardLayoutInputSource())) ?: @"";
    bool moved = known && ![now isEqualToString:known];
    if (!known) CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), NULL, source_changed, kTISNotifySelectedKeyboardInputSourceChanged, NULL, CFNotificationSuspensionBehaviorDeliverImmediately);
    known = now;
    return moved;
}

// What the key types in the layout `source`, or 0. Layouts such as "Dvorak - QWERTY Command" move their keys while Cmd is held.
static UniChar typed_in(id source, CGKeyCode key, bool cmd) {
    CFDataRef data = source ? TISGetInputSourceProperty((__bridge TISInputSourceRef)source, kTISPropertyUnicodeKeyLayoutData) : NULL;
    if (!data) return 0;
    UInt32 dead = 0;
    UniChar typed[4];
    UniCharCount n = 0;
    OSStatus ok = UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(data), key, kUCKeyActionDown, cmd ? (cmdKey >> 8) & 0xFF : 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, typed);
    return ok == noErr && n == 1 ? typed[0] : 0;
}

// The key that types `ch` in the layout `source`, or `fallback` when none does.
static CGKeyCode key_in(id source, UniChar ch, bool cmd, CGKeyCode fallback) {
    for (CGKeyCode k = 0; k < 50; k++) if (typed_in(source, k, cmd) == ch) return k;
    return fallback;
}

// The key for a shortcut on a letter, which stays the same while the user writes Greek or Russian in between.
uint64_t bloodcast_key_code(uint64_t ch, uint64_t cmd, uint64_t fallback) {
    return key_in(CFBridgingRelease(TISCopyCurrentASCIICapableKeyboardLayoutInputSource()), (UniChar)ch, cmd != 0, (CGKeyCode)fallback);
}

// The key that an app takes for Cmd and `ch` now. It goes by the layout in use: whoever has Dvorak and Russian has V elsewhere in each.
uint64_t bloodcast_pressed_with_cmd(uint64_t ch, uint64_t fallback) {
    CGKeyCode usual = (CGKeyCode)bloodcast_key_code(ch, 1, fallback);
    return key_in(CFBridgingRelease(TISCopyCurrentKeyboardLayoutInputSource()), (UniChar)ch, true, usual);
}

// What Cmd and the key `code` mean in the layout in use, or 0. A Hebrew or Hindi layout has Latin letters then.
uint64_t bloodcast_typed_with_cmd(uint64_t code) { return typed_in(CFBridgingRelease(TISCopyCurrentKeyboardLayoutInputSource()), (CGKeyCode)code, true); }
