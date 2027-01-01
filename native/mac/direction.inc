// Which side AppKit starts from, after native/words.inc.
#import <objc/runtime.h>
static NSUserInterfaceLayoutDirection app_direction(id self, SEL name) {
    (void)self, (void)name;
    return words_right ? NSUserInterfaceLayoutDirectionRightToLeft : NSUserInterfaceLayoutDirectionLeftToRight;
}

// The menus and the settings window are AppKit's. It turns them round by itself, but it looks at the language of macOS, and
// the user may have chosen another one here. What is open already stays as it is, so Settings makes
// its window again.
static void bloodcast_words_changed(void) {
    static bool ours;
    if (!ours && (NSApp.userInterfaceLayoutDirection == NSUserInterfaceLayoutDirectionRightToLeft) == words_right) return;
    // A view asks for its side when it is made, and macOS only looks once whether the text direction was forced.
    if (!ours) for (Class c in @[NSApplication.class, NSView.class]) class_replaceMethod(c, @selector(userInterfaceLayoutDirection), (IMP)app_direction, "q@:");
    ours = true;
    NSMutableDictionary *said = [[NSUserDefaults.standardUserDefaults volatileDomainForName:NSArgumentDomain] ?: @{} mutableCopy];
    said[@"AppleTextDirection"] = said[@"NSForceRightToLeftWritingDirection"] = @(words_right);
    [NSUserDefaults.standardUserDefaults setVolatileDomain:said forName:NSArgumentDomain];
}
