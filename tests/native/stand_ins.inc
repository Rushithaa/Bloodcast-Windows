// What settings_mac.m needs from the rest of the native code, without any of it.
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @""; }
uint64_t bloodcast_put_text(NSString *text, uint8_t *out, size_t cap) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (d.length <= cap) memcpy(out, d.bytes, d.length);
    return d.length;
}
void bloodcast_wake_loop(void) {}
void bloodcast_sync_shade(void) {}
NSImage *bloodcast_icon_named(NSString *name) { return [NSImage imageWithSystemSymbolName:@"circle" accessibilityDescription:name]; }
void bloodcast_file_icon(NSString *path, CGFloat pt, CGFloat scale, void (^done)(NSImage *)) { (void)path, (void)pt, (void)scale; done(nil); }
// None, unless a check makes one up.
static NSWindow *g_palette;
NSWindow *bloodcast_palette_window(void) { return g_palette; }
NSView *bloodcast_words_view(void) { return nil; }
NSScreen *bloodcast_pointed_screen(void) { return NSScreen.mainScreen; }
// Beside assets, as an executable that is not in an app.
const char *bloodcast_self_path(void) {
    static char path[4096];
    return realpath("package.blood", path);
}

// Nothing comes on the screen, and what would move is there at once.
static void nothing(id self, SEL name, ...) { (void)self, (void)name; }
static BOOL yes(id self, SEL name) { (void)self, (void)name; return YES; }
static void hide_windows(void) {
    for (NSString *name in @[@"addChildWindow:ordered:", @"orderFront:", @"orderFrontRegardless", @"makeKeyAndOrderFront:", @"orderWindow:relativeTo:"]) {
        SEL s = NSSelectorFromString(name);
        class_replaceMethod(NSWindow.class, s, (IMP)nothing, method_getTypeEncoding(class_getInstanceMethod(NSWindow.class, s)));
    }
    // Nor does it take the keyboard from anyone.
    class_replaceMethod(NSApplication.class, NSSelectorFromString(@"activateIgnoringOtherApps:"), (IMP)nothing, "v@:B");
    class_replaceMethod(NSRunningApplication.class, @selector(activateWithOptions:), (IMP)yes, "B@:Q");
    class_replaceMethod(object_getClass(NSWorkspace.sharedWorkspace), @selector(accessibilityDisplayShouldReduceMotion), (IMP)yes, "B@:");
}

// A grey PNG with 16 bits for each dot and nothing on it: a small file for a picture that is large in the memory.
__attribute__((unused)) static NSData *huge_picture(uint32_t wide, uint32_t high) {
    NSData *rows = [[NSMutableData dataWithLength:(NSUInteger)(wide * 2 + 1) * high] compressedDataUsingAlgorithm:NSDataCompressionAlgorithmZlib error:nil];
    NSMutableData *out = [NSMutableData dataWithBytes:"\x89PNG\r\n\x1a\n" length:8], *bits = [NSMutableData dataWithBytes:"\x78\x01" length:2];
    [bits appendData:rows];
    uint32_t size[] = { htonl(wide), htonl(high) };
    NSMutableData *head = [NSMutableData dataWithBytes:size length:8];
    [head appendBytes:"\x10\0\0\0" length:5];
    for (NSArray *one in @[@[@"IHDR", head], @[@"IDAT", bits], @[@"IEND", NSData.data]]) {
        NSMutableData *part = [[one[0] dataUsingEncoding:NSASCIIStringEncoding] mutableCopy];
        [part appendData:one[1]];
        uint32_t len = htonl((uint32_t)[one[1] length]), sum = ~0u;
        for (NSUInteger i = 0; i < part.length; i++) { sum ^= ((const uint8_t *)part.bytes)[i]; for (int k = 0; k < 8; k++) sum = sum >> 1 ^ (sum & 1 ? 0xEDB88320 : 0); }
        sum = htonl(~sum);
        [out appendBytes:&len length:4], [out appendData:part], [out appendBytes:&sum length:4];
    }
    return out;
}
