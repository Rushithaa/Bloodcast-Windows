// Bloodcast's icon on the About page. A click shows it in the next style, see settings_mac.m.
#import "shared.h"

@implementation BloodcastMark
// The style that macOS shows now, as the user chose it in System Settings, so that the first click changes something.
- (NSInteger)present {
    NSString *theme = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleIconAppearanceTheme"] ?: @"";
    if ([theme hasPrefix:@"Clear"]) return 3;
    if ([theme hasPrefix:@"Tinted"]) return 4;
    return [theme hasSuffix:@"Dark"] || (![theme hasSuffix:@"Light"] && is_dark(self.effectiveAppearance)) ? 2 : 1;
}
- (void)show {
    self.accessibilityLabel = W(@"Icon of Bloodcast");
    NSArray<NSString *> *names = @[W(@"As in the Dock"), W(@"Light"), W(@"Dark"), WM(@"Clear", @"look"), W(@"Tinted")];
    self.toolTip = self.accessibilityValue = names[(NSUInteger)self.style];
    NSString *file = @[@"", @"Light", @"Dark", is_dark(self.effectiveAppearance) ? @"ClearDark" : @"ClearLight", @"Tinted"][(NSUInteger)self.style];
    NSString *path = file.length ? [NSBundle.mainBundle pathForResource:file ofType:@"png" inDirectory:@"icons"] : nil;
    // The clear one lets the glass of the window through.
    self.alphaValue = self.style == 3 ? 0.72 : 1;
    NSImage *one = path ? [[NSImage alloc] initWithContentsOfFile:path] : nil;
    // As large as the app's icon, which has room around it.
    if (one) { self.image = [NSImage imageWithSize:NSMakeSize(80, 80) flipped:NO drawingHandler:^BOOL(NSRect r) { [one drawInRect:NSInsetRect(r, 8, 8)]; return YES; }]; return; }
    // Not applicationIconImage, which can hold up the window for minutes when macOS is slow to make it.
    __weak BloodcastMark *later = self;
    bloodcast_file_icon(NSBundle.mainBundle.bundlePath, 80, self.window.backingScaleFactor ?: 2.0, ^(NSImage *i) { if (!later.style) later.image = i; });
}
- (void)viewDidChangeEffectiveAppearance { [super viewDidChangeEffectiveAppearance]; if (self.style == 3) [self show]; }
@end
